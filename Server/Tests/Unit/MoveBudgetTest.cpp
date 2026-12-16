// 이동 예산(속도 검증) 단위 시험 (SV2).
// Room::PlayerMove는 이동 거리를 "예산"에서 쓴다: 경과 시간 × 속도 상한만큼 쌓이고(상한 = MoveBudgetMs 분량),
// 속도 상한 = 스탯 MoveSpeed × SpeedTolerance × 조준 배율. 이동 잠금 동안은 쌓이지 않고, 잠금 시작 때 MoveLockSlackCm로 줄어든다(D-199).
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

	MovementData Rule()
	{
		MovementData rule{};
		rule.speedTolerance = 1.25f;
		rule.moveBudgetMs = 1000;
		rule.moveSlackCm = 20.f;
		rule.moveLockSlackCm = 50.f;
		return rule;
	}

	constexpr float SPEED = 400.f;   // 속도 상한 = 400 × 1.25 = 500cm/s
}

TEST(MoveBudget, SpeedLimitUsesToleranceAndAim)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	EXPECT_FLOAT_EQ(player->GetMoveSpeedLimit(rule), 500.f);
	player->aim.speedMul = 0.5f;   // 스킬 조준 중
	EXPECT_FLOAT_EQ(player->GetMoveSpeedLimit(rule), 250.f);
}

TEST(MoveBudget, AccruesWithElapsedTimeUpToCap)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 10'000;

	player->AccrueMoveBudget(10'200, rule);            // 0.2초 × 500
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 100.f);
	EXPECT_EQ(player->moveGuard.lastAccrueMs, 10'200);

	player->AccrueMoveBudget(20'000, rule);            // 오래 쉬어도 상한 = 1초 분량
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 500.f);
}

TEST(MoveBudget, SlackBoundaryIsInclusive)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.budgetCm = 100.f;
	EXPECT_TRUE(player->CanAffordMove(120.f, 0, rule));    // 예산 100 + 여유 20 딱 맞음
	EXPECT_FALSE(player->CanAffordMove(120.5f, 0, rule));

	player->SpendMoveBudget(120.f);                         // 여유로 받은 20은 빚으로 남지 않는다
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 0.f);
	player->SpendMoveBudget(30.f);
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 0.f);
}

TEST(MoveBudget, BurstAfterLagPassesButSustainedSpeedHackFails)
{
	// 지연으로 0.3초 분량 이동이 한 번에 와도 예산 안이면 통과, 계속 2배 속도면 예산이 바닥나 거부된다.
	// Room::PlayerMove와 같은 순서: 적립 → 판정 → (지형 통과 가정) 차감
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 0;
	player->AccrueMoveBudget(1000, rule);                  // 500 모임
	ASSERT_TRUE(player->CanAffordMove(150.f, 1000, rule));  // 0.3초 × 500
	player->SpendMoveBudget(150.f);

	int rejected = 0;
	long long now = 1000;
	for (int i = 0; i < 20; ++i)
	{
		now += 100;
		player->AccrueMoveBudget(now, rule);               // 100ms마다 50씩 쌓임
		const float dist = 100.f;                          // 100ms에 100cm = 1000cm/s(상한의 2배)
		if (!player->CanAffordMove(dist, now, rule)) { ++rejected; continue; }
		player->SpendMoveBudget(dist);
	}
	EXPECT_GT(rejected, 0);
	EXPECT_LT(rejected, 20);   // 처음에는 모아 둔 예산으로 통과한다

	// 정상 속도(100ms에 50cm)는 계속 통과한다
	auto normal = make_shared<TestPlayer>(SPEED);
	normal->moveGuard.lastAccrueMs = 0;
	for (long long t = 100; t <= 5000; t += 100)
	{
		normal->AccrueMoveBudget(t, rule);
		ASSERT_TRUE(normal->CanAffordMove(50.f, t, rule)) << "t=" << t;
		normal->SpendMoveBudget(50.f);
	}
}

TEST(MoveBudget, MoveLockStopsAccrualAndTrimsBudget)
{
	auto player = make_shared<TestPlayer>(SPEED);
	const MovementData rule = Rule();
	player->moveGuard.lastAccrueMs = 0;
	player->AccrueMoveBudget(1000, rule);
	ASSERT_FLOAT_EQ(player->moveGuard.budgetCm, 500.f);

	player->BeginMoveLock(1000, 600, rule);            // 1.0초 ~ 1.6초 잠금
	EXPECT_TRUE(player->IsMoveLocked(1599));
	EXPECT_FALSE(player->IsMoveLocked(1600));
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 50.f); // MoveLockSlackCm까지 줄어듦

	player->AccrueMoveBudget(1500, rule);              // 잠금 중에는 쌓이지 않음
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 50.f);

	// 잠금 중에는 패킷마다 여유가 없다: 남긴 50까지만
	EXPECT_TRUE(player->CanAffordMove(50.f, 1500, rule));
	EXPECT_FALSE(player->CanAffordMove(51.f, 1500, rule));

	player->AccrueMoveBudget(1800, rule);              // 잠금이 끝난 1.6초부터만 쌓임: 0.2초 × 500
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 150.f);
	EXPECT_TRUE(player->CanAffordMove(170.f, 1800, rule));   // 잠금이 끝나면 여유 20이 다시 붙는다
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
