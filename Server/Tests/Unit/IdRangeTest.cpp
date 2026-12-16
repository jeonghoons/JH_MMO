// 오브젝트 id 범위 단위 시험 (SV6).
// 세션 번호(= 플레이어 id)는 Listener::SESSION_ID_LAST에서 1로 돌아가고, 몬스터 id(MonsterIdPool)는 범위 끝에서 처음으로 돌아가며
// 쓰는 중인 id를 건너뛴다. 범위끼리 겹치지 않는 것은 Room.h의 static_assert가 컴파일 때 막는다.
#include "pch.h"	// GameServer pch. gtest보다 먼저 둔다
#include <gtest/gtest.h>
#include "Game/Room/Room.h"

TEST(IdRange, SessionIdCountsUpAndWrapsToOne)
{
	EXPECT_EQ(Listener::NextSessionId(1), 2);
	EXPECT_EQ(Listener::NextSessionId(Listener::SESSION_ID_LAST - 1), Listener::SESSION_ID_LAST);
	EXPECT_EQ(Listener::NextSessionId(Listener::SESSION_ID_LAST), 1);
	// 범위 밖 값(있을 수 없지만)도 1로 되돌린다
	EXPECT_EQ(Listener::NextSessionId(0), 1);
	EXPECT_EQ(Listener::NextSessionId(MONSTER_ID_BEGIN), 1);
}

TEST(IdRange, RangesDoNotOverlap)
{
	EXPECT_LT(Listener::SESSION_ID_LAST, MONSTER_ID_BEGIN);
	EXPECT_LT(MONSTER_ID_LAST, NPC_ID_BEGIN);
	EXPECT_LT(NPC_ID_BEGIN, DROP_ID_BEGIN);
}

TEST(IdRange, MonsterIdStartsAtBeginAndWraps)
{
	MonsterIdPool pool(100, 102);
	EXPECT_EQ(pool.Acquire(), 100);
	EXPECT_EQ(pool.Acquire(), 101);
	EXPECT_EQ(pool.Acquire(), 102);
	pool.Release(100);
	pool.Release(101);
	pool.Release(102);
	EXPECT_EQ(pool.Acquire(), 100);   // 끝 다음은 처음
	EXPECT_EQ(pool.InUseCount(), 1u);
}

TEST(IdRange, MonsterIdSkipsIdsStillInUse)
{
	MonsterIdPool pool(100, 103);
	const int a = pool.Acquire();     // 100 — 오래 사는 몬스터
	const int b = pool.Acquire();     // 101
	const int c = pool.Acquire();     // 102
	EXPECT_EQ(a, 100);
	pool.Release(b);
	pool.Release(c);
	EXPECT_EQ(pool.Acquire(), 103);
	EXPECT_EQ(pool.Acquire(), 101);   // 한 바퀴 돌아 100은 쓰는 중이라 건너뜀
	EXPECT_EQ(pool.Acquire(), 102);
}

TEST(IdRange, MonsterIdReturnsZeroWhenAllInUse)
{
	MonsterIdPool pool(100, 101);
	EXPECT_EQ(pool.Acquire(), 100);
	EXPECT_EQ(pool.Acquire(), 101);
	EXPECT_EQ(pool.Acquire(), 0);
	pool.Release(100);
	EXPECT_EQ(pool.Acquire(), 100);
}

TEST(IdRange, GlobalMonsterPoolUsesMonsterRange)
{
	MonsterIdPool& pool = Room::MonsterIds();
	const int id = pool.Acquire();
	EXPECT_GE(id, MONSTER_ID_BEGIN);
	EXPECT_LE(id, MONSTER_ID_LAST);
	pool.Release(id);
}
