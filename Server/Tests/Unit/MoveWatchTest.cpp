// 이동 의심 점수(MoveWatch)와 받는 패킷 수 상한(RecvLimiter) 단위 시험
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Game/Object/MoveWatch.h"
#include "Session/RecvLimiter.h"

namespace
{
	MoveWatch::Rule Rule()
	{
		MoveWatch::Rule rule;
		rule.scores = { 10, 10, 1, 100 };
		rule.decayPerSec = 1;
		rule.suspectScore = 100;
		rule.kickScore = 300;
		rule.logsPerSec = 5;
		return rule;
	}
}

TEST(MoveWatch, RepeatedSpeedingReachesSuspectThenKickOnce)
{
	MoveWatch watch;
	int suspects = 0, kicks = 0, kickAt = 0;
	for (int i = 1; i <= 100; ++i)
	{
		const MoveWatch::Report r = watch.Add(MoveOffense::Speed, i * 100, true, Rule());
		suspects += r.becameSuspect;
		if (r.reachedKick) { ++kicks; kickAt = i; }
	}
	EXPECT_EQ(suspects, 1);
	EXPECT_EQ(kicks, 1);
	EXPECT_EQ(kickAt, 31);   // 31번째: 310 - 3초에 3점
}

TEST(MoveWatch, OccasionalRejectsFadeAway)
{
	MoveWatch watch;
	for (int i = 1; i <= 200; ++i)
		EXPECT_FALSE(watch.Add(MoveOffense::Speed, i * 10'000LL, true, Rule()).becameSuspect);
	EXPECT_LE(watch.Score(), 10.0);
}

TEST(MoveWatch, InvalidValuesReachKickInThree)
{
	MoveWatch watch;
	EXPECT_TRUE(watch.Add(MoveOffense::Invalid, 1000, true, Rule()).becameSuspect);
	EXPECT_FALSE(watch.Add(MoveOffense::Invalid, 1000, true, Rule()).reachedKick);
	EXPECT_TRUE(watch.Add(MoveOffense::Invalid, 1000, true, Rule()).reachedKick);
}

TEST(MoveWatch, LateServerRecordsWithoutScore)
{
	MoveWatch watch;
	for (int i = 0; i < 100; ++i)
		EXPECT_FALSE(watch.Add(MoveOffense::Speed, 1000 + i, false, Rule()).reachedKick);
	EXPECT_EQ(watch.Score(), 0.0);
	EXPECT_EQ(watch.Summary(), "speed 100, lock 0, terrain 0, invalid 0");
}

TEST(MoveWatch, LogLinesAreCappedAndCounted)
{
	MoveWatch watch;
	int written = 0;
	for (int i = 0; i < 20; ++i)
		written += watch.Add(MoveOffense::Terrain, 5000 + i, true, Rule()).writeLog;
	EXPECT_EQ(written, 5);
	const MoveWatch::Report next = watch.Add(MoveOffense::Terrain, 6100, true, Rule());
	EXPECT_TRUE(next.writeLog);
	EXPECT_EQ(next.skippedLogs, 15);
}

TEST(RecvLimiter, NormalAndStalledTrafficPasses)
{
	RecvLimiter limiter;
	long long now = 1000;
	for (int i = 0; i < 10'000; ++i, now += 20)   // 초당 50개
		ASSERT_TRUE(limiter.OnPacket(now, 60, 3600)) << i;
	now += 60'000;                                 // 60초 막혔다가 그동안의 3,000개가 한꺼번에
	for (int i = 0; i < 3000; ++i)
		ASSERT_TRUE(limiter.OnPacket(now, 60, 3600)) << i;
}

TEST(RecvLimiter, FloodIsStopped)
{
	RecvLimiter limiter;
	int accepted = 0;
	while (accepted < 100'000 && limiter.OnPacket(1000, 60, 3600)) ++accepted;
	EXPECT_EQ(accepted, 3600);

	RecvLimiter off;
	for (int i = 0; i < 10'000; ++i)
		ASSERT_TRUE(off.OnPacket(1000, 0, 3600));
}
