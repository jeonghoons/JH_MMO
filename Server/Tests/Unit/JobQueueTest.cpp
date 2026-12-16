// 잡 큐(JobQueue) 단위 시험 (SV2).
// 계약: 한 큐의 작업은 한 번에 한 스레드에서만, 넣은 순서대로(한 생산자 기준) 실행된다. 실행은 IOCP 워커가 맡는다.
// 첫 깨우기(RegisterJobs의 포스트)가 실패하면 실행 중 표시를 되돌리고, 재시도 타이머가 있으면 바깥 Push 없이 다시 깨운다(SV2, D-367).
// 시험 구조: 작업이 참조하는 상태를 워커보다 먼저 만들고, 워커를 안쪽 범위에서 멈춘(join) 뒤 판정한다 —
// 기다리기가 시간 초과로 끝나도 늦게 도는 작업이 사라진 지역 변수를 건드리지 않는다(Codex sv2-r1).
#include "CorePch.h"	// gtest보다 먼저 — gtest가 Windows.h를 먼저 끌어오면 WinSock 1과 2 헤더가 겹친다
#include <gtest/gtest.h>
#include "Job/JobQueue.h"
#include "Job/Timer.h"
#include "Network/IocpCore.h"

namespace
{
	// IOCP 워커 몇 개를 띄우고, 범위를 벗어날 때 멈춘다.
	class Workers
	{
	public:
		Workers(shared_ptr<IocpCore> core, int count) : _core(std::move(core))
		{
			for (int i = 0; i < count; ++i)
				_threads.emplace_back([this] { while (!_stop.load()) _core->Dispatch(10); });
		}
		~Workers()
		{
			_stop.store(true);
			for (thread& t : _threads) t.join();
		}
	private:
		shared_ptr<IocpCore> _core;
		atomic<bool> _stop = false;
		vector<thread> _threads;
	};

	bool WaitUntil(const function<bool()>& done, int timeoutMs)
	{
		const auto until = chrono::steady_clock::now() + chrono::milliseconds(timeoutMs);
		while (chrono::steady_clock::now() < until)
		{
			if (done()) return true;
			this_thread::sleep_for(chrono::milliseconds(1));
		}
		return done();
	}

	// 포스트를 시험이 조종하는 큐(포트 핸들 문제 흉내): allowPosts가 false인 동안 모든 실행 포스트가 실패한다.
	// holdFirst면 첫 포스트 호출이 releaseFirst까지 멈춘다 — 그동안 큐는 실행 표시를 켠 상태라 다른 Push는 포스트하지 않는다.
	class FlakyQueue : public JobQueue
	{
	public:
		explicit FlakyQueue(HANDLE iocp) : JobQueue(iocp) {}
		atomic<bool> allowPosts = false;
		atomic<bool> holdFirst = false;
		atomic<bool> firstEntered = false;
		atomic<bool> releaseFirst = false;
		atomic<bool> gateTimedOut = false;
		atomic<int> postCalls = 0;
	protected:
		bool PostJobEvent() override
		{
			if (postCalls.fetch_add(1) == 0 && holdFirst.load())
			{
				firstEntered.store(true);
				// 다른 Push가 이 포스트를 기다리게 되는 회귀면 시험 스레드가 풀어 주지 못한다 — 시험이 멈추지 않게 상한을 둔다
				const auto limit = chrono::steady_clock::now() + chrono::seconds(3);
				while (!releaseFirst.load())
				{
					if (chrono::steady_clock::now() > limit) { gateTimedOut.store(true); break; }
					this_thread::yield();
				}
			}
			if (!allowPosts.load())
			{
				::SetLastError(ERROR_INVALID_HANDLE);
				return false;
			}
			return JobQueue::PostJobEvent();
		}
	};

	// 시험 동안만 재시도 타이머를 지정한다(전역이라 끝나면 되돌림)
	struct RetryTimerScope
	{
		explicit RetryTimerScope(const shared_ptr<Timer>& timer) { JobQueue::SetPostRetryTimer(timer); }
		~RetryTimerScope() { JobQueue::SetPostRetryTimer({}); }
	};
}

