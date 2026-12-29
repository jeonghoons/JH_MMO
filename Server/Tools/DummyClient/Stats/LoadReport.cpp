// 창 없는 부하 모드(기본, 옛 LoadTest.exe — CC4b에서 DummyClient로 합침). 봇 동작은 봇 엔진이 맡고, 여기서는 지연/처리량/서버 CPU를 CSV와 콘솔로 기록한다.
// 사용법: DummyClient.exe --bots 1000 --ramp-rate 100 --duration 60 [--host 127.0.0.1] [--port 8888]
//         [--threads 4] [--move-interval 1000] [--ping-interval 1000] [--profile move|idle|hunt|turn] [--out loadtest.csv]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <format>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include "Bot/BotEngine.h"
#include "Enum.pb.h"   // LoginResult_Name (실패 사유 이름)
#include "Stats/ServerProcSampler.h"
#include "Data/BotPaths.h"
#include <filesystem>

using namespace std;
using BotEngine::NowUs;
using BotEngine::Percentile;

// 이 프로세스(봇)의 CPU 사용률(코어 1개 = 100%). 봇 쪽이 한계에 닿았는지 서버 병목과 구분하는 데 쓴다.
static double SelfCpuPct()
{
	static unsigned long long lastCpu = 0;
	static long long lastWallUs = 0;
	FILETIME c, e, k, u;
	if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0.0;
	const unsigned long long cpu100ns = ((unsigned long long)k.dwHighDateTime << 32 | k.dwLowDateTime) +
		((unsigned long long)u.dwHighDateTime << 32 | u.dwLowDateTime);
	const long long wallUs = NowUs();
	double pct = 0.0;
	if (lastWallUs != 0 && wallUs > lastWallUs)
		pct = (cpu100ns - lastCpu) / 10.0 / (wallUs - lastWallUs) * 100.0;
	lastCpu = cpu100ns;
	lastWallUs = wallUs;
	return pct;
}

// 이 프로세스(봇)의 메모리(작업 집합, MB). 봇 수를 늘릴 때 봇 쪽 한계를 보는 데 쓴다(A5.3).
static double SelfMemMb()
{
	PROCESS_MEMORY_COUNTERS pmc{};
	if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return 0.0;
	return pmc.WorkingSetSize / (1024.0 * 1024.0);
}

// 구간 값의 평균·최대(요약 CSV용)
struct RunStat
{
	double sum = 0.0, maxV = 0.0;
	int n = 0;
	void Add(double v) { sum += v; maxV = max(maxV, v); ++n; }
	double Avg() const { return n > 0 ? sum / n : 0.0; }
};

// "dir\loadtest.csv" → "dir\loadtest.summary.csv"
// (밑줄을 쓰면 .gitignore의 Server/**/loadtest_*.csv — 기본 이름 loadtest_<시각>.csv용 — 에 걸려 커밋되지 않는다, A5.4c)
static string SummaryPath(const string& out)
{
	const size_t slash = out.find_last_of("\\/");
	const size_t dot = out.find_last_of('.');
	if (dot == string::npos || (slash != string::npos && dot < slash)) return out + ".summary.csv";
	return out.substr(0, dot) + ".summary" + out.substr(dot);
}

