#include "pch.h"
#include "thread"
#include "Network/ServerService.h"
#include "Network/IocpCore.h"
#include "Game/Room/Room.h"
#include "Packet/PacketHandler.h"
#include "Utils/Metrics.h"
#include "Session/GameSession.h"
#include "Utils/Shutdown.h"
#include "Packet/PacketSerializer.h"
#include "Network/NetStats.h"
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")

// 전역 서비스(GTimer·GDbWorker·GRoomManager·GLobby·GWorld·GAuction)의 정의는 GameServerLib의 GameGlobals.cpp(SV2, D-367).

// IOCP 워커를 멈추는 표시(CC3). 켠 뒤 워커 수만큼 빈 완료 패킷을 넣으면 각 워커가 하나씩 받고 빠져나온다.
atomic<bool> GStopWorkers = false;

void worker_thread(shared_ptr<ServerService> service)
{
	while (!GStopWorkers.load())
	{
		service->GetIocpInstance()->Dispatch();
	}
}

// 정상 종료(CC3, D-330) ①~③: 새 접속을 막고, 전원을 내보내고(SC_KICK + ForceClose — 매일 쓰는 "접속 해제 = 마지막 저장" 경로),
// 마지막 저장·DB 작업이 모두 끝나기를 기다린다(상한 [Network] ShutdownWaitSec). Room·서비스 잡은 이 동안 평소처럼 돈다.
namespace
{
	struct DrainState
	{
		int sessions, roster, itemOps, progressSaves, questSaves, dbQueue, dbRunning, auctionDb;
		bool Idle() const { return sessions == 0 && roster == 0 && itemOps == 0 && progressSaves == 0 && questSaves == 0 && dbQueue == 0 && dbRunning == 0 && auctionDb == 0; }
		string Text() const
		{
			return format("세션 {} 명부 {} 아이템 작업 {} 진행 저장 {} 퀘스트 저장 {} DB 큐 {}·실행 {} 경매 DB {}",
				sessions, roster, itemOps, progressSaves, questSaves, dbQueue, dbRunning, auctionDb);
		}
	};

	DrainState ReadDrainState()
	{
		// 모두 원자 지표라 main 스레드에서 읽어도 된다(Room·서비스 상태는 만지지 않음)
		return DrainState{ NetStats::Sessions.load(), Metrics::WorldRoster.load(), Metrics::ItemOpInFlight.load(), Metrics::ProgressSaveInFlight.load(),
			Metrics::QuestSaveInFlight.load(), Metrics::DbQueueLen.load(), Metrics::DbJobsRunning.load(), Metrics::AuctionDbInFlight.load() };
	}

	// 아직 연결된 세션에 SC_KICK(사유 없음 — 클라이언트는 "서버가 접속을 끊었습니다")을 보내고 끊는다. 끊은 수를 돌려준다.
	// 끊기(ForceClose)는 진행 중인 송신을 취소하므로, 모두에게 보낸 뒤 송신이 끝나기를(최대 1초) 기다렸다가 끊는다.
	// main 스레드는 잡 큐 밖이라 Send가 바로 전송을 건다. 받지 않는 클라이언트는 1초 뒤 그냥 끊긴다.
	int KickAll(const shared_ptr<ServerService>& service)
	{
		vector<shared_ptr<Session>> targets;
		for (const shared_ptr<Session>& session : service->SnapshotSessions())
		{
			if (session->IsConnected() == false)
				continue;
			Protocol::SC_KICK_PACKET kick;
			kick.set_reason(Protocol::KICK_REASON_NONE);
			session->Send(PacketSerializer::MakeSendBuffer(kick, Protocol::SC_KICK));
			targets.push_back(session);
		}
		const ULONGLONG until = ::GetTickCount64() + 1000;
		while (::GetTickCount64() < until
			&& any_of(targets.begin(), targets.end(), [](const shared_ptr<Session>& s) { return s->IsConnected() && s->HasPendingSend(); }))
			::Sleep(10);
		for (const shared_ptr<Session>& session : targets)
			session->ForceClose(L"Server shutdown");
		return static_cast<int>(targets.size());
	}
}

