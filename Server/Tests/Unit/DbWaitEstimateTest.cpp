// DB 줄의 예상 대기 시간(DbWaitEstimate) 단위 시험
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Db/DbWaitEstimate.h"

namespace
{
	constexpr int THREADS = 4;
}

TEST(DbWaitEstimate, NoWaitWhenQueueIsEmptyOrThreadIsIdle)
{
	DbWaitEstimate estimate;
	for (int i = 0; i < 50; ++i) estimate.AddRun(3'000'000);
	EXPECT_EQ(estimate.WaitUs(0, THREADS, THREADS, 0), 0);
	EXPECT_EQ(estimate.WaitUs(2, THREADS - 1, THREADS, 10), 0);
}

TEST(DbWaitEstimate, NormalLoadStaysFarBelowOneSecond)
{
	DbWaitEstimate estimate;
	for (int i = 0; i < 50; ++i) estimate.AddRun(3'000);
	EXPECT_LT(estimate.WaitUs(20, THREADS, THREADS, 5'000), 50'000);
}

TEST(DbWaitEstimate, SuddenSlowdownIsSeenBeforeOldestJobWaitsLong)
{
	// 3ms이던 작업이 264ms(CPU 부족 측정값)가 된다. 네 건만 끝나도 60건짜리 줄은 1초를 넘긴다고 본다
	DbWaitEstimate estimate;
	for (int i = 0; i < 50; ++i) estimate.AddRun(3'000);
	EXPECT_LT(estimate.WaitUs(60, THREADS, THREADS, 260'000), 1'000'000);
	for (int i = 0; i < THREADS; ++i) estimate.AddRun(264'000);
	EXPECT_GT(estimate.WaitUs(60, THREADS, THREADS, 260'000), 1'000'000);
}

TEST(DbWaitEstimate, StuckDatabaseIsSeenByOldestWait)
{
	DbWaitEstimate estimate;
	for (int i = 0; i < 50; ++i) estimate.AddRun(3'000);
	EXPECT_EQ(estimate.WaitUs(1, THREADS, THREADS, 1'500'000), 1'500'000);
}

TEST(DbWaitEstimate, RecoversAfterFastRuns)
{
	DbWaitEstimate estimate;
	for (int i = 0; i < 20; ++i) estimate.AddRun(264'000);
	for (int i = 0; i < 40; ++i) estimate.AddRun(3'000);
	EXPECT_LT(estimate.WaitUs(60, THREADS, THREADS, 0), 100'000);
}