int RunHeadless()
{

	if (GConfig.outFile.empty())
	{
		// 기본 출력은 exe 기준 <Server 루트>/Saved/(지워도 되는 출력, CC4d·D-320). 이름 규칙은 그대로
		char name[64];
		snprintf(name, sizeof(name), "loadtest_%lld.csv", static_cast<long long>(time(nullptr)));
		const string saved = BotPaths::ServerRoot() + "/Saved";
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::path(std::u8string(saved.begin(), saved.end())), ec);
		GConfig.outFile = saved + "/" + name;
	}

	printf("[loadtest] host=%s:%d bots=%d ramp=%d/s duration=%ds threads=%d profile=%s login=%s body=%s chaos=%d out=%s\n",
		GConfig.host.c_str(), GConfig.port, GConfig.bots, GConfig.rampRate, GConfig.durationSec,
		GConfig.threads, GConfig.mixText.c_str(), GConfig.accountLogin ? "account" : "dummy", GConfig.body.c_str(), GConfig.chaos ? 1 : 0, GConfig.outFile.c_str());

	ServerProcSampler proc;
	if (!proc.Open()) printf("[loadtest] local server unavailable, CPU/memory will be blank\n");
	const DWORD cores = max(1UL, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
	int active = 0;

	ofstream csv(GConfig.outFile);
	csv << "t_sec,connected,in_game,connect_fail,unexpected_close,login_p50_ms,login_p95_ms,ping_p50_ms,ping_p95_ms,ping_p99_ms,ping_max_ms,"
		"sent_ps,recv_ps,recv_kbps,move_corrected,server_cpu_pct,server_mem_mb,max_bot_recv_KBps,bot_cpu_pct,room_change,move_rejected,"
		"connect_attempts,connect_ok,login_ok,login_fail,login_retry,login_give_up,login_timeout,login_p99_ms,bot_mem_mb,"
		"enter_p50_ms,enter_p95_ms,enter_p99_ms,enter_n,server_pid,server_cpu_total_pct\n";

	vector<uint32_t> allPing, allLogin, allEnter;
	vector<uint32_t> allItem[BotCounters::ITEM_ACTS];   // 모두 들어온 뒤의 아이템 요청 → 결과(종류별)
	RunStat serverCpuStat, serverMemStat, botCpuStat, botMemStat;   // 요약 CSV(A5.3)
	double peakBotKBps = 0.0;   // 구간별 봇 1명 최대 수신량 중 가장 큰 값
	BotEngine::Start();
	const long long startUs = NowUs();
	long long lastReportUs = startUs;
	long long lastSent = 0, lastRecv = 0, lastBytes = 0, lastCorrected = 0, lastRoomChange = 0, lastMoveRejected = 0;
	constexpr int REPORT_SEC = 5;
	long long nextReportUs = startUs + REPORT_SEC * 1000000LL;

	while (true)
	{
		this_thread::sleep_for(chrono::milliseconds(100));
		const long long now = NowUs();
		const double elapsed = BotEngine::ElapsedSec();

		const bool finished = elapsed >= GConfig.durationSec;
		if (!finished) BotEngine::UpdateRamp();
		if (now < nextReportUs && !finished) continue;
		active = GStat.inGame.load();

		// 구간 샘플 수집
		vector<uint32_t> ping, login;
		BotEngine::TakeSamples(ping, login);
		allPing.insert(allPing.end(), ping.begin(), ping.end());
		allLogin.insert(allLogin.end(), login.begin(), login.end());
		sort(ping.begin(), ping.end());
		sort(login.begin(), login.end());
		// A5.4b: 접속 시간(첫 연결 시작 → 방 입장, 재시도 포함)
		vector<uint32_t> enter;
		BotEngine::TakeEnterSamples(enter);
		allEnter.insert(allEnter.end(), enter.begin(), enter.end());
		sort(enter.begin(), enter.end());

		vector<uint32_t> item[BotCounters::ITEM_ACTS];
		BotEngine::TakeItemSamples(item);
		if (active == GConfig.bots)
			for (int k = 0; k < BotCounters::ITEM_ACTS; ++k)
				allItem[k].insert(allItem[k].end(), item[k].begin(), item[k].end());

		const double dt = max(0.001, (now - lastReportUs) / 1e6);
		long long sent = GStat.pktSent.load(), recv = GStat.pktRecv.load(), bytes = GStat.bytesRecv.load(), corrected = GStat.moveCorrected.load();
		const long long roomChange = GStat.roomChange.load(), moveRejected = GStat.moveRejected.load();
		double cpu = 0, mem = 0;
		const bool measured = proc.Sample(cpu, mem);
		if (measured)
		{
			serverCpuStat.Add(cpu);
			serverMemStat.Add(mem);
		}
		const double botCpu = SelfCpuPct();
		const double botMem = SelfMemMb();
		botCpuStat.Add(botCpu); botMemStat.Add(botMem);
		// 이번 구간에 가장 많이 받은 봇 한 명의 수신량(KB/s). 읽고 나서 구간을 넘긴다.
		const double maxBotKBps = GStat.maxBotBytesWindow.exchange(0) / dt / 1024.0;
		GStat.windowEpoch.fetch_add(1);
		peakBotKBps = max(peakBotKBps, maxBotKBps);

		char line[1024];
		const int len = snprintf(line, sizeof(line),
			"%.0f,%d,%d,%lld,%lld,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.0f,%.0f,%.0f,%lld,%s,%.1f,%.0f,%lld,%lld",
			elapsed, GStat.connected.load(), active, GStat.connectFail.load(), GStat.unexpectedClose.load(),
			Percentile(login, 0.50) / 1000.0, Percentile(login, 0.95) / 1000.0,
			Percentile(ping, 0.50) / 1000.0, Percentile(ping, 0.95) / 1000.0, Percentile(ping, 0.99) / 1000.0,
			(ping.empty() ? 0.0 : ping.back() / 1000.0),
			(sent - lastSent) / dt, (recv - lastRecv) / dt, (bytes - lastBytes) / dt / 1024.0 * 8.0,
			corrected - lastCorrected, measured ? format("{:.2f},{:.2f}", cpu, mem).c_str() : ",",
			maxBotKBps, botCpu, roomChange - lastRoomChange, moveRejected - lastMoveRejected);
		// A5.3: 접속·로그인 누적 수, 구간 로그인 p99, 봇 메모리
		const int len2 = snprintf(line + len, sizeof(line) - len, ",%lld,%lld,%lld,%lld,%lld,%lld,%lld,%.1f,%.0f",
			GStat.connectAttempts.load(), GStat.connectOk.load(), GStat.loginOk.load(), GStat.loginFail.load(),
			GStat.loginRetry.load(), GStat.loginGiveUp.load(), GStat.loginTimeout.load(),
			Percentile(login, 0.99) / 1000.0, botMem);
		snprintf(line + len + len2, sizeof(line) - len - len2, ",%.1f,%.1f,%.1f,%zu",
			Percentile(enter, 0.50) / 1000.0, Percentile(enter, 0.95) / 1000.0, Percentile(enter, 0.99) / 1000.0, enter.size());
		csv << line << "," << (measured ? format("{},{:.2f}", proc.GetPid(), cpu / cores) : ",") << "\n";
		csv.flush();

		printf("[t=%3.0fs] connected=%d inGame=%d connFail=%lld closed=%lld | ping p50/p95/p99/max=%.1f/%.1f/%.1f/%.1f ms | sent/s=%.0f recv/s=%.0f | server %s | maxBot=%.1fKB/s botCpu=%.0f%%\n",
			elapsed, GStat.connected.load(), active, GStat.connectFail.load(), GStat.unexpectedClose.load(),
			Percentile(ping, 0.50) / 1000.0, Percentile(ping, 0.95) / 1000.0, Percentile(ping, 0.99) / 1000.0,
			(ping.empty() ? 0.0 : ping.back() / 1000.0), (sent - lastSent) / dt, (recv - lastRecv) / dt,
			measured ? format("pid={} cpuTotal={:.2f}% mem={:.1f}MiB", proc.GetPid(), cpu / cores, mem).c_str() : "N/A",
			maxBotKBps, botCpu);

		lastReportUs = now; lastSent = sent; lastRecv = recv; lastBytes = bytes; lastCorrected = corrected;
		lastRoomChange = roomChange; lastMoveRejected = moveRejected;
		nextReportUs = now + REPORT_SEC * 1000000LL;

		if (finished) break;
	}

	BotEngine::Stop();

	sort(allPing.begin(), allPing.end());
	sort(allLogin.begin(), allLogin.end());
	sort(allEnter.begin(), allEnter.end());

	// 종료 정리 중 뒤늦게 온 입장은 제외한다. 오류 시험은 입장 후 의도한 끊김을 허용한다.
	string failWhy;
	if (allEnter.size() != static_cast<size_t>(GConfig.bots)) failWhy += format(" entered={}/{}", allEnter.size(), GConfig.bots);
	if (!GConfig.chaos && active != GConfig.bots) failWhy += format(" active={}/{}", active, GConfig.bots);
	if (GStat.connectFail.load() > 0) failWhy += " connectFail=" + to_string(GStat.connectFail.load());
	if (GStat.loginGiveUp.load() > 0) failWhy += " loginGiveUp=" + to_string(GStat.loginGiveUp.load());
	if (GStat.protocolError.load() > 0) failWhy += " protocolError=" + to_string(GStat.protocolError.load());
	if (GStat.sendDropped.load() > 0) failWhy += " sendDropped=" + to_string(GStat.sendDropped.load());
	if (!GConfig.chaos && GStat.unexpectedClose.load() > 0) failWhy += " unexpectedClose=" + to_string(GStat.unexpectedClose.load());
	if (!csv) failWhy += " csvWriteFailed";
	const bool complete = serverCpuStat.n > 0 && serverCpuStat.n == botCpuStat.n;
	printf("[summary] target=%d entered=%zu active=%d\n", GConfig.bots, allEnter.size(), active);
	printf("[summary] server_pid=%lu complete=%d samples=%d/%d logical_cpus=%lu\n",
		proc.GetPid(), complete, serverCpuStat.n, botCpuStat.n, cores);

	// A5.3: 실행 전체 요약 한 줄(단계별 비교·보고서용). 구간 CSV 이름에 .summary를 붙인다(SummaryPath).
	{
		const double runSec = max(0.001, (NowUs() - startUs) / 1e6);
		const string sumPath = SummaryPath(GConfig.outFile);
		ofstream sum(sumPath);
		sum << "bots,duration_s,connect_attempts,connect_ok,connect_fail,login_ok,login_fail,login_retry,login_give_up,login_timeout,unexpected_close,"
			"login_p50_ms,login_p95_ms,login_p99_ms,login_max_ms,login_n,ping_p50_ms,ping_p95_ms,ping_p99_ms,ping_max_ms,ping_n,"
			"sent_ps_avg,recv_ps_avg,server_cpu_avg_pct,server_cpu_max_pct,server_mem_max_mb,bot_cpu_avg_pct,bot_cpu_max_pct,bot_mem_max_mb,"
			"enter_p50_ms,enter_p95_ms,enter_p99_ms,enter_max_ms,enter_n,active_end,server_pid,server_samples,report_count,"
			"server_cpu_total_avg_pct,server_cpu_total_max_pct,result,fail_reason\n";
		char row[1024];
		snprintf(row, sizeof(row),
			"%d,%.0f,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,"
			"%.1f,%.1f,%.1f,%.1f,%zu,%.1f,%.1f,%.1f,%.1f,%zu,"
			"%.0f,%.0f,%s,%.0f,%.0f,%.0f",
			GConfig.bots, runSec, GStat.connectAttempts.load(), GStat.connectOk.load(), GStat.connectFail.load(),
			GStat.loginOk.load(), GStat.loginFail.load(), GStat.loginRetry.load(), GStat.loginGiveUp.load(), GStat.loginTimeout.load(),
			GStat.unexpectedClose.load(),
			Percentile(allLogin, 0.50) / 1000.0, Percentile(allLogin, 0.95) / 1000.0, Percentile(allLogin, 0.99) / 1000.0,
			(allLogin.empty() ? 0.0 : allLogin.back() / 1000.0), allLogin.size(),
			Percentile(allPing, 0.50) / 1000.0, Percentile(allPing, 0.95) / 1000.0, Percentile(allPing, 0.99) / 1000.0,
			(allPing.empty() ? 0.0 : allPing.back() / 1000.0), allPing.size(),
			GStat.pktSent.load() / runSec, GStat.pktRecv.load() / runSec,
			complete ? format("{:.2f},{:.2f},{:.2f}", serverCpuStat.Avg(), serverCpuStat.maxV, serverMemStat.maxV).c_str() : ",,",
			botCpuStat.Avg(), botCpuStat.maxV, botMemStat.maxV);
		char enterCols[160];
		snprintf(enterCols, sizeof(enterCols), ",%.1f,%.1f,%.1f,%.1f,%zu",
			Percentile(allEnter, 0.50) / 1000.0, Percentile(allEnter, 0.95) / 1000.0, Percentile(allEnter, 0.99) / 1000.0,
			(allEnter.empty() ? 0.0 : allEnter.back() / 1000.0), allEnter.size());
		sum << row << enterCols << "," << active << "," << (proc.GetPid() ? to_string(proc.GetPid()) : "")
			<< "," << serverCpuStat.n << "," << botCpuStat.n << ","
			<< (complete ? format("{:.2f},{:.2f}", serverCpuStat.Avg() / cores, serverCpuStat.maxV / cores) : ",")
			<< "," << (failWhy.empty() ? "PASS" : "FAIL") << "," << failWhy << "\n";
		sum.close();
		if (!sum) failWhy += " summaryWriteFailed";
		printf("[loadtest] summary csv: %s\n", sumPath.c_str());
	}

	printf("\n[summary] attempts=%lld ok=%lld fail=%lld loginOk=%lld loginFail=%lld unexpectedClose=%lld protocolError=%lld sendDropped=%lld\n",
		GStat.connectAttempts.load(), GStat.connectOk.load(), GStat.connectFail.load(), GStat.loginOk.load(), GStat.loginFail.load(),
		GStat.unexpectedClose.load(), GStat.protocolError.load(), GStat.sendDropped.load());
	printf("[summary] login   p50/p95/p99/max = %.1f/%.1f/%.1f/%.1f ms (n=%zu)\n",
		Percentile(allLogin, 0.50) / 1000.0, Percentile(allLogin, 0.95) / 1000.0, Percentile(allLogin, 0.99) / 1000.0,
		(allLogin.empty() ? 0.0 : allLogin.back() / 1000.0), allLogin.size());
	printf("[summary] enter   p50/p95/p99/max = %.1f/%.1f/%.1f/%.1f ms (n=%zu)\n",
		Percentile(allEnter, 0.50) / 1000.0, Percentile(allEnter, 0.95) / 1000.0, Percentile(allEnter, 0.99) / 1000.0,
		(allEnter.empty() ? 0.0 : allEnter.back() / 1000.0), allEnter.size());
	printf("[summary] ping   p50/p95/p99/max = %.1f/%.1f/%.1f/%.1f ms (n=%zu)\n",
		Percentile(allPing, 0.50) / 1000.0, Percentile(allPing, 0.95) / 1000.0, Percentile(allPing, 0.99) / 1000.0,
		(allPing.empty() ? 0.0 : allPing.back() / 1000.0), allPing.size());
	printf("[summary] moveCorrected=%lld pongs=%lld totalRecvBytes=%lld peakBotRecv=%.1fKB/s moveBatchRecv=%lld\n",
		GStat.moveCorrected.load(), GStat.pongRecv.load(), GStat.bytesRecv.load(), peakBotKBps, GStat.moveBatchRecv.load());
	printf("[summary] nav: pathSearch=%lld pathFail=%lld\n", GStat.pathSearch.load(), GStat.pathFail.load());
	// A5.2 프로필별 인원·로그인 재시도·행동 집계
	printf("[summary] profiles:");
	for (int k = 0; k < static_cast<int>(BotProfile::Count); ++k)
		if (GStat.profileBots[k].load() > 0) printf(" %s=%d", BotEngine::ProfileName(static_cast<BotProfile>(k)), GStat.profileBots[k].load());
	printf("\n");
	{
		printf("[summary] login: retry=%lld giveUp=%lld timeout=%lld fail by LoginResult:", GStat.loginRetry.load(), GStat.loginGiveUp.load(), GStat.loginTimeout.load());
		for (int i = 0; i < BotCounters::LOGIN_RESULT_SLOTS; ++i)
		{
			if (GStat.loginFailBy[i].load() == 0) continue;
			// 이름은 생성 코드에서(값이 늘어도 표를 고치지 않게). 모르는 값은 숫자로
			const std::string name = Protocol::LoginResult_IsValid(i) ? Protocol::LoginResult_Name(static_cast<Protocol::LoginResult>(i)) : std::to_string(i);
			printf(" %s=%lld", name.c_str(), GStat.loginFailBy[i].load());
		}
		printf("\n");
	}
	if (GConfig.hunt)
		printf("[summary] lock: moveHeldByLock=%lld\n", GStat.moveHeldByLock.load());
	if (GStat.chatSent.load() > 0 || GStat.chatRecv.load() > 0)
		printf("[summary] chat: sent=%lld recv(SC_CHAT)=%lld\n", GStat.chatSent.load(), GStat.chatRecv.load());
	if (GStat.dropSeen.load() > 0 || GStat.pickupSent.load() > 0)
		printf("[summary] loot: dropSeen=%lld pickupSent=%lld pickupOk=%lld dropItemSent=%lld\n",
			GStat.dropSeen.load(), GStat.pickupSent.load(), GStat.pickupOk.load(), GStat.dropItemSent.load());
	// 아이템 요청(DB에 바로 저장하는 일): 종류별 보냄/성공/거부/포기, 모두 들어온 뒤의 응답 시간
	vector<uint32_t> everyItem;
	for (int k = 1; k < BotCounters::ITEM_ACTS; ++k)
	{
		if (GStat.itemActSent[k].load() == 0) continue;
		sort(allItem[k].begin(), allItem[k].end());
		everyItem.insert(everyItem.end(), allItem[k].begin(), allItem[k].end());
		printf("[summary] act %s: sent=%lld ok=%lld rejected=%lld timeout=%lld p50/p95/p99/max = %.1f/%.1f/%.1f/%.1f ms (n=%zu)\n",
			BotEngine::ItemActName(static_cast<BotItemAct>(k)), GStat.itemActSent[k].load(), GStat.itemActOk[k].load(), GStat.itemActRejected[k].load(), GStat.itemActTimeout[k].load(),
			Percentile(allItem[k], 0.50) / 1000.0, Percentile(allItem[k], 0.95) / 1000.0, Percentile(allItem[k], 0.99) / 1000.0,
			(allItem[k].empty() ? 0.0 : allItem[k].back() / 1000.0), allItem[k].size());
	}
	if (!everyItem.empty())
	{
		sort(everyItem.begin(), everyItem.end());
		printf("[summary] act all: p50/p95/p99/max = %.1f/%.1f/%.1f/%.1f ms (n=%zu)\n", Percentile(everyItem, 0.50) / 1000.0, Percentile(everyItem, 0.95) / 1000.0,
			Percentile(everyItem, 0.99) / 1000.0, everyItem.back() / 1000.0, everyItem.size());
	}
	if (GStat.tripStarted.load() > 0)
	{
		printf("[summary] trip: started=%lld done=%lld aborted=%lld questAccepted=%lld questCompleted=%lld quest rejected by QuestResult:",
			GStat.tripStarted.load(), GStat.tripDone.load(), GStat.tripAborted.load(), GStat.questAccepted.load(), GStat.questCompleted.load());
		for (int i = 0; i < 24; ++i)
			if (GStat.questRejectedBy[i].load() > 0) printf(" %d=%lld", i, GStat.questRejectedBy[i].load());
		printf("\n");
	}
	if (GStat.tradeRequestSent.load() > 0 || GStat.tradeRequestRecv.load() > 0)
	{
		static const char* const kTradeName[24] = { "NONE", "SUCCESS", "NO_TARGET", "TOO_FAR", "TARGET_BUSY", "DECLINED", "TIMEOUT", "CANCELLED", "DEAD", "DISCONNECTED",
			"LOCKED", "INVALID_OFFER", "INVENTORY_FULL", "GOLD_FULL", "BUSY", "NOT_ALLOWED", "DB_ERROR", "MOVED", "18", "19", "20", "21", "22", "23" };
		printf("[summary] trade: requestSent=%lld requestRecv=%lld offerSent=%lld confirmSent=%lld cancelSent=%lld end=%lld\n",
			GStat.tradeRequestSent.load(), GStat.tradeRequestRecv.load(), GStat.tradeOfferSent.load(), GStat.tradeConfirmSent.load(), GStat.tradeCancelSent.load(), GStat.tradeEnd.load());
		printf("[summary] trade end by TradeResult:");
		for (int i = 0; i < 24; ++i)
			if (GStat.tradeEndBy[i].load() > 0) printf(" %s=%lld", kTradeName[i], GStat.tradeEndBy[i].load());
		printf("\n[summary] trade rejected by TradeResult:");
		for (int i = 0; i < 24; ++i)
			if (GStat.tradeRejectBy[i].load() > 0) printf(" %s=%lld", kTradeName[i], GStat.tradeRejectBy[i].load());
		static const char* const kTradeReq[8] = { "REQUEST", "RESPOND", "SET_OFFER", "LOCK", "CONFIRM", "CANCEL", "6", "7" };
		printf("\n[summary] trade rejected by request:");
		for (int i = 0; i < 8; ++i)
			if (GStat.tradeRejectReq[i].load() > 0) printf(" %s=%lld", kTradeReq[i], GStat.tradeRejectReq[i].load());
		printf("\n");
	}
	if (GStat.auctionSent[0].load() + GStat.auctionSent[4].load() > 0)
	{
		static const char* const kAuctionReq[6] = { "search", "register", "buy", "cancel", "my", "claim" };
		static const char* const kAuctionName[32] = { "NONE", "SUCCESS", "NOT_IN_ROOM", "DEAD", "BUSY", "TOO_FREQUENT", "NOT_ALLOWED", "NO_LISTING", "SOLD", "OWN_ITEM",
			"NOT_ENOUGH_GOLD", "LISTING_LIMIT", "BAD_PRICE", "NO_ITEM", "IN_TRADE", "INVENTORY_FULL", "GOLD_FULL", "DB_ERROR", "TOO_FAR", "IN_DUNGEON", "TRY_LATER", "NO_MAIL",
			"NOT_ENOUGH_COUNT", "LISTING_BUSY", "ALREADY_CLOSED", "25", "26", "27", "28", "29", "30", "31" };
		printf("[summary] auction sent/ok:");
		for (int i = 0; i < 6; ++i) printf(" %s=%lld/%lld", kAuctionReq[i], GStat.auctionSent[i].load(), GStat.auctionOk[i].load());
		printf(" listRecv=%lld myRecv=%lld mailNotice=%lld\n[summary] auction result by AuctionResult:", GStat.auctionListRecv.load(), GStat.auctionMyRecv.load(), GStat.mailNoticeRecv.load());
		for (int i = 0; i < 32; ++i)
			if (GStat.auctionResultBy[i].load() > 0) printf(" %s=%lld", kAuctionName[i], GStat.auctionResultBy[i].load());
		printf("\n");
	}
	if (GConfig.hunt)
		printf("[summary] hunt: monsterAdded=%lld monsterDead(SC_DEAD)=%lld monsterRemoved(SC_REMOVE_OBJECT)=%lld damagePackets=%lld monsterAttacks(SC_MONSTER_ATTACK)=%lld telegraph=%lld bossPhase(SC_BOSS_PHASE)=%lld\n",
			GStat.monsterAdded.load(), GStat.monsterDead.load(), GStat.monsterRemoved.load(), GStat.damageRecv.load(), GStat.monsterAttackRecv.load(),
			GStat.telegraphRecv.load(), GStat.bossPhaseRecv.load());
	if (GStat.attackSent.load() > 0)
	{
		printf("[summary] attack: sent=%lld ok(own SC_PLAYER_ATTACK)=%lld rejected(SC_ATTACK_RESULT)=%lld by AttackResult:",
			GStat.attackSent.load(), GStat.attackOk.load(), GStat.attackRejected.load());
		for (int i = 0; i < 16; ++i)
			if (GStat.attackRejectedBy[i].load() > 0) printf(" %d=%lld", i, GStat.attackRejectedBy[i].load());
		printf("\n");
	}
	if (GStat.mpChangeRecv.load() > 0 || GStat.expRecv.load() > 0)
		printf("[summary] growth: mpChangeRecv=%lld expRecv=%lld\n", GStat.mpChangeRecv.load(), GStat.expRecv.load());
	if (GStat.selfDead.load() > 0 || GStat.reviveSent.load() > 0)
		printf("[summary] revive: selfDead(own SC_DEAD)=%lld reviveSent(CS_REVIVE)=%lld selfRevived(own SC_REVIVE)=%lld\n",
			GStat.selfDead.load(), GStat.reviveSent.load(), GStat.selfRevived.load());
	if (GConfig.aim)
		printf("[summary] aim: sent=%lld recv(SC_SKILL_AIM)=%lld ownOff(reject/timeout)=%lld\n",
			GStat.aimSent.load(), GStat.aimRecv.load(), GStat.aimOwnOff.load());
	if (GConfig.equipIntervalMs > 0)
	{
		printf("[summary] equip: sent=%lld ok(own SC_CHANGE_EQUIP)=%lld rejected(SC_CHANGE_EQUIP_RESULT)=%lld\n",
			GStat.equipSent.load(), GStat.equipOk.load(), GStat.equipRejected.load());
		printf("[summary] equip rejected by EquipResult:");
		for (int i = 0; i < 16; ++i)
			if (GStat.equipRejectedBy[i].load() > 0) printf(" %d=%lld", i, GStat.equipRejectedBy[i].load());
		printf("\n");
	}
	if (GStat.inventoryRecv.load() > 0 || GStat.giveSent.load() > 0)
	{
		printf("[summary] inventory: SC_INVENTORY=%lld SC_INVENTORY_UPDATE=%lld giveSent=%lld slotMoveSent=%lld itemRejected(SC_ITEM_RESULT)=%lld by ItemResult:",
			GStat.inventoryRecv.load(), GStat.inventoryUpdateRecv.load(), GStat.giveSent.load(), GStat.slotMoveSent.load(), GStat.itemRejected.load());
		for (int i = 0; i < 24; ++i)
			if (GStat.itemRejectedBy[i].load() > 0) printf(" %d=%lld", i, GStat.itemRejectedBy[i].load());
		printf("\n");
		if (GStat.shopBuySent.load() > 0 || GStat.shopSellSent.load() > 0)
			printf("[summary] shop: buySent=%lld sellSent=%lld\n", GStat.shopBuySent.load(), GStat.shopSellSent.load());
	}
	if (GStat.partyInviteSent.load() > 0 || GStat.partyStateRecv.load() > 0)
	{
		printf("[summary] party: inParty(now)=%d inviteSent=%lld inviteRecv(accepted)=%lld stateRecv=%lld leaveSent=%lld result(SC_PARTY_RESULT)=%lld by PartyResult:",
			GStat.partyIn.load(), GStat.partyInviteSent.load(), GStat.partyInviteRecv.load(), GStat.partyStateRecv.load(), GStat.partyLeaveSent.load(), GStat.partyResult.load());
		static const char* const kPartyResultName[16] = { "NONE", "NO_TARGET", "OTHER_CHANNEL", "TARGET_IN_PARTY", "TARGET_BUSY", "PARTY_FULL", "NOT_LEADER", "IN_DUNGEON",
			"DECLINED", "TIMEOUT", "NO_INVITE", "NOT_IN_PARTY", "TOO_FREQUENT", "13", "14", "15" };
		for (int i = 0; i < 16; ++i)
			if (GStat.partyResultBy[i].load() > 0) printf(" %s=%lld", kPartyResultName[i], GStat.partyResultBy[i].load());
		printf("\n");
	}
	if (GStat.portalSent.load() > 0)
		printf("[summary] portal: sent=%lld moved(SC_TELEPORT)=%lld\n", GStat.portalSent.load(), GStat.portalMoved.load());
	if (GStat.dungeonEnterSent.load() > 0 || GStat.dungeonEntered.load() > 0)
		printf("[summary] dungeon: enterSent=%lld entered=%lld exitSent=%lld cleared=%lld inDungeonNow=%d\n",
			GStat.dungeonEnterSent.load(), GStat.dungeonEntered.load(), GStat.dungeonExitSent.load(), GStat.dungeonCleared.load(), GStat.inDungeon.load());
	if (GStat.roomChange.load() > 0 || GStat.moveRejected.load() > 0)
	{
		printf("[summary] room: roomChange(SC_ROOM_CHANGE)=%lld moveRejected(SC_MOVE_RESULT)=%lld by MoveResult:",
			GStat.roomChange.load(), GStat.moveRejected.load());
		static const char* const kMoveResultName[8] = { "NONE", "DUNGEON_FULL", "NOT_LEADER", "DUNGEON_CLEARED", "TIMEOUT", "NOT_AVAILABLE", "6", "7" };
		for (int i = 0; i < 8; ++i)
			if (GStat.moveRejectedBy[i].load() > 0) printf(" %s=%lld", kMoveResultName[i], GStat.moveRejectedBy[i].load());
		printf("\n");
	}

	printf("[summary] result=%s%s\n", failWhy.empty() ? "PASS" : "FAIL", failWhy.c_str());
	return failWhy.empty() ? 0 : 2;
}
