// 이동 높이 단위 시험 (SV8).
// Room::PlayerMove는 지형 검사(CanMove)가 준 바닥 높이로 서기 높이(바닥 + ServerStandUpCm)를 정하고,
// 클라이언트 z가 그 높이에서 ServerHeightToleranceCm 넘게 어긋나면 서기 높이로 바로잡는다(MovementData::ResolveMoveZ).
// 바닥 높이 시험은 저장소의 실제 대륙 내비메시(Server/Data/Map/Continent01)를 읽는다 — 마을 시작 지점(-9800, 0) 근처.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Data/ServerData.h"
#include "Game/Object/Player.h"
#include "Game/World/NavmeshManager.h"
#include "Utils/ServerPaths.h"

namespace
{
	MovementData Rule()
	{
		MovementData rule{};
		rule.standUpCm = 96.f;
		rule.heightToleranceCm = 100.f;
		return rule;
	}

	Protocol::PositionInfo Pos(float x, float y, float z)
	{
		Protocol::PositionInfo p;
		p.set_x(x); p.set_y(y); p.set_z(z);
		return p;
	}

	// 대륙 내비메시를 읽은 관리자. 파일이 없으면 nullptr
	std::unique_ptr<NavmeshManager> LoadContinent()
	{
		const std::filesystem::path nav = ServerPaths::Root() / "Data" / "Map" / "Continent01" / "Continent01_Geo.nav";
		auto manager = std::make_unique<NavmeshManager>();
		float minX, maxX, minY, maxY;
		if (!manager->LoadNavMesh(nav.string(), minX, maxX, minY, maxY)) return nullptr;
		return manager;
	}

	constexpr float TOWN_X = -9800.f, TOWN_Y = 0.f;   // Continent01 PlayerStart 501
}

TEST(MoveHeight, KeepsClientZInsideTolerance)
{
	const MovementData rule = Rule();
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(96.f, 0.f), 96.f);     // 정확히 서기 높이
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(118.f, 0.f), 118.f);   // 내비메시가 지형보다 22cm 낮은 곳(초원)
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(196.f, 0.f), 196.f);   // 경계(+100)는 그대로
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(-4.f, 0.f), -4.f);     // 경계(-100)는 그대로
}

TEST(MoveHeight, FixesClientZOutsideTolerance)
{
	const MovementData rule = Rule();
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(196.5f, 0.f), 96.f);   // 위로 넘음
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(-4.5f, 0.f), 96.f);    // 아래로 넘음
	EXPECT_FLOAT_EQ(rule.ResolveMoveZ(5096.f, 250.f), 346.f); // 50m 위 → 그 자리 바닥 + 96
}

// 바닥 높이는 목표 z와 상관없다: 정직한 z와 50m 위·10m 아래 z가 같은 바닥을 받고, 그 바닥은 목표 자리의 가장 가까운 폴리곤 높이와 같다.
TEST(MoveHeight, FloorIgnoresClientZ)
{
	auto nav = LoadContinent();
	ASSERT_NE(nav, nullptr) << "Continent01_Geo.nav를 읽지 못했습니다";

	Protocol::PositionInfo start = Pos(TOWN_X, TOWN_Y, 100.f);
	ASSERT_TRUE(nav->AdjustPositionToNavMesh(start));   // z = 바닥
	const float startFloor = start.z();
	start.set_z(startFloor + 96.f);

	Protocol::PositionInfo ground = Pos(TOWN_X + 150.f, TOWN_Y + 50.f, startFloor + 96.f);
	ASSERT_TRUE(nav->AdjustPositionToNavMesh(ground));

	for (const float z : { startFloor + 96.f, startFloor + 5096.f, startFloor - 1000.f })
	{
		NavFloor floor;
		EXPECT_TRUE(nav->CanMove(start, Pos(TOWN_X + 150.f, TOWN_Y + 50.f, z), 50.f, &floor)) << "목표 z " << z;
		EXPECT_NEAR(floor.pos.z(), ground.z(), 1.f) << "목표 z " << z;
	}
}

