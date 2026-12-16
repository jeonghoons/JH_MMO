// 인벤토리 칸 계획 단위 시험 (SV2).
// Inventory::PlanAdd: 같은 종류의 덜 찬 스택(ItemDbId 순)에 먼저 채우고, 남으면 앞의 빈 칸부터 새 행. 다 들어가지 않으면 통째로 거부하고 메모리는 바꾸지 않는다(A6.1, D-166).
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Game/Item/Inventory.h"

namespace
{
	constexpr int32_t TEST_POTION_ID = 3001;
	constexpr int32_t TEST_SWORD_ID = 2001;

	ItemInstance Bag(int64_t dbId, int32_t itemId, int32_t count, int32_t slot)
	{
		ItemInstance item;
		item.dbId = dbId;
		item.itemId = itemId;
		item.count = count;
		item.slot = slot;
		return item;
	}

	struct Plan
	{
		bool ok = false;
		std::vector<DB_ItemOp::Fill> fills;
		std::vector<int32_t> newCounts;
		std::vector<int32_t> newSlots;
	};

	Plan PlanAdd(const Inventory& inv, int32_t itemId, int64_t count, int32_t maxStack, int32_t maxSlots)
	{
		Plan p;
		p.ok = inv.PlanAdd(itemId, count, maxStack, maxSlots, p.fills, p.newCounts, p.newSlots);
		return p;
	}
}

TEST(InventoryPlan, EmptyBagUsesFrontSlots)
{
	Inventory inv;
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 250, 100, 10);
	ASSERT_TRUE(p.ok);
	EXPECT_TRUE(p.fills.empty());
	EXPECT_EQ(p.newCounts, (std::vector<int32_t>{ 100, 100, 50 }));
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 0, 1, 2 }));
}

TEST(InventoryPlan, FillsPartialStacksFirstInDbIdOrder)
{
	Inventory inv;
	inv.Set(Bag(20, TEST_POTION_ID, 90, 5));
	inv.Set(Bag(10, TEST_POTION_ID, 70, 3));
	inv.Set(Bag(30, TEST_POTION_ID, 100, 0));   // 가득 찬 스택은 건너뜀
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 45, 100, 10);
	ASSERT_TRUE(p.ok);
	ASSERT_EQ(p.fills.size(), 2u);
	EXPECT_EQ(p.fills[0].itemDbId, 10);
	EXPECT_EQ(p.fills[0].expectCount, 70);
	EXPECT_EQ(p.fills[0].add, 30);
	EXPECT_EQ(p.fills[1].itemDbId, 20);
	EXPECT_EQ(p.fills[1].add, 10);
	EXPECT_EQ(p.newCounts, (std::vector<int32_t>{ 5 }));
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 1 }));   // 0·3·5는 차 있음
}

TEST(InventoryPlan, EquippedAndOtherKindsAreNotFilled)
{
	Inventory inv;
	ItemInstance equipped = Bag(1, TEST_POTION_ID, 10, -1);
	equipped.equipPart = 1;
	inv.Set(equipped);
	inv.Set(Bag(2, TEST_SWORD_ID, 1, 0));
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 5, 100, 10);
	ASSERT_TRUE(p.ok);
	EXPECT_TRUE(p.fills.empty());
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 1 }));
}

TEST(InventoryPlan, NonStackingItemTakesOneSlotEach)
{
	Inventory inv;
	inv.Set(Bag(1, TEST_SWORD_ID, 1, 0));
	const Plan p = PlanAdd(inv, TEST_SWORD_ID, 2, 1, 10);
	ASSERT_TRUE(p.ok);
	EXPECT_TRUE(p.fills.empty());
	EXPECT_EQ(p.newCounts, (std::vector<int32_t>{ 1, 1 }));
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 1, 2 }));
}

TEST(InventoryPlan, LastFreeSlotFitsExactly)
{
	Inventory inv;
	for (int slot = 0; slot < 3; ++slot)
		inv.Set(Bag(slot + 1, TEST_SWORD_ID, 1, slot));
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 100, 100, 4);
	ASSERT_TRUE(p.ok);
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 3 }));
}

TEST(InventoryPlan, FullBagRejectsWholeAndClearsOutputs)
{
	Inventory inv;
	for (int slot = 0; slot < 3; ++slot)
		inv.Set(Bag(slot + 1, TEST_SWORD_ID, 1, slot));
	inv.Set(Bag(9, TEST_POTION_ID, 95, 3));   // 5개는 채울 수 있지만 나머지 자리가 없음
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 10, 100, 4);
	EXPECT_FALSE(p.ok);
	EXPECT_TRUE(p.fills.empty());      // 일부만 넣지 않는다
	EXPECT_TRUE(p.newCounts.empty());
	EXPECT_TRUE(p.newSlots.empty());
	EXPECT_EQ(inv.Find(9)->count, 95); // 메모리는 그대로
}

TEST(InventoryPlan, ReservedSlotIsSkipped)
{
	Inventory inv;
	inv.ReserveSlot(0);   // 메모리에 올리지 않은 DB 행이 차지한 칸
	const Plan p = PlanAdd(inv, TEST_POTION_ID, 1, 100, 10);
	ASSERT_TRUE(p.ok);
	EXPECT_EQ(p.newSlots, (std::vector<int32_t>{ 1 }));
}

TEST(InventoryPlan, InvalidArgumentsAndHugeCountAreRejected)
{
	Inventory inv;
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, 0, 100, 10).ok);
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, -1, 100, 10).ok);
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, 1, 0, 10).ok);
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, 1, 100, 0).ok);
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, 1001, 100, 10).ok);              // 칸 전체보다 많음
	EXPECT_FALSE(PlanAdd(inv, TEST_POTION_ID, INT64_MAX, 100, 10).ok);         // 큰 값에서 넘치지 않음
	EXPECT_TRUE(PlanAdd(inv, TEST_POTION_ID, 1000, 100, 10).ok);               // 딱 맞음
}

TEST(InventoryPlan, FreeSlotsAndUnboundedSlot)
{
	Inventory inv;
	inv.Set(Bag(1, TEST_SWORD_ID, 1, 0));
	inv.Set(Bag(2, TEST_SWORD_ID, 1, 2));
	EXPECT_EQ(inv.FreeSlots(4, 5), (std::vector<int>{ 1, 3 }));
	EXPECT_EQ(inv.FreeSlots(4, 1), (std::vector<int>{ 1 }));
	EXPECT_TRUE(inv.FreeSlots(4, 0).empty());

	inv.Set(Bag(3, TEST_SWORD_ID, 1, 1));
	inv.Set(Bag(4, TEST_SWORD_ID, 1, 3));
	EXPECT_TRUE(inv.FreeSlots(4, 1).empty());
	EXPECT_EQ(inv.FirstFreeSlotUnbounded(), 4);   // 로그인 보정 전용 — 칸 수를 넘는 번호
}
