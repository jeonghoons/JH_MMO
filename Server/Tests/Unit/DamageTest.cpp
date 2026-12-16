// 피해 공식 단위 시험 (SV2).
// 피해 = 스킬 BaseDamage + 시전자 공격력 × AttackScale ÷ 100 (정수, 시전 순간 확정 — D-112·D-253, ComputeSkillDamage).
#include "pch.h"	// GameServer pch(CorePch → Winsock 먼저). gtest보다 먼저 둔다
#include <gtest/gtest.h>

namespace
{
	SkillData MakeSkill(int baseDamage, int attackScale)
	{
		SkillData skill{};
		skill.baseDamage = baseDamage;
		skill.attackScale = attackScale;
		return skill;
	}
}

TEST(Damage, ScaleZeroIsBaseOnly)
{
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(30, 0), 500), 30);
}

TEST(Damage, Scale100AddsFullAttack)
{
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(10, 100), 40), 50);
}

TEST(Damage, IntegerDivisionTruncates)
{
	// 15 × 150 / 100 = 22.5 → 22
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(0, 150), 15), 22);
	// 1 × 99 / 100 = 0.99 → 0
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(5, 99), 1), 5);
}

TEST(Damage, MaxScaleAndLargeAttackDoNotOverflow)
{
	// 공격력 × 배율이 int 범위를 넘어도 long long으로 계산한다: 3,000,000 × 1000 = 3e9 > INT_MAX
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(0, 1000), 3'000'000), 30'000'000);
}

TEST(Damage, ZeroAttack)
{
	EXPECT_EQ(ComputeSkillDamage(MakeSkill(25, 1000), 0), 25);
}
