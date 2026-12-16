// 이동 높이 단위 시험 (SV8).
// Room::PlayerMove는 지형 검사(CanMove)가 준 바닥 높이로 서기 높이(바닥 + ServerStandUpCm)를 정하고,
// 클라이언트 z가 그 높이에서 ServerHeightToleranceCm 넘게 어긋나면 서기 높이로 바로잡는다(MovementData::ResolveMoveZ).
// 바닥 높이 시험은 저장소의 실제 대륙 내비메시(Server/Data/Map/Continent01)를 읽는다 — 마을 시작 지점(-9800, 0) 근처.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Data/ServerData.h"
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
		float floorZ = -99999.f;
		EXPECT_TRUE(nav->CanMove(start, Pos(TOWN_X + 150.f, TOWN_Y + 50.f, z), 50.f, &floorZ)) << "목표 z " << z;
		EXPECT_NEAR(floorZ, ground.z(), 1.f) << "목표 z " << z;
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
	float floorZ = 0.f;
	ASSERT_TRUE(nav->CanMove(start, bad, 50.f, &floorZ));
	bad.set_z(rule.ResolveMoveZ(bad.z(), floorZ));
	EXPECT_NEAR(bad.z(), floorZ + rule.standUpCm, 0.01f);

	EXPECT_TRUE(nav->CanMove(bad, Pos(TOWN_X + 200.f, TOWN_Y, bad.z()), 50.f));
	// 비교: 바로잡지 않은 50m 위 z에서는 시작점을 못 찾는다
	EXPECT_FALSE(nav->CanMove(Pos(TOWN_X + 100.f, TOWN_Y, start.z() + 5000.f), Pos(TOWN_X + 200.f, TOWN_Y, start.z()), 50.f));
}
