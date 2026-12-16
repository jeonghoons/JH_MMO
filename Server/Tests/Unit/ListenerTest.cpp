// 접속 받기(Listener) 단위 시험 (SV10): 받기를 걸지 못할 때 크래시 없이 멈추고, 주기 재시도로 다시 받는지 본다.
// 시험마다 IocpCore + 워커 스레드 1개 + ServerService(포트 0 — OS가 빈 포트를 고르고 GetBoundPort로 읽는다)를 띄운다.
// 세션 생성 실패는 팩토리가 nullptr을 돌려주는 것으로 만든다.
// 연결은 서버가 받지 않아도 OS 대기열에서 성립하므로(connect 성공), "받았다"는 NetStats::Accepts가 느는 것으로 판정한다.
#include "CorePch.h"	// gtest보다 먼저 — gtest가 Windows.h를 먼저 끌어오면 WinSock 1과 2 헤더가 겹친다
#include <gtest/gtest.h>
#include "Network/ServerService.h"
#include "Network/NetStats.h"

namespace
{
	class TestSession : public Session
	{
	protected:
		void OnRecvPacket(BYTE*, int) override {}
	};

	// 팩토리가 쓰는 값. 서비스와 Listener는 서로를 shared_ptr로 잡아(기존 구조) 시험이 끝나도 사라지지 않고 팩토리를 계속 들고 있으므로,
	// 시험 객체와 따로 둔다. 같은 이유로 서비스 객체·IOCP 핸들·서비스 생성자의 WSAStartup 한 번이 시험마다 남는다(리슨 소켓은 StopAccept가 닫는다).
	struct FactoryState
	{
		atomic<int> calls = 0;
		// 호출 번호(0부터)가 [failBegin, failEnd)이면 nullptr
		int failBegin = 0;
		int failEnd = 0;
		// 이 번호의 호출은 세션을 만든 뒤 release가 켜질 때까지 돌아가지 않는다(-1 = 없음) — 그 사이에 다른 스레드의 일을 끼워 넣는다.
		// BLOCK_LIMIT_MS 안에 풀리지 않으면 그냥 돌아가고 releaseTimedOut을 남긴다(시험이 멈춰 서지 않게 — TearDown이 실패로 센다)
		int blockAt = -1;
		atomic<bool> blocked = false;
		atomic<bool> release = false;
		atomic<bool> releaseTimedOut = false;

		mutex lock;
		vector<weak_ptr<Session>> created;	// 만든 세션(호출 순서, 실패한 호출은 빈 항목)

		weak_ptr<Session> Created(int call)
		{
			lock_guard<mutex> guard(lock);
			return call < static_cast<int>(created.size()) ? created[call] : weak_ptr<Session>();
		}
	};

	constexpr int WAIT_MS = 3000;
	constexpr int STOP_LIMIT_MS = 2000;		// 팩토리가 붙잡힌 동안 StopAccept가 돌아와야 하는 시간
	constexpr int BLOCK_LIMIT_MS = 10000;	// 팩토리가 풀리기를 기다리는 상한
	// 멈춤에 들어가기까지 받기를 시도하는 횟수(처음 1번 + 즉시 재시도)
	constexpr int ATTEMPTS_PER_STALL = Listener::ACCEPT_RETRY_LIMIT + 1;

	template<typename Condition>
	bool WaitUntil(Condition condition, int timeoutMs = WAIT_MS)
	{
		const ULONGLONG until = ::GetTickCount64() + timeoutMs;
		while (condition() == false)
		{
			if (::GetTickCount64() >= until)
				return false;
			::Sleep(5);
		}
		return true;
	}

}

class ListenerTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		WSADATA wsaData;
		ASSERT_EQ(::WSAStartup(MAKEWORD(2, 2), &wsaData), 0);
		_wsaStarted = true;
		_sessionObjectsBefore = NetStats::SessionObjects.load();
		_acceptsBefore = NetStats::Accepts.load();
		_acceptFailsBefore = NetStats::AcceptFails.load();
	}

	void TearDown() override
	{
		_factory->release.store(true);	// 시험이 중간에 실패해도 팩토리에서 기다리던 스레드가 풀리게
		for (SOCKET client : _clients)
			if (client != INVALID_SOCKET)
				::closesocket(client);
		if (_service != nullptr)
		{
			// 리슨 소켓을 닫으면 걸려 있던 받기가 실패로 끝나 그 세션이 풀리고, 클라이언트가 닫힌 세션은 0바이트 수신으로 스스로 끊는다.
			// 워커가 그 완료들을 처리해 세션이 모두 사라진 뒤에 워커를 멈춘다.
			_service->StopAccept();
			EXPECT_TRUE(WaitUntil([&] {
				for (const shared_ptr<Session>& session : _service->SnapshotSessions())
					session->Disconnect(L"Test end");
				return NetStats::SessionObjects.load() == _sessionObjectsBefore;
			})) << "시험이 끝난 뒤 남은 세션 객체 " << NetStats::SessionObjects.load() - _sessionObjectsBefore;
		}
		if (_worker.joinable())
		{
			_stopWorker.store(true);
			::PostQueuedCompletionStatus(_iocpCore->GetHandle(), 0, 0, nullptr);
			_worker.join();
		}
		EXPECT_FALSE(_factory->releaseTimedOut.load()) << "팩토리가 제한 시간 안에 풀리지 않음";
		if (_wsaStarted)
			::WSACleanup();
	}

	// 팩토리 호출 [failBegin, failEnd)가 nullptr을 돌려주는 서비스를 띄운다(워커 1개).
	void StartService(int failBegin, int failEnd)
	{
		_factory->failBegin = failBegin;
		_factory->failEnd = failEnd;
		_iocpCore = make_shared<IocpCore>();
		_service = make_shared<ServerService>(NetAddress(L"127.0.0.1", 0), _iocpCore,
			[state = _factory]() -> shared_ptr<Session> {
				const int call = state->calls.fetch_add(1);
				shared_ptr<Session> session;
				if (call < state->failBegin || call >= state->failEnd)
					session = make_shared<TestSession>();
				{
					lock_guard<mutex> guard(state->lock);
					if (static_cast<int>(state->created.size()) <= call)
						state->created.resize(call + 1);
					state->created[call] = session;
				}
				if (call == state->blockAt)
				{
					state->blocked.store(true);
					if (WaitUntil([&] { return state->release.load(); }, BLOCK_LIMIT_MS) == false)
						state->releaseTimedOut.store(true);
				}
				return session;
			});
		_worker = thread([this] {
			while (_stopWorker.load() == false)
				_iocpCore->Dispatch();
		});
		ASSERT_TRUE(_service->Start());
		_port = _service->GetBoundPort();
		ASSERT_NE(_port, 0);
	}
	// 처음 failFirst번이 실패하는 서비스
	void StartService(int failFirst) { StartService(0, failFirst); }

	// 팩토리가 blockAt 호출에서 붙잡힌 동안 다른 스레드에서 StopAccept를 부른다. 제한 시간 안에 돌아왔는지를 돌려준다.
	// 돌아오든 못 돌아오든 팩토리를 풀고 그 스레드를 기다린 뒤 끝나므로, 닫기가 세션 생성을 기다리게 되는 회귀(락 범위가 넓어짐)가
	// 생겨도 시험이 멈춰 서지 않고 실패한다. 팩토리가 붙잡히지 않았으면 false.
	bool StopAcceptWhileFactoryBlocked()
	{
		const bool blocked = WaitUntil([&] { return _factory->blocked.load(); });
		atomic<bool> returned = false;
		thread stopper([&] {
			_service->StopAccept();
			returned.store(true);
		});
		const bool inTime = WaitUntil([&] { return returned.load(); }, STOP_LIMIT_MS);
		_factory->release.store(true);
		stopper.join();
		return blocked && inTime;
	}

	void CloseClient(size_t index)
	{
		::closesocket(_clients[index]);
		_clients[index] = INVALID_SOCKET;
	}

	// 서버에 연결한다(받아 주지 않아도 OS 대기열에서 성립한다).
	void ConnectClient()
	{
		SOCKET client = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		ASSERT_NE(client, INVALID_SOCKET);
		_clients.push_back(client);

		SOCKADDR_IN address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
		address.sin_port = ::htons(_port);
		ASSERT_NE(::connect(client, reinterpret_cast<SOCKADDR*>(&address), sizeof(address)), SOCKET_ERROR) << "WSA 오류 " << ::WSAGetLastError();
	}

	long long Accepted() const { return NetStats::Accepts.load() - _acceptsBefore; }
	long long AcceptFails() const { return NetStats::AcceptFails.load() - _acceptFailsBefore; }
	bool WaitAccepted(long long count) { return WaitUntil([&] { return Accepted() >= count; }); }

protected:
	shared_ptr<FactoryState> _factory = make_shared<FactoryState>();
	shared_ptr<IocpCore> _iocpCore;
	shared_ptr<ServerService> _service;
	USHORT _port = 0;

private:
	thread _worker;
	atomic<bool> _stopWorker = false;
	vector<SOCKET> _clients;
	bool _wsaStarted = false;
	int _sessionObjectsBefore = 0;
	long long _acceptsBefore = 0;
	long long _acceptFailsBefore = 0;
};

