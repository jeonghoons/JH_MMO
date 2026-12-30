// 플레이어 시각(PlayerClock) 단위 시험: 막혔다가 몰려 온 정상 이동은 보낸 간격대로 인정하고, 시계를 빨리 돌려도 서버 시각보다 앞서지 못한다.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Session/PlayerClock.h"

namespace
{
	const PlayerClock::Rule RULE{ 150, 2000 };   // MovementTable 1001과 같은 값
	constexpr uint64_t CLIENT = 7'000'000;       // 클라이언트 시계는 서버와 아무 상관 없는 값에서 시작한다
}

TEST(PlayerClock, SteadyPacketsKeepTheirSpacing)
{
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 1000);
	for (int i = 1; i <= 100; ++i)
		EXPECT_EQ(clock.Stamp(CLIENT + i * 200, 1000 + i * 200, RULE), 1000 + i * 200);
	EXPECT_EQ(clock.OffsetMs(), 0);
}

TEST(PlayerClock, StallWithinLimitIsFullyCredited)
{
	// 2초 막혔다가 200ms 간격 이동 10개가 한꺼번에 옴
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 1000);
	long long prev = 1000;
	for (int i = 1; i <= 10; ++i)
	{
		const long long player = clock.Stamp(CLIENT + i * 200, 3000, RULE);
		EXPECT_LE(abs(player - prev - 200), 3) << i;
		prev = player;
	}
	EXPECT_LE(abs(prev - 3000), 3);
	EXPECT_EQ(clock.LongDelays(), 1);
}

TEST(PlayerClock, StallBeyondLimitIsCut)
{
	// 5초 막히면 처음 2초 + 앞섬 허용치만 인정한다
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 1000);
	long long player = 0;
	for (int i = 1; i <= 25; ++i)
		player = clock.Stamp(CLIENT + i * 200, 6000, RULE);
	EXPECT_LE(player, 1000 + 200 + 2000 + 150 + 10);
	EXPECT_GE(player, 1000 + 200 + 2000);
	EXPECT_LE(abs(clock.OffsetMs() - (6000 - player + 150)), 1);   // 앞섬 허용치까지 쓴 상태라 밀림이 없을 때는 그만큼 이르다
}

TEST(PlayerClock, OffsetIgnoresCurrentLag)
{
	// 도착만 1.5초 밀린 사람: 서버가 5000에 부활시켰다면, 그 뒤에 보낸 이동은 5000 아래로 내려가지 않는다
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 1000);
	EXPECT_EQ(clock.Stamp(CLIENT + 2000, 4500, RULE), 3000 + 3);   // 밀림 1.5초(0.1%는 지워짐)
	EXPECT_EQ(clock.OffsetMs(), 0);
	EXPECT_GE(clock.Stamp(CLIENT + 4100, 6600, RULE), 5000);
}

TEST(PlayerClock, FastClientClockCannotOutrunServer)
{
	for (const double rate : { 1.2, 3.0, 1000.0 })
	{
		PlayerClock clock;
		clock.SyncFirst(CLIENT, 0);
		long long player = 0;
		for (int i = 1; i <= 1000; ++i)
			player = clock.Stamp(CLIENT + static_cast<uint64_t>(i * 200 * rate), i * 200, RULE);
		EXPECT_LE(player, 1000 * 200 + 150) << rate;
	}
}

TEST(PlayerClock, SlowClockIsForgivenOverTime)
{
	// PC 시계가 0.05% 느려도 밀림이 쌓여 나중의 막힘을 못 받는 일이 없어야 한다
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 0);
	for (int i = 1; i <= 90'000; ++i)   // 5시간
		clock.Stamp(CLIENT + static_cast<uint64_t>(i * 200 * 0.9995), i * 200, RULE);
	EXPECT_LT(clock.LagMs(), 5);
}

TEST(PlayerClock, NeverGoesBackAndSurvivesBadTimes)
{
	PlayerClock clock;
	long long prev = clock.Stamp(CLIENT, 1000, RULE);
	const uint64_t times[] = { 0, CLIENT - 5000, UINT64_MAX, 1, CLIENT, UINT64_MAX, 0 };
	long long arrival = 1000;
	for (const uint64_t t : times)
	{
		arrival += 100;
		const long long player = clock.Stamp(t, arrival, RULE);
		EXPECT_GE(player, prev);
		EXPECT_LE(player, arrival + 150);
		prev = player;
	}
}

TEST(PlayerClock, LatePingAfterFirstPacketIsIgnored)
{
	PlayerClock clock;
	clock.Stamp(CLIENT, 1000, RULE);
	clock.SyncFirst(CLIENT + 500, 1010);
	EXPECT_EQ(clock.Stamp(CLIENT + 200, 1200, RULE), 1200);
}

TEST(PlayerClock, JitterDoesNotLoseTime)
{
	// 도착이 80ms·320ms로 흔들려도 보낸 간격(200ms)대로 쌓인다
	PlayerClock clock;
	clock.SyncFirst(CLIENT, 0);
	long long arrival = 0, player = 0;
	for (int i = 1; i <= 100; ++i)
	{
		arrival += i % 2 ? 320 : 80;
		player = clock.Stamp(CLIENT + i * 200, arrival, RULE);
	}
	EXPECT_LE(abs(player - 20'000), 25);
}
