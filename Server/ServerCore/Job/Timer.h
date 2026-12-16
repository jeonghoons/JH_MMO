#pragma once
#include "Job/JobQueue.h"
#include "Utils/ConcurrentQueue.h"
#include <concurrent_priority_queue.h>

using TimePoint = std::chrono::steady_clock::time_point;

struct TimerItem
{
    bool operator<(const TimerItem& other) const 
    {
        return executeTime > other.executeTime;
    }
    TimerItem() = default;
    TimerItem(TimePoint time, std::shared_ptr<Job> job, std::shared_ptr<JobQueue> jobQueue)
        : executeTime(time), job(std::move(job)), jobQueue(jobQueue) {
    }
    TimerItem(TimePoint time, function<void()> call)
        : executeTime(time), call(std::move(call)) {
    }

    TimePoint executeTime{};                  
    shared_ptr<Job> job{};               
    weak_ptr<JobQueue> jobQueue{};    
    function<void()> call{};   // 있으면 잡 큐에 넣지 않고 타이머 스레드에서 바로 부른다(ReserveCall)

};

class Timer
{
public:
    Timer()
    {
        _thread = std::make_unique<std::thread>(&Timer::Run, this);
    }

    ~Timer()
    {
        Stop();
    }

    // 타이머 스레드를 멈추고 기다린다(CC3 정상 종료). 남은 예약은 실행하지 않고 버린다. 두 번 불러도 된다.
    void Stop()
    {
        {
            lock_guard<mutex> lock(_timerQueue.GetMutex());
            _stopping = true;
        }
        _timerQueue.GetCV().notify_all();
        if (_thread && _thread->joinable())
            _thread->join();
    }

    // 타이머 작업 예약 메소드
    template<typename T, typename... Arguments>
    void Reserve(DWORD milliseconds,shared_ptr<JobQueue> jobQueue, shared_ptr<T> owner, void(T::* memFunc)(Arguments...), Arguments&&... args)
    {
        TimePoint executeTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        shared_ptr<Job> job = std::make_shared<Job>(owner, memFunc, std::forward<Arguments>(args)...);

        TimerItem item = TimerItem(executeTime, std::move(job), jobQueue);
        _timerQueue.Push(item);
    }

    // 이미 만든 작업을 예약한다(오너를 약한 참조로 잡는 작업 등 — 사용 예: GameServer Room::ReserveJob).
    void Reserve(DWORD milliseconds, shared_ptr<JobQueue> jobQueue, shared_ptr<Job> job)
    {
        TimePoint executeTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        TimerItem item = TimerItem(executeTime, std::move(job), jobQueue);
        _timerQueue.Push(item);
    }

    // 잡 큐에 작업을 넣지 않고 타이머 스레드에서 call을 부른다(SV2, D-367 — JobQueue의 포스트 재시도 전용).
    // call은 짧고 막히지 않아야 한다. Stop 뒤의 예약은 실행되지 않고 Timer가 사라질 때 함께 버려진다.
    void ReserveCall(DWORD milliseconds, function<void()> call)
    {
        TimePoint executeTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        _timerQueue.Push(TimerItem(executeTime, std::move(call)));
    }

private:
    void Run();


private:
    // concurrency::concurrent_queue<TimerItem> _timerQueue;
    ConcurrentPQ<TimerItem> _timerQueue;
    unique_ptr<std::thread> _thread;
    bool _stopping = false;   // 큐 뮤텍스 안에서만 읽고 쓴다
};




