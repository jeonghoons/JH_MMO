#include "CorePch.h"
#include "Job/Timer.h"

void Timer::Run()
{
    using namespace std::chrono;
    mutex& queueMutex = _timerQueue.GetMutex();
    condition_variable& queueCV = _timerQueue.GetCV();
    priority_queue<TimerItem>& queue = _timerQueue.GetQueueUnsafe();

    unique_lock<mutex> lock(queueMutex);

    while (!_stopping)
    {
        // 예약이 없으면 Push의 notify까지 잠든다.
        if (queue.empty())
        {
            queueCV.wait(lock);
            continue;
        }

        // 가장 이른 예약 시각까지 잠든다. 더 이른 예약이 Push되면 깨어나서 다시 계산한다.
        TimePoint nextTime = queue.top().executeTime;
        if (steady_clock::now() < nextTime)
        {
            queueCV.wait_until(lock, nextTime);
            continue;
        }

        vector<TimerItem> readyJobs;
        const TimePoint now = steady_clock::now();
        while (!queue.empty() && queue.top().executeTime <= now)
        {
            readyJobs.push_back(queue.top());
            queue.pop();
        }

        // JobQueue::Push가 IOCP에 포스트하므로 락을 풀고 실행한다.
        lock.unlock();
        for (TimerItem& jobItem : readyJobs)
        {
            if (jobItem.call)
                jobItem.call();
            else if (shared_ptr<JobQueue> jobQueue = jobItem.jobQueue.lock())
            {
                jobQueue->Push(std::move(jobItem.job));
            }
        }
        lock.lock();
    }
    // 멈춤(Stop): 남은 예약은 실행하지 않는다 — 소유자(Room 등)를 붙잡은 작업이 함께 풀린다.
    while (!queue.empty())
        queue.pop();
}