void DrainPlayers(const shared_ptr<ServerService>& service)
{
	const long long startUs = Metrics::NowUs();
	auto elapsedMs = [&] { return (Metrics::NowUs() - startUs) / 1000; };

	// ① 막기: 새 접속을 받지 않는다(리슨 소켓 닫기). 로그인 중이던 연결은 ②에서 함께 끊긴다.
	service->StopAccept();
	// ② 내보내기
	const DrainState before = ReadDrainState();
	const int kicked = KickAll(service);
	LOG_INFO("Shutdown", "새 접속 차단, 접속 {}개를 끊음 — 기다리는 것: {}", kicked, before.Text());

	// ③ 기다리기: 100ms마다 본다. 두 번 연속 비어 있어야 끝(결과 처리가 새 DB 작업을 내는 사이를 놓치지 않게). 닫기 직전에 붙은 연결도 다시 끊는다.
	const long long limitMs = static_cast<long long>(GServerConfig.shutdownWaitSec) * 1000;
	int idleStreak = 0;
	long long nextLogMs = 1000;
	while (true)
	{
		KickAll(service);
		const DrainState s = ReadDrainState();
		idleStreak = s.Idle() ? idleStreak + 1 : 0;
		if (idleStreak >= 2)
		{
			LOG_INFO("Shutdown", "전원 정리·저장 완료 {}ms", elapsedMs());
			return;
		}
		if (elapsedMs() >= limitMs)
		{
			LOG_ERROR("Shutdown", "{}초 안에 끝나지 않은 일이 남은 채 종료합니다 — {} (마지막 주기 저장 이후의 진행·결과가 DB에 없을 수 있음)", GServerConfig.shutdownWaitSec, s.Text());
			return;
		}
		if (elapsedMs() >= nextLogMs)
		{
			LOG_INFO("Shutdown", "기다리는 중 {}ms — {}", elapsedMs(), s.Text());
			nextLogMs += 1000;
		}
		::Sleep(100);
	}
}

// 정상 종료(CC3, D-330) ④: 스레드를 멈추고 기다린다. 순서 = 지표 보고 → 타이머(남은 예약 버림) → DB(큐에 남은 작업 실행 뒤) → IOCP 워커.
// DB 결과·타이머 작업은 IOCP로 Room 큐에 들어가므로 워커를 마지막에 멈춘다.
void StopThreads(const shared_ptr<ServerService>& service, vector<thread>& workers)
{
	const long long startUs = Metrics::NowUs();
	Metrics::StopReporter();
	GTimer->Stop();
	GDbWorker->Stop();
	GStopWorkers.store(true);
	for (size_t i = 0; i < workers.size(); ++i)
		::PostQueuedCompletionStatus(service->GetIocpInstance()->GetHandle(), 0, 0, nullptr);
	for (thread& t : workers)
		if (t.joinable()) t.join();
	LOG_INFO("Shutdown", "스레드 정지 {:.0f}ms (지표·타이머·DB {}개·IOCP 워커 {}개)", (Metrics::NowUs() - startUs) / 1000.0, GServerConfig.dbConnections, workers.size());
}

