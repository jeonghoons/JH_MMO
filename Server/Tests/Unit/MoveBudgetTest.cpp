// 이동 예산(속도 검증) 단위 시험 (SV2).
// Room::PlayerMove는 이동 거리를 "예산"에서 쓴다: 경과 시간 × 속도 상한만큼 쌓이고(상한 = MoveBudgetMs 분량),
// 속도 상한 = 스탯 MoveSpeed × SpeedTolerance × 조준 배율. 여유(MoveSlackMs 분량)로 더 간 거리는 빚으로 남는다. 이동 잠금 동안은 쌓이지 않고, 잠금 시작 때 MoveLockSlackMs 분량으로 줄어든다(D-199).
// 실제 Player 함수(AccrueMoveBudget·CanAffordMove·SpendMoveBudget·BeginMoveLock·GetMoveSpeedLimit — Room::PlayerMove가 부르는 것)를 부른다.
// 스탯은 시험용 파생 클래스가 넣는다(DataManager 없이). 지형(내비메시) 검사는 회귀가 맡는다.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Game/Object/Player.h"

namespace
{
	class TestPlayer : public Player
	{
	public:
		explicit TestPlayer(float moveSpeed) : Player(nullptr, Protocol::PlayerType{})
		{
			_objectInfo.mutable_stat()->set_move_speed(moveSpeed);
		}
	};

	// MovementTable 1001과 같은 값. 다른 값으로 시험하면 실제 표에서만 생기는 구멍을 놓친다
	MovementData Rule()
	{
		MovementData rule{};
		rule.speedTolerance = 1.2f;
		rule.moveBudgetMs = 1000;
		rule.moveSlackMs = 100;       // 속도 500이면 50cm
		rule.moveLockSlackMs = 240;   // 속도 500이면 120cm
		return rule;
	}

	constexpr float SPEED = 500.f;   // PlayerStatTable.MoveSpeed. 속도 상한 = 500 × 1.2 = 600cm/s

	// Room::PlayerMove와 같은 순서(적립 → 판정 → 차감)로 이동 하나를 처리한다. 지형은 통과로 본다
	bool TryMove(Player& player, float distCm, long long nowMs, const MovementData& rule)
	{
		player.AccrueMoveBudget(nowMs, rule);
		if (!player.CanAffordMove(distCm, nowMs, rule)) return false;
		player.SpendMoveBudget(distCm);
		return true;
	}
}

TEST(MoveBudget, SpeedLimitUsesToleranceAndAim)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	EXPECT_FLOAT_EQ(player->GetMoveSpeedLimit(rule), 600.f);
	player->aim.speedMul = 0.5f;   // 스킬 조준 중
	EXPECT_FLOAT_EQ(player->GetMoveSpeedLimit(rule), 300.f);
}

TEST(MoveBudget, AccruesWithElapsedTimeUpToCap)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 10'000;

	player->AccrueMoveBudget(10'200, rule);            // 0.2초 × 600
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 120.f);
	EXPECT_EQ(player->moveGuard.lastAccrueMs, 10'200);

	player->AccrueMoveBudget(20'000, rule);            // 오래 쉬어도 상한 = 1초 분량
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 600.f);
}

TEST(MoveBudget, SlackIsOwedUntilRepaid)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.budgetCm = 100.f;
	EXPECT_TRUE(player->CanAffordMove(150.f, 0, rule));     // 예산 100 + 여유 50 딱 맞음
	EXPECT_FALSE(player->CanAffordMove(150.5f, 0, rule));

	player->SpendMoveBudget(150.f);                         // 여유로 더 간 50은 빚으로 남는다
	EXPECT_FALSE(player->CanAffordMove(1.f, 0, rule));      // 시간이 지나 갚기 전에는 더 갈 수 없다
	EXPECT_TRUE(player->CanAffordMove(0.f, 0, rule));       // 제자리에서 도는 것은 된다

	player->AccrueMoveBudget(100, rule);                    // 0.1초 × 600 = 60: 빚 50을 갚고 10이 남음
	EXPECT_TRUE(player->CanAffordMove(60.f, 100, rule));
	EXPECT_FALSE(player->CanAffordMove(61.f, 100, rule));
}