// 생산자 4개가 동시에 넣어도: 모두 실행되고, 겹쳐 실행되지 않고, 생산자별 순서가 유지된다.
TEST(JobQueue, SerialAndOrderedUnderConcurrentPush)
{
	constexpr int PRODUCERS = 4;
	constexpr int JOBS_PER_PRODUCER = 2000;
	atomic<int> running = 0;
	atomic<int> overlaps = 0;
	atomic<int> executed = 0;
	atomic<int> orderErrors = 0;
	vector<atomic<int>> lastSeq(PRODUCERS);   // 직렬성이 깨져도 경합이 없도록 원자 교환으로 순번을 본다
	for (auto& seq : lastSeq) seq.store(-1);

	auto core = make_shared<IocpCore>();
	auto queue = make_shared<JobQueue>(core->GetHandle());
	bool allRan = false;
	{
		Workers workers(core, 4);
		vector<thread> producers;
		for (int p = 0; p < PRODUCERS; ++p)
		{
			producers.emplace_back([&, p] {
				for (int seq = 0; seq < JOBS_PER_PRODUCER; ++seq)
				{
					queue->Push(make_shared<Job>([&, p, seq] {
						if (running.fetch_add(1) != 0) overlaps.fetch_add(1);
						if (lastSeq[p].exchange(seq) != seq - 1) orderErrors.fetch_add(1);
						running.fetch_sub(1);
						executed.fetch_add(1);
					}));
				}
			});
		}
		for (thread& t : producers) t.join();
		allRan = WaitUntil([&] { return executed.load() == PRODUCERS * JOBS_PER_PRODUCER; }, 10'000);
	}   // 워커 정지 — 이 뒤로 작업이 돌지 않는다

	EXPECT_TRUE(allRan) << "실행된 작업 " << executed.load();
	EXPECT_EQ(overlaps.load(), 0);
	EXPECT_EQ(orderErrors.load(), 0);
	EXPECT_FALSE(queue->IsProcessing());   // 다 끝나면 실행 표시가 내려가 있다
}

// 작업 안에서 같은 큐에 넣은 작업은 지금 작업이 끝난 뒤 실행된다(재진입하지 않음).
TEST(JobQueue, PushFromInsideJobRunsAfterCurrent)
{
	mutex orderLock;
	vector<int> order;
	atomic<bool> done = false;
	auto record = [&](int n) { lock_guard<mutex> lock(orderLock); order.push_back(n); };

	auto core = make_shared<IocpCore>();
	auto queue = make_shared<JobQueue>(core->GetHandle());
	bool finished = false;
	{
		Workers workers(core, 2);
		queue->Push(make_shared<Job>([&] {
			record(1);
			queue->Push(make_shared<Job>([&] { record(3); done.store(true); }));
			record(2);
		}));
		finished = WaitUntil([&] { return done.load(); }, 5000);
	}

	EXPECT_TRUE(finished);
	EXPECT_EQ(order, (vector<int>{ 1, 2, 3 }));
}

// 첫 깨우기 포스트가 실패하면(무효 포트) 실행 중 표시를 되돌린다 — 고치기 전에는 true로 남아 큐가 영영 멈췄다.
// 재시도 타이머를 지정하지 않은 경우: 다음 Push가 다시 시도한다.
TEST(JobQueue, FailedFirstPostResetsProcessingFlag)
{
	atomic<int> executed = 0;
	auto queue = make_shared<JobQueue>(nullptr);   // PostQueuedCompletionStatus가 실패하는 핸들

	queue->Push(make_shared<Job>([&] { executed.fetch_add(1); }));
	EXPECT_FALSE(queue->IsProcessing());

	queue->Push(make_shared<Job>([&] { executed.fetch_add(1); }));
	EXPECT_FALSE(queue->IsProcessing());
	EXPECT_EQ(executed.load(), 0);   // 실행할 워커가 없으므로 아직 실행되지 않았다
}

// A가 첫 포스트를 쥐고 있는 동안 B가 들어오고(B는 포스트하지 않음) A의 포스트가 실패해도, 바깥 Push 없이 타이머 재시도로 회복해
// A·B가 각각 한 번씩 실행된다(Codex sv2-r1 지적 3 — 작업 안에서 다음 회차를 예약하는 주기 작업이 멈추지 않게).
// 실패가 이어지는 동안 재시도는 포스트만 다시 하므로 대기 작업 수가 늘지 않는다(sv2-r2 지적 1).
TEST(JobQueue, FailedFirstPostRecoversByRetryTimer)
{
	atomic<int> first = 0;
	atomic<int> second = 0;

	auto core = make_shared<IocpCore>();
	auto timer = make_shared<Timer>();
	RetryTimerScope retryScope(timer);
	auto queue = make_shared<FlakyQueue>(core->GetHandle());
	queue->holdFirst.store(true);
	bool retriedWhileFailing = false;
	int queuedWhileFailing = -1;
	int runWhileFailing = -1;
	bool recovered = false;
	{
		Workers workers(core, 2);
		thread producerA([&] { queue->Push(make_shared<Job>([&] { first.fetch_add(1); })); });
		const bool entered = WaitUntil([&] { return queue->firstEntered.load(); }, 2000);
		EXPECT_TRUE(entered);
		if (!entered) queue->releaseFirst.store(true);   // 시험이 어긋나도 스레드를 남기지 않는다
		queue->Push(make_shared<Job>([&] { second.fetch_add(1); }));   // A가 표시를 쥐고 있어 포스트하지 않고 돌아온다
		EXPECT_TRUE(queue->IsProcessing());
		queue->releaseFirst.store(true);                                // A의 포스트 실패
		producerA.join();

		// 재시도가 여러 번 실패하는 동안: 아무것도 실행되지 않고, 대기 작업은 A·B 둘 그대로
		retriedWhileFailing = WaitUntil([&] { return queue->postCalls.load() >= 4; }, 3000);
		queuedWhileFailing = queue->GetQueuedCount();
		runWhileFailing = first.load() + second.load();

		queue->allowPosts.store(true);
		recovered = WaitUntil([&] { return first.load() == 1 && second.load() == 1 && !queue->IsProcessing(); }, 3000);
	}
	timer->Stop();

	EXPECT_TRUE(retriedWhileFailing) << "포스트 시도 " << queue->postCalls.load();
	EXPECT_EQ(queuedWhileFailing, 2);
	EXPECT_EQ(runWhileFailing, 0);
	EXPECT_FALSE(queue->gateTimedOut.load()) << "B의 Push가 A의 포스트를 기다렸다";
	EXPECT_TRUE(recovered);
	EXPECT_EQ(first.load(), 1);
	EXPECT_EQ(second.load(), 1);
	EXPECT_EQ(queue->GetQueuedCount(), 0);
}