// 기준: 실패가 없으면 연결을 받을 때마다 다음 받기를 다시 건다
TEST_F(ListenerTest, AcceptsConnectionsOneAfterAnother)
{
	StartService(0);
	ASSERT_FALSE(_service->IsAcceptStalled());

	for (int i = 1; i <= 3; i++)
	{
		ConnectClient();
		ASSERT_TRUE(WaitAccepted(i)) << i << "번째 연결을 받지 못함";
	}
	EXPECT_EQ(Accepted(), 3);
	EXPECT_EQ(AcceptFails(), 0);
	EXPECT_FALSE(_service->IsAcceptStalled());
}

// 세션을 계속 만들지 못하면 크래시 없이 멈추고(고치기 전에는 nullptr 역참조), 재시도가 다시 걸면 기다리던 연결을 받는다
TEST_F(ListenerTest, StallsWhenSessionCreationFailsAndResumesOnRetry)
{
	StartService(ATTEMPTS_PER_STALL);

	ASSERT_TRUE(_service->IsAcceptStalled());
	EXPECT_EQ(_factory->calls.load(), ATTEMPTS_PER_STALL);
	EXPECT_EQ(AcceptFails(), ATTEMPTS_PER_STALL);

	// 멈춘 동안에는 연결이 대기열에만 있다
	ConnectClient();
	::Sleep(300);
	EXPECT_EQ(Accepted(), 0);

	_service->RetryAcceptIfStalled();

	EXPECT_FALSE(_service->IsAcceptStalled());
	ASSERT_TRUE(WaitAccepted(1)) << "다시 건 뒤에도 기다리던 연결을 받지 못함";

	// 다시 걸린 뒤에는 평소처럼 이어서 받는다
	ConnectClient();
	ASSERT_TRUE(WaitAccepted(2));
	EXPECT_EQ(AcceptFails(), ATTEMPTS_PER_STALL);
}

// 재시도 때도 실패가 이어지면 다시 멈춤으로 돌아가고, 풀린 뒤의 재시도에서 받는다
TEST_F(ListenerTest, StaysStalledWhileRetriesKeepFailing)
{
	StartService(ATTEMPTS_PER_STALL * 2 + 1);
	ASSERT_TRUE(_service->IsAcceptStalled());

	_service->RetryAcceptIfStalled();
	ASSERT_TRUE(_service->IsAcceptStalled());
	EXPECT_EQ(_factory->calls.load(), ATTEMPTS_PER_STALL * 2);

	// 한 번 더 실패한 뒤 즉시 재시도에서 걸린다
	_service->RetryAcceptIfStalled();
	EXPECT_FALSE(_service->IsAcceptStalled());
	EXPECT_EQ(_factory->calls.load(), ATTEMPTS_PER_STALL * 2 + 2);
	EXPECT_EQ(AcceptFails(), ATTEMPTS_PER_STALL * 2 + 1);

	ConnectClient();
	ASSERT_TRUE(WaitAccepted(1));
}

// 멈춤이 아닐 때의 재시도는 아무것도 하지 않는다(걸려 있는 받기와 같은 이벤트로 AcceptEx를 겹쳐 걸면 안 된다)
TEST_F(ListenerTest, RetryDoesNothingWhenNotStalled)
{
	StartService(0);
	const int callsBefore = _factory->calls.load();

	for (int i = 0; i < 5; i++)
		_service->RetryAcceptIfStalled();

	EXPECT_EQ(_factory->calls.load(), callsBefore);
	ConnectClient();
	ASSERT_TRUE(WaitAccepted(1));
	EXPECT_EQ(AcceptFails(), 0);
}

// 닫은 뒤(정상 종료)에는 멈춤 상태였어도 재시도가 받기를 다시 걸지 않는다
TEST_F(ListenerTest, RetryAfterStopAcceptDoesNotRegister)
{
	StartService(ATTEMPTS_PER_STALL);
	ASSERT_TRUE(_service->IsAcceptStalled());
	const int callsBefore = _factory->calls.load();

	_service->StopAccept();
	_service->RetryAcceptIfStalled();

	EXPECT_EQ(_factory->calls.load(), callsBefore);
}