TEST(MoveBudget, AverageSpeedNeverExceedsLimit)
{
	// 규칙: 어떤 속도와 간격으로 보내도 받아들인 거리 합계 <= 처음 예산 + 여유 + 속도 상한 × 시간.
	// 여유를 패킷마다 새로 주면 50ms마다 50cm가 더해져 상한의 두 배를 넘긴다.
	const MovementData rule = Rule();
	for (const long long stepMs : { 50LL, 55LL, 100LL, 200LL, 500LL })
	{
		for (const float speed : { 700.f, 1000.f, 1400.f, 1600.f, 3000.f })
		{
			auto player = make_shared<TestPlayer>(SPEED);
			player->moveGuard.budgetCm = 600.f;             // 쉬면서 예산을 가득 모은 상태
			float accepted = 0.f;
			long long now = 0;
			while (now < 20'000)
			{
				now += stepMs;
				const float dist = speed * stepMs / 1000.f;
				if (TryMove(*player, dist, now, rule)) accepted += dist;
			}
			EXPECT_LE(accepted, 600.f + 50.f + 600.f * now / 1000.f + 1.f) << "간격 " << stepMs << "ms, 속도 " << speed;
		}
	}
}

TEST(MoveBudget, NormalMoveIsNeverRejected)
{
	const MovementData rule = Rule();

	// 방에 막 들어온 상태(예산 0)에서 200ms마다 정상 속도로 걷는다
	auto walker = make_shared<TestPlayer>(SPEED);
	for (long long t = 200; t <= 10'000; t += 200)
		ASSERT_TRUE(TryMove(*walker, 100.f, t, rule)) << "t=" << t;

	// 도착 간격이 80ms와 320ms로 번갈아 흔들려도(보낸 간격은 200ms) 통과한다
	auto jitter = make_shared<TestPlayer>(SPEED);
	long long now = 0;
	for (int i = 0; i < 50; ++i)
	{
		now += (i % 2 == 0) ? 320 : 80;
		ASSERT_TRUE(TryMove(*jitter, 100.f, now, rule)) << "i=" << i;
	}

	// 1초 막혔다가 밀린 거리가 한 번에 와도 통과하고, 이어서 정상 속도로 걸을 수 있다
	ASSERT_TRUE(TryMove(*jitter, 500.f, now + 1000, rule));
	for (long long t = now + 1200; t <= now + 5000; t += 200)
		ASSERT_TRUE(TryMove(*jitter, 100.f, t, rule)) << "t=" << t;
}

TEST(MoveBudget, SlackFollowsMoveSpeed)
{
	// 여유는 시간으로 정하므로 이동 속도가 바뀌면 함께 늘고 준다. 조준 배율은 곱하지 않는다
	const MovementData rule = Rule();
	for (const float speed : { 300.f, 500.f, 800.f })
	{
		auto player = make_shared<TestPlayer>(speed);
		player->aim.speedMul = 0.4f;
		EXPECT_TRUE(player->CanAffordMove(speed * 0.1f, 0, rule));
		EXPECT_FALSE(player->CanAffordMove(speed * 0.1f + 1.f, 0, rule));
		player->moveGuard.budgetCm = 10'000.f;
		player->BeginMoveLock(0, 600, rule);
		EXPECT_LE(player->moveGuard.budgetCm, speed * 0.24f);
	}
}

TEST(MoveBudget, EarlierTimeDoesNotRewindOrPay)
{
	// 서버가 예산을 다시 시작한 시각보다 이른 이동이 오면 쌓이지 않고, 그 구간을 두 번 받지도 않는다
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 1000;
	player->AccrueMoveBudget(400, rule);
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 0.f);
	EXPECT_EQ(player->moveGuard.lastAccrueMs, 1000);
	player->AccrueMoveBudget(1100, rule);
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 60.f);
}

TEST(MoveBudget, MoveLockStopsAccrualAndTrimsBudget)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 0;
	player->AccrueMoveBudget(1000, rule);
	ASSERT_FLOAT_EQ(player->moveGuard.budgetCm, 600.f);

	player->BeginMoveLock(1000, 600, rule);            // 1.0초 ~ 1.6초 잠금
	EXPECT_TRUE(player->IsMoveLocked(1599));
	EXPECT_FALSE(player->IsMoveLocked(1600));
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 120.f); // MoveLockSlackMs 분량(120cm)까지 줄어듦

	player->AccrueMoveBudget(1500, rule);              // 잠금 중에는 쌓이지 않음
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 120.f);

	// 잠금 중에는 여유가 없다: 남긴 120까지만
	EXPECT_TRUE(player->CanAffordMove(120.f, 1500, rule));
	EXPECT_FALSE(player->CanAffordMove(121.f, 1500, rule));

	player->AccrueMoveBudget(1800, rule);              // 잠금이 끝난 1.6초부터만 쌓임: 0.2초 × 600
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 240.f);
	EXPECT_TRUE(player->CanAffordMove(290.f, 1800, rule));   // 잠금이 끝나면 여유 50이 다시 붙는다
}

TEST(MoveBudget, MoveLockKeepsDebtButAllowsTurning)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->SpendMoveBudget(50.f);                      // 여유를 다 쓴 채로 시전
	player->BeginMoveLock(0, 600, rule);

	EXPECT_TRUE(player->CanAffordMove(0.f, 300, rule));  // 제자리에서 도는 것까지 거부하면 시전할 때마다 끌려간다
	EXPECT_FALSE(player->CanAffordMove(1.f, 300, rule));

	player->AccrueMoveBudget(700, rule);                // 잠금 뒤 0.1초 × 600 = 60: 시전해도 빚이 지워지지 않는다
	EXPECT_TRUE(player->CanAffordMove(60.f, 700, rule));
	EXPECT_FALSE(player->CanAffordMove(61.f, 700, rule));
}

TEST(MoveBudget, ZeroLockIsIgnored)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.budgetCm = 300.f;
	player->BeginMoveLock(1000, 0, rule);
	EXPECT_FALSE(player->IsMoveLocked(1000));
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 300.f);
}

TEST(MoveBudget, ServerCancelledAimKeepsAimSpeedForPastTime)
{
	// 서버가 조준을 껐을 때 그 전의 시간까지 보통 속도로 쌓이면, 조준한 척 참았다가 한 번에 더 멀리 간다
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 10'000;
	player->aim.endedSpeedMul = 0.4f;
	player->aim.endedAtMs = 10'500;
	player->AccrueMoveBudget(10'600, rule);            // 0.5초 × 240 + 0.1초 × 600
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 180.f);
	player->AccrueMoveBudget(10'700, rule);
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 240.f);
}

TEST(MoveBudget, CastOriginStartsAtCastAndClearsOnRestart)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	Protocol::PositionInfo pos;
	pos.set_x(100.f);
	player->SetPosition(pos);
	player->BeginMoveLock(1000, 600, rule);
	ASSERT_TRUE(player->castOrigin.has_value());
	pos.set_x(400.f);
	player->SetPosition(pos);                           // 잠금이 끝난 뒤의 이동
	EXPECT_FLOAT_EQ(player->castOrigin->x(), 100.f);
	player->RestartMoveGuard(2000);                     // 부활·순간이동 뒤에는 지금 위치에서 판정
	EXPECT_FALSE(player->castOrigin.has_value());
}
