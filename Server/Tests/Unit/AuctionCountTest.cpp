// 경매 구매 결과의 남은 수량 단위 시험 (SV9).
// 같은 등록의 구매 결과가 DB 커밋 순서와 다르게 도착해도 메모리 남은 수량이 DB와 같아야 한다(AuctionService::NextCountAfterBuy).
// 고치기 전 식 min(메모리 - 이번 수량, DB 값)은 거꾸로 온 결과에서 수량을 두 번 빼 등록이 목록에서 사라졌다(회귀 auction_race "목록 3 != DB 4").
#include "pch.h"	// GameServer pch(CorePch → Winsock 먼저). gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Game/Auction/AuctionService.h"

#include <algorithm>
#include <numeric>

namespace
{
	struct Arrival
	{
		int32_t memory;              // 마지막 결과를 적용한 뒤의 메모리 남은 수량
		vector<int32_t> trace;       // 결과마다 적용한 뒤의 값
	};

	// start개 등록에 구매 qty[0..n-1]이 그 순서로 커밋됐다(커밋 i 뒤 DB 남은 수량 = start - qty[0..i] 합).
	// 결과는 order 순서로 도착한다 — 도착할 때마다 NextCountAfterBuy를 적용한다(SetCount와 같이 0이 되면 목록에서 빠진다).
	Arrival Apply(int32_t start, const vector<int32_t>& qty, const vector<int>& order)
	{
		vector<int64_t> remainAfterCommit(qty.size());
		int64_t left = start;
		for (size_t i = 0; i < qty.size(); ++i)
		{
			left -= qty[i];
			remainAfterCommit[i] = left;
		}

		Arrival out{ start, {} };
		for (int index : order)
		{
			if (out.memory <= 0) break;   // 목록에서 빠진 뒤의 결과는 반영할 등록이 없다
			out.memory = AuctionService::NextCountAfterBuy(out.memory, remainAfterCommit[index]);
			out.trace.push_back(out.memory);
		}
		return out;
	}
}

TEST(AuctionCount, InOrderFollowsDb)
{
	EXPECT_EQ(AuctionService::NextCountAfterBuy(10, 6), 6);
	EXPECT_EQ(AuctionService::NextCountAfterBuy(6, 2), 2);
}

TEST(AuctionCount, SoldOutIsZero)
{
	EXPECT_EQ(AuctionService::NextCountAfterBuy(3, 0), 0);
}

TEST(AuctionCount, OlderResultDoesNotRaiseCount)
{
	// 늦게 온 옛 결과(DB 값이 더 큼)는 메모리 값을 올리지 않는다.
	EXPECT_EQ(AuctionService::NextCountAfterBuy(2, 6), 2);
}

// 실패 회차 재현(2026-11-30 20:32·21:55 서버 로그): 10개 등록, 4개 구매 둘이 A → B로 커밋(DB 6 → 2), 결과는 B → A로 도착.
// 고치기 전 식은 B 뒤 2, A 뒤 2 - 4 = -2 → 등록이 목록에서 빠졌다(DB에는 2개 판매 중).
TEST(AuctionCount, ReversedArrivalKeepsListing)
{
	const Arrival result = Apply(10, { 4, 4 }, { 1, 0 });
	ASSERT_EQ(result.trace.size(), 2u);
	EXPECT_EQ(result.memory, 2);
}

// 구매 3~4건의 모든 도착 순서: 마지막 값 = DB 최종 남은 수량, 중간 값은 항상 DB 최종값 이상·시작값 이하(목록에서 잘못 빠지지 않는다).
TEST(AuctionCount, EveryArrivalOrderEndsAtDbCount)
{
	const vector<pair<int32_t, vector<int32_t>>> cases = {
		{ 10, { 4, 4 } },
		{ 20, { 3, 5, 2 } },
		{ 12, { 1, 4, 2, 3 } },
		{ 10, { 2, 3, 5 } },       // 마지막 커밋에서 다 팔림 → 0
		{ 99, { 33, 1, 50, 7 } },
	};

	for (const auto& [start, qty] : cases)
	{
		const int32_t total = std::accumulate(qty.begin(), qty.end(), 0);
		const int32_t dbFinal = start - total;

		vector<int> order(qty.size());
		std::iota(order.begin(), order.end(), 0);
		do
		{
			const Arrival result = Apply(start, qty, order);
			// DB에 남은 수량이 있으면 어떤 순서로 와도 목록에서 빠지면 안 된다.
			// (다 팔리는 경우는 마지막 커밋의 결과 = 남은 0이 먼저 오면 그때 빠지는 것이 맞다 — DB도 다 팔림)
			if (dbFinal > 0)
				EXPECT_EQ(result.trace.size(), qty.size()) << "start=" << start << " 중간에 목록에서 빠짐";
			EXPECT_EQ(result.memory, dbFinal) << "start=" << start;
			for (int32_t value : result.trace)
			{
				EXPECT_GE(value, dbFinal) << "start=" << start;
				EXPECT_LE(value, start) << "start=" << start;
			}
		} while (std::next_permutation(order.begin(), order.end()));
	}
}