int main(int argc, char* argv[])
{
	// 설정을 읽기 전의 오류는 로거가 콘솔에 바로 쓴다(Init 전).
	string configErr;
	if (GServerConfig.Load(argc, argv, configErr) == false) {
		LOG_ERROR("Config", "{}", configErr);
		LOG_ERROR("Config", "설정 오류로 서버를 시작할 수 없습니다.");
		exit(-1);
	}

	string logErr;
	if (Logger::Init(GServerConfig.logLevel, GServerConfig.logDir, "GameServer", logErr) == false) {
		LOG_ERROR("Logger", "{}", logErr);
		LOG_ERROR("Logger", "로거를 시작할 수 없어 서버를 시작할 수 없습니다.");
		exit(-1);
	}
	Shutdown::Init();   // Ctrl+C·창 닫기 → 종료 요청(CC3). 로그를 쓰므로 로거 뒤
	if (!Logger::FilePath().empty())
		LOG_INFO("Logger", "로그 파일: {}", Logger::FilePath());
	GServerConfig.Print();

	if (DataManager::Init() == false) {
		LOG_ERROR("Data", "DataTable 로드에 실패해 서버를 시작할 수 없습니다.");
		exit(-1);
	}
	if (DataManager::GetWorldData(GServerConfig.mapName) == nullptr) {
		LOG_ERROR("Data", "WorldTable에 맵 '{}' 행이 없어 서버를 시작할 수 없습니다. (ServerConfig [World] MapName)", GServerConfig.mapName);
		exit(-1);
	}
	// 시험용: 드랍 롤 빈도만 확인하고 끝낸다 (--roll-drops <kills>)
	if (GServerConfig.rollDropsKills > 0) {
		DataManager::LogDropRollTest(GServerConfig.rollDropsKills);
		Logger::Shutdown();
		return 0;
	}

	shared_ptr<ServerService> service = make_shared<ServerService>(
		NetAddress(Utils::UTF8ToWString(GServerConfig.bindIp), (USHORT)GServerConfig.port),
		make_shared<IocpCore>(),
		[]() { return make_shared<GameSession>(); }
	);

	Session::SetTcpNoDelay(GServerConfig.tcpNoDelay);   // accept 전에 정한다(A5.4a)
	if (service->Start() == false) {
		LOG_ERROR("Server", "{}:{} 포트를 열 수 없습니다(이미 사용 중이거나 주소가 잘못됨).", GServerConfig.bindIp, GServerConfig.port);
		exit(-1);
	}
	LOG_INFO("Server", "{}:{} 에서 접속 대기 시작", GServerConfig.bindIp, GServerConfig.port);

	// 시작 실패 시 exit()가 전역 소멸자에서 끝나지 않는 스레드(GTimer, DB 작업 스레드)를 join하며 멈추지 않도록,
	// 실패할 수 있는 단계(포트 → DB 연결)를 스레드를 만드는 단계보다 먼저 한다.
	GDbWorker = make_shared<DatabaseWorker>(service->GetIocpInstance()->GetHandle(), GServerConfig.dbConnections,
		Utils::UTF8ToWString(GServerConfig.dbConnectionString));

	PacketHandler::Init();

	// 타이머 해상도: 기본(약 15.6ms)에서는 Timer의 예약 작업이 그만큼 늦게 깬다. 프로세스가 끝나면 시스템이 되돌리므로 따로 풀지 않는다.
	if (GServerConfig.timerResolutionMs > 0) {
		if (::timeBeginPeriod(static_cast<UINT>(GServerConfig.timerResolutionMs)) != TIMERR_NOERROR)
			LOG_WARN("Server", "타이머 해상도 {}ms를 설정하지 못했습니다 — 시스템 기본으로 동작합니다", GServerConfig.timerResolutionMs);
	}

	GTimer = make_shared<Timer>();
	JobQueue::SetPostRetryTimer(GTimer);   // 첫 깨우기 포스트가 실패한 큐를 다시 깨운다(SV2, D-367) — 워커보다 먼저
	GRoomManager = make_unique<RoomManager>();
	// 전역 서비스(DG3a): 채널 1과 그 Room을 여기서 만든다 — 맵 로드 오류를 시작 로그에서 본다. 채널 2부터는 필요할 때 서비스 잡에서 만든다.
	GWorld = make_shared<WorldService>(service->GetIocpInstance()->GetHandle());
	if (GWorld->Init() == false)
		LOG_ERROR("World", "채널 1을 만들지 못했습니다 — 로그인한 플레이어가 들어갈 Room이 없습니다. (ServerConfig [World] MapName = {})", GServerConfig.mapName);
	GLobby = make_shared<AuthLobby>(service->GetIocpInstance()->GetHandle());
	// 경매장 서비스(A4.3): DatabaseWorker가 시작 때 읽어 둔 판매 중인 등록으로 목록을 만들고 만료 검사를 시작한다.
	GAuction = make_shared<AuctionService>(service->GetIocpInstance()->GetHandle());
	GAuction->Init(GDbWorker->TakeInitialAuctionListings());
	// 연결 정리(A5.0): 받지 않는 클라이언트의 송신 큐 상한(D-221)과 유휴 세션 검사(D-220)
	Session::SetSendQueueLimit(GServerConfig.sendQueueLimit);
	GLobby->StartIdleCheck(service);
	// 접속 받기 멈춤 검사(SV10): 받기를 걸지 못해 멈췄으면 1초마다 다시 건다
	GLobby->StartAcceptStallCheck(service);
	Metrics::StartReporter();
	
	vector<thread> threads;
	int num_threads = GServerConfig.ResolvedWorkerThreads();
	for (int i = 0; i < num_threads; ++i) {
		threads.emplace_back(worker_thread, service);
	}

	// 종료 요청(Ctrl+C·창 닫기·콘솔 quit)까지 main은 기다린다(CC3).
	Shutdown::StartConsoleInput();
	LOG_INFO("Server", "종료하려면 Ctrl+C 또는 콘솔에 quit");
	Shutdown::WaitRequested();
	LOG_INFO("Shutdown", "정상 종료 시작");
	DrainPlayers(service);
	StopThreads(service, threads);
	// 몬스터 id 반납 점검(SV6): 워커·타이머가 멈춘 뒤라 두 값이 움직이지 않는다. 다르면 id를 돌려주지 않은 제거 경로가 있다(회귀가 이 줄로 판정)
	LOG_INFO("Shutdown", "몬스터 id 점검 monsters={} monsterIds={}", Metrics::Monsters.load(), Room::MonsterIds().InUseCount());
	LOG_INFO("Shutdown", "종료 완료");
	// 로그를 먼저 닫는다 — 창 닫기 처리기는 MarkDone을 보고 돌아가며, 그 즉시 프로세스가 끝난다
	Logger::Shutdown();
	Shutdown::MarkDone();
	return 0;

}