// 받은 뒤 다음 받기를 걸지 못해 멈춰도, 방금 받은 세션은 받기 이벤트에 붙잡혀 남지 않는다 — 연결이 끊기면 재시도 전에도 사라진다
TEST_F(ListenerTest, StallAfterAcceptDoesNotKeepAcceptedSession)
{
	StartService(1, 1 + ATTEMPTS_PER_STALL);	// 첫 세션만 성공, 그 뒤 멈출 때까지 실패

	ConnectClient();
	ASSERT_TRUE(WaitAccepted(1));
	ASSERT_TRUE(WaitUntil([&] { return _service->IsAcceptStalled(); }));
	const weak_ptr<Session> first = _factory->Created(0);
	ASSERT_FALSE(first.expired());	// 연결돼 있는 동안은 서비스의 세션 목록이 잡는다

	CloseClient(0);

	EXPECT_TRUE(WaitUntil([&] { return first.expired(); })) << "끊긴 세션이 멈춤 상태의 받기 이벤트에 남아 있음";
	EXPECT_TRUE(_service->IsAcceptStalled());

	_service->RetryAcceptIfStalled();
	EXPECT_FALSE(_service->IsAcceptStalled());
	ConnectClient();
	ASSERT_TRUE(WaitAccepted(2));
}

// 재시도가 세션을 만드는 사이에 StopAccept가 끼어들면, 닫힌 리슨 소켓으로 AcceptEx를 부르지 않고 조용히 끝난다
TEST_F(ListenerTest, StopAcceptDuringRetryDoesNotRegister)
{
	StartService(ATTEMPTS_PER_STALL);
	ASSERT_TRUE(_service->IsAcceptStalled());
	const int acceptExBefore = _service->AcceptExCallCount();
	const long long failsBefore = AcceptFails();
	const int blockedCall = _factory->calls.load();
	_factory->blockAt = blockedCall;

	thread retry([&] { _service->RetryAcceptIfStalled(); });
	const bool stoppedInTime = StopAcceptWhileFactoryBlocked();
	retry.join();
	ASSERT_TRUE(stoppedInTime) << "세션을 만드는 동안 StopAccept가 돌아오지 않음";

	EXPECT_EQ(_service->AcceptExCallCount(), acceptExBefore);
	EXPECT_EQ(_factory->calls.load(), blockedCall + 1);
	EXPECT_EQ(AcceptFails(), failsBefore);
	EXPECT_FALSE(_service->IsAcceptStalled());
	EXPECT_TRUE(_factory->Created(blockedCall).expired()) << "닫힌 뒤 만든 세션이 남아 있음";
}

// 완료 워커가 다음 받기의 세션을 만드는 사이에 StopAccept가 끼어들어도 같다
TEST_F(ListenerTest, StopAcceptDuringWorkerRegisterDoesNotRegister)
{
	StartService(0);
	_factory->blockAt = 1;	// 첫 연결을 받은 워커가 다음 받기를 걸려고 부르는 호출
	const int acceptExBefore = _service->AcceptExCallCount();

	ConnectClient();
	ASSERT_TRUE(WaitAccepted(1));
	ASSERT_TRUE(StopAcceptWhileFactoryBlocked()) << "세션을 만드는 동안 StopAccept가 돌아오지 않음";

	EXPECT_TRUE(WaitUntil([&] { return _factory->Created(1).expired(); })) << "닫힌 뒤 만든 세션이 남아 있음";
	EXPECT_EQ(_service->AcceptExCallCount(), acceptExBefore);
	EXPECT_EQ(_factory->calls.load(), 2);
	EXPECT_EQ(AcceptFails(), 0);
	EXPECT_FALSE(_service->IsAcceptStalled());
}

// 세션 생성이 실패로 끝나는 사이에 StopAccept가 끼어들면, 그 실패는 세지 않고 멈춤 상태(와 멈춤 Error)도 남기지 않는다
TEST_F(ListenerTest, StopAcceptDuringFailingSessionCreationLeavesNoStall)
{
	StartService(ATTEMPTS_PER_STALL * 2);	// 시작 때 멈추고, 재시도의 시도도 모두 실패
	ASSERT_TRUE(_service->IsAcceptStalled());
	const int acceptExBefore = _service->AcceptExCallCount();
	const long long failsBefore = AcceptFails();
	const int lastCall = _factory->calls.load() + Listener::ACCEPT_RETRY_LIMIT;	// 재시도의 마지막(멈춤으로 들어갈) 호출
	_factory->blockAt = lastCall;

	thread retry([&] { _service->RetryAcceptIfStalled(); });
	const bool stoppedInTime = StopAcceptWhileFactoryBlocked();
	retry.join();
	ASSERT_TRUE(stoppedInTime) << "세션을 만드는 동안 StopAccept가 돌아오지 않음";

	// 닫기 전의 실패 3번만 세어지고, 닫힌 뒤 돌아온 마지막 실패는 세지 않는다
	EXPECT_EQ(AcceptFails(), failsBefore + Listener::ACCEPT_RETRY_LIMIT);
	EXPECT_EQ(_factory->calls.load(), lastCall + 1);
	EXPECT_EQ(_service->AcceptExCallCount(), acceptExBefore);
	EXPECT_FALSE(_service->IsAcceptStalled());
}