// 50m 위 z를 받아 바로잡은 뒤에도 다음 이동의 시작점을 찾는다(바로잡지 않으면 시작 폴리곤을 못 찾아 거부되던 경우 — 옛 백로그 "이동 높이 z").
TEST(MoveHeight, NextMoveAfterFixedZPasses)
{
	auto nav = LoadContinent();
	ASSERT_NE(nav, nullptr);
	const MovementData rule = Rule();

	Protocol::PositionInfo start = Pos(TOWN_X, TOWN_Y, 100.f);
	ASSERT_TRUE(nav->AdjustPositionToNavMesh(start));
	start.set_z(start.z() + rule.standUpCm);

	Protocol::PositionInfo bad = Pos(TOWN_X + 100.f, TOWN_Y, start.z() + 5000.f);
	NavFloor floor;
	ASSERT_TRUE(nav->CanMove(start, bad, 50.f, &floor));
	bad.set_z(rule.ResolveMoveZ(bad.z(), floor.pos.z()));
	EXPECT_NEAR(bad.z(), floor.pos.z() + rule.standUpCm, 0.01f);

	EXPECT_TRUE(nav->CanMove(bad, Pos(TOWN_X + 200.f, TOWN_Y, bad.z()), 50.f));
	// 비교: 바로잡지 않은 50m 위 z에서는 시작점을 못 찾는다
	EXPECT_FALSE(nav->CanMove(Pos(TOWN_X + 100.f, TOWN_Y, start.z() + 5000.f), Pos(TOWN_X + 200.f, TOWN_Y, start.z()), 50.f));
}

// 얇은 벽(마을 동쪽 건물 줄, 두께 약 1.5m 안쪽)을 여러 번에 나눠 지나려는 이동. 앞 이동이 닿은 바닥에서 다음 이동을 시작하면
// (Room::PlayerMove가 쓰는 방법) 몇 번으로 나눠도 벽 건너편에 닿지 못한다.
TEST(MoveWall, ThinWallHoldsAgainstSplitMoves)
{
	auto nav = LoadContinent();
	ASSERT_NE(nav, nullptr);
	const Protocol::PositionInfo a = Pos(-11000.f, 3400.f, 97.5f), b = Pos(-10850.f, 3400.f, 97.5f);
	ASSERT_FALSE(nav->CanMove(a, b, 50.f));   // 한 번에는 못 지나간다

	bool passesFromPosition = false;   // 바닥을 기억하지 않고 받은 위치에서 다시 시작하면 뚫리는 자리인가(이 시험이 뜻이 있는 자리인지)
	for (int steps = 2; steps <= 30; ++steps)
	{
		Protocol::PositionInfo from = a;
		NavFloor floor;
		bool fromPosition = true, fromFloor = true;
		for (int i = 1; i <= steps; ++i)
		{
			const Protocol::PositionInfo to = Pos(a.x() + (b.x() - a.x()) * i / steps, a.y(), a.z());
			fromPosition = fromPosition && nav->CanMove(from, to, 50.f);
			from = to;
			fromFloor = fromFloor && nav->CanMove(a, to, 50.f, &floor);
		}
		passesFromPosition = passesFromPosition || fromPosition;
		EXPECT_FALSE(fromFloor) << steps << "번에 나눠 벽을 통과함";
	}
	EXPECT_TRUE(passesFromPosition);
}

// 벽 모서리의 한 점은 폴리곤 여럿에 함께 닿는다. 기억한 바닥이 그중 하나에 붙어 있어도, 길을 따라 모서리를 도는 정직한 걸음은 갇히지 않아야 한다.
// 점들은 내비메시 길 찾기가 준 길을 90cm마다 끊은 것이다(부하 시험의 봇이 이런 자리에서 멈춰 거부가 쌓였다).
TEST(MoveWall, CornerPointDoesNotTrapWalker)
{
	auto nav = LoadContinent();
	ASSERT_NE(nav, nullptr);
	const Protocol::PositionInfo walk[] = { Pos(15392.4f, 11043.4f, 393.2f), Pos(15401.8f, 10953.9f, 398.1f), Pos(15411.2f, 10864.4f, 403.f), Pos(15420.f, 10774.9f, 410.1f), Pos(15417.f, 10684.9f, 416.9f) };
	NavFloor floor;
	for (size_t i = 1; i < std::size(walk); ++i)
		EXPECT_TRUE(nav->CanMove(walk[i - 1], walk[i], 50.f, &floor)) << i << "번째 걸음";
}

// 서버가 위치를 정하면 옛 자리의 바닥을 지운다. 남으면 옮긴 뒤의 첫 이동부터 옛 자리에서 검사해 모두 거부된다.
TEST(MoveWall, RestartForgetsFloor)
{
	auto player = make_shared<Player>(nullptr, Protocol::PlayerType{});
	player->moveGuard.navFloor = NavFloor{ Pos(1.f, 2.f, 3.f), 1 };
	player->moveGuard.budgetCm = 300.f;
	player->moveGuard.correctionSeq = 7;
	player->RestartMoveGuard(5'000);
	EXPECT_EQ(player->moveGuard.navFloor.poly, 0u);
	EXPECT_EQ(player->moveGuard.correctionSeq, 8u);
	EXPECT_FLOAT_EQ(player->moveGuard.budgetCm, 0.f);
	EXPECT_EQ(player->moveGuard.lastAccrueMs, 5'000);
}
