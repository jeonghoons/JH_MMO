#pragma once
#include <atomic>

// DB 줄에 지금 넣은 작업이 얼마나 기다릴지 어림한다(DatabaseWorker::AcceptsNewRequest). 어느 스레드에서 불러도 된다.
class DbWaitEstimate
{
public:
	// 작업 하나의 실행 시간을 최근 평균에 넣는다.
	void AddRun(long long runUs)
	{
		long long avg = _avgRunUs.load(std::memory_order_relaxed);
		while (!_avgRunUs.compare_exchange_weak(avg, avg + (runUs - avg) / RECENT_RUNS, std::memory_order_relaxed)) {}
	}

	// 맨 앞 작업이 이미 기다린 시간과, 줄이 다 빠지는 데 걸릴 시간(줄 길이 × 최근 평균 ÷ 스레드 수) 가운데 큰 값(us).
	// 앞의 것만 보면 갑자기 느려졌을 때 늦게 알고, 뒤의 것만 보면 DB가 멈춰 끝나는 작업이 없을 때 알지 못한다.
	long long WaitUs(int queued, int running, int threads, long long oldestWaitUs) const
	{
		if (queued <= 0 || running < threads) return 0;   // 노는 스레드가 곧 꺼낸다
		const long long drainUs = _avgRunUs.load(std::memory_order_relaxed) * queued / threads;
		return drainUs > oldestWaitUs ? drainUs : oldestWaitUs;
	}

private:
	static constexpr int RECENT_RUNS = 8;
	std::atomic<long long> _avgRunUs{ 0 };
};
