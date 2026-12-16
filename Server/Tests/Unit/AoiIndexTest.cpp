// 시야(AOI) 공간 인덱스 단위 시험 (SV2).
// AoiIndex: 맵을 큰 셀로 나누고 셀마다 쿼드트리. 몰린 곳만 나뉘고(splitCount 초과, 최소 크기까지) 줄어들면 합친다.
// QueryCircle은 수평 거리 ≤ r인 id를 모두, 그리고 그것만 돌려줘야 한다 — 무작위 배치에서 전수 거리 계산과 비교한다.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include <random>
#include "Game/World/AoiIndex.h"

namespace
{
	// 맵 0~4000, 셀 1000(4×4), 노드에 4개 넘으면 분할, 최소 노드 125
	void InitSmall(AoiIndex& aoi) { aoi.Init(0.f, 0.f, 4000.f, 4000.f, 1000.f, 4, 125.f); }

	std::vector<int> Query(const AoiIndex& aoi, float x, float y, float r)
	{
		std::vector<int> out;
		aoi.QueryCircle(x, y, r, out);
		std::sort(out.begin(), out.end());
		return out;
	}
}

TEST(AoiIndex, BoundaryDistanceIsInclusive)
{
	AoiIndex aoi;
	InitSmall(aoi);
	aoi.Insert(1, 1000.f, 1000.f);
	aoi.Insert(2, 1300.f, 1400.f);   // 거리 500 정확히
	aoi.Insert(3, 1300.f, 1401.f);   // 500을 조금 넘음
	EXPECT_EQ(Query(aoi, 1000.f, 1000.f, 500.f), (std::vector<int>{ 1, 2 }));
}

TEST(AoiIndex, QueryCrossesCellBorders)
{
	AoiIndex aoi;
	InitSmall(aoi);
	aoi.Insert(1, 990.f, 990.f);     // 셀 (0,0)
	aoi.Insert(2, 1010.f, 990.f);    // 셀 (1,0)
	aoi.Insert(3, 990.f, 1010.f);    // 셀 (0,1)
	aoi.Insert(4, 1010.f, 1010.f);   // 셀 (1,1)
	EXPECT_EQ(Query(aoi, 1000.f, 1000.f, 30.f), (std::vector<int>{ 1, 2, 3, 4 }));
}

TEST(AoiIndex, OutOfMapCoordinateGoesToEdgeCell)
{
	AoiIndex aoi;
	InitSmall(aoi);
	aoi.Insert(1, -300.f, 5000.f);   // 맵 밖 → 왼쪽 위 가장자리 셀
	EXPECT_EQ(Query(aoi, -300.f, 5000.f, 10.f), (std::vector<int>{ 1 }));
	float x = 0, y = 0;
	ASSERT_TRUE(aoi.TryGetPos(1, x, y));
	EXPECT_FLOAT_EQ(x, -300.f);
	EXPECT_FLOAT_EQ(y, 5000.f);
}

TEST(AoiIndex, CrowdSplitsThenMergesWhenItLeaves)
{
	AoiIndex aoi;
	InitSmall(aoi);
	const int cells = aoi.NodeCount();
	EXPECT_EQ(cells, 16);
	EXPECT_EQ(aoi.MaxDepth(), 0);

	// 한 셀에 20명이 몰리면 나뉜다(최소 크기 125까지 — 1000 → 500 → 250 → 125, 깊이 3 이하)
	for (int i = 0; i < 20; ++i)
		aoi.Insert(i, 100.f + i * 3.f, 100.f + i * 2.f);
	EXPECT_GT(aoi.NodeCount(), cells);
	EXPECT_GE(aoi.MaxDepth(), 1);
	EXPECT_LE(aoi.MaxDepth(), 3);
	EXPECT_EQ(Query(aoi, 100.f, 100.f, 200.f).size(), 20u);

	// 대부분 떠나면(splitCount/2 이하) 다시 하나로 합친다
	for (int i = 0; i < 18; ++i)
		aoi.Remove(i);
	EXPECT_EQ(aoi.NodeCount(), cells);
	EXPECT_EQ(aoi.MaxDepth(), 0);
	EXPECT_EQ(Query(aoi, 100.f, 100.f, 200.f), (std::vector<int>{ 18, 19 }));
}

TEST(AoiIndex, MoveAndRemoveUpdateQueries)
{
	AoiIndex aoi;
	InitSmall(aoi);
	aoi.Insert(1, 500.f, 500.f);
	aoi.Move(1, 3500.f, 3500.f);     // 다른 셀로
	EXPECT_TRUE(Query(aoi, 500.f, 500.f, 100.f).empty());
	EXPECT_EQ(Query(aoi, 3500.f, 3500.f, 100.f), (std::vector<int>{ 1 }));

	aoi.Move(1, 3510.f, 3500.f);     // 같은 잎 안
	EXPECT_EQ(Query(aoi, 3510.f, 3500.f, 1.f), (std::vector<int>{ 1 }));

	aoi.Move(2, 200.f, 200.f);       // 없던 id면 Insert
	EXPECT_EQ(Query(aoi, 200.f, 200.f, 1.f), (std::vector<int>{ 2 }));

	aoi.Remove(1);
	aoi.Remove(1);                   // 두 번 지워도 문제없음
	EXPECT_TRUE(Query(aoi, 3510.f, 3500.f, 100.f).empty());
	float x, y;
	EXPECT_FALSE(aoi.TryGetPos(1, x, y));
}

// 무작위로 넣고 옮기고 지우면서, 매번 전수 거리 계산 결과와 같은지 본다(분할·합치기 경로를 모두 지나게 한곳에 몰리게 둔다).
TEST(AoiIndex, RandomizedMatchesBruteForce)
{
	AoiIndex aoi;
	InitSmall(aoi);
	std::mt19937 rng(20261216);
	std::uniform_real_distribution<float> wide(0.f, 4000.f);
	std::normal_distribution<float> crowd(1500.f, 150.f);   // 셀 경계(1000·2000) 근처 핫존
	std::map<int, std::pair<float, float>> truth;

	auto randomPos = [&]() {
		const bool hot = (rng() % 3) != 0;
		return hot ? std::make_pair(crowd(rng), crowd(rng)) : std::make_pair(wide(rng), wide(rng));
	};

	for (int step = 0; step < 3000; ++step)
	{
		const int id = static_cast<int>(rng() % 200);
		const int op = static_cast<int>(rng() % 10);
		if (op < 6)
		{
			const auto [x, y] = randomPos();
			aoi.Move(id, x, y);
			truth[id] = { x, y };
		}
		else if (op < 8)
		{
			aoi.Remove(id);
			truth.erase(id);
		}
		else
		{
			const auto [qx, qy] = randomPos();
			const float r = 50.f + static_cast<float>(rng() % 800);
			std::vector<int> expected;
			for (const auto& [tid, pos] : truth)
			{
				const float dx = pos.first - qx, dy = pos.second - qy;
				if (dx * dx + dy * dy <= r * r) expected.push_back(tid);
			}
			ASSERT_EQ(Query(aoi, qx, qy, r), expected) << "step " << step;
		}
	}
}
