#include "pch.h"
#include "Game/Object/Character.h"
#include "Data/ServerData.h"

Character::Character(Protocol::ObjectType type) : MovableObject(type)
{
	
}

void Character::Update(float deltaTime)
{
	MovableObject::Update(deltaTime);
}

const SkillData* Character::FindCastableSkill(int slot, CastCheck* check, long long earlyToleranceMs) const
{
	CastCheck local;
	CastCheck& out = check ? *check : local;
	out = CastCheck{};
	auto deny = [&out](Protocol::AttackResult reason, long long remainMs = 0) -> const SkillData* {
		out.reason = reason;
		out.remainMs = remainMs;
		return nullptr;
	};

	if (_statInfo.IsDead()) return deny(Protocol::ATTACK_RESULT_DEAD);

	if (IsHit()) return deny(Protocol::ATTACK_RESULT_HIT_STUN);

	const SkillData* skill = GetSlotSkill(slot);
	if (skill == nullptr) return deny(Protocol::ATTACK_RESULT_NO_SKILL);

	// 이전 시전의 애니메이션이 끝나기 전에는 기본 공격도 스킬도 받지 않는다.
	const long long actionRemain = _actionTimer.RemainMs();
	if (actionRemain > 0)
	{
		if (_actionIsSwapLock || actionRemain > earlyToleranceMs) return deny(Protocol::ATTACK_RESULT_ACTING, actionRemain);
		out.actionCarryMs = actionRemain;
	}

	// 클라이언트가 공격 패킷을 연달아 보내도 스킬 쿨타임 안에서는 받아들이지 않는다.
	auto it = _skillCooldowns.find(skill->skillId);
	if (it != _skillCooldowns.end())
	{
		const long long cooldownRemain = it->second.RemainMs();
		if (cooldownRemain > earlyToleranceMs)
		{
			out.actionCarryMs = 0;
			return deny(Protocol::ATTACK_RESULT_COOLDOWN, cooldownRemain);
		}
		out.cooldownCarryMs = cooldownRemain;
	}

	return skill;
}

Character::CastTiming Character::BeginCast(const SkillData& skill, long long actionCarryMs, long long cooldownCarryMs)
{
	// 기본 공격만 AttackSpeed만큼 애니메이션을 빨리 재생한다. (클라이언트도 같은 배율로 몽타주를 재생)
	float rate = 1.f;
	if (skill.slot == 0)
	{
		const float attackSpeed = _statInfo.GetAttackSpeed();
		rate = attackSpeed > 0.f ? attackSpeed : 1.f;
	}

	CastTiming timing;
	timing.actionMs = static_cast<long long>(skill.animMs / rate);
	timing.hitDelayMs = static_cast<long long>(skill.hitDelayMs / rate);
	timing.cooldownMs = skill.cooldownMs;
	timing.moveLockMs = static_cast<long long>(skill.moveLockMs / rate);

	// 경고 패턴(보스 전투, D-338): 판정은 경고가 끝나는 순간. 행동 잠금 = 경고 + 돌진 이동 + 몽타주의 타격 뒤 회복(AnimMs - HitDelayMs)
	// (클라이언트는 몽타주의 타격 시각이 경고 끝에 오게 늦춰 튼다)
	if (skill.telegraphMs > 0)
	{
		timing.hitDelayMs = skill.telegraphMs;
		timing.actionMs = skill.telegraphMs + (skill.hitShape == HitShape::Dash ? skill.durationMs : 0) + std::max(0, skill.animMs - skill.hitDelayMs);
	}

	_actionTimer.Reset(timing.actionMs + actionCarryMs);
	_actionIsSwapLock = false;
	if (timing.cooldownMs > 0)
		_skillCooldowns[skill.skillId].Reset(timing.cooldownMs + cooldownCarryMs);
	return timing;
}
bool Character::IsInCombat(long long nowMs) const
{
	return lastCombatMs != 0 && nowMs - lastCombatMs < DataManager::GetEconomy().combatHoldMs;
}

void Character::OnDamaged(int damage, int attackerId, shared_ptr<Character> attacker, int skillId)
{
	if (_statInfo.IsDead()) return;

	int actualDamage = _statInfo.OnDamaged(damage);

	_hitTimer.Reset(GetHitStunMs());

	auto room = GetCurrentRoom();

	// 전투 판정(A2.3b, D-254): 맞은 쪽과 때린 쪽 중 플레이어는 지금을 마지막 전투 시각으로 적는다(자연 회복이 멈춤).
	// 때린 쪽은 이 Room에 있을 때만 — 투사체·장판이 도는 사이 다른 Room으로 옮겼으면 그 필드는 그 Room의 것이다(DG3b 규칙).
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	if (GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER) lastCombatMs = nowMs;
	if (attacker != nullptr && attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER && room != nullptr && attacker->GetCurrentRoom() == room)
		attacker->lastCombatMs = nowMs;
	if (room) {
		shared_ptr<SendBuffer> damageBuffer = PacketSerializer::MAKE_SC_DAMAGE(attackerId, GetId(), actualDamage, _statInfo.GetHp(), skillId);
		room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), damageBuffer, true);
	}

	if (_statInfo.IsDead())
	{
		OnDead(attacker);
	}
}

void Character::OnDead(shared_ptr<Character> attacker)
{
	auto room = GetCurrentRoom();
	if (room) {
		shared_ptr<SendBuffer> sendBuffer = PacketSerializer::MAKE_SC_DEAD(GetId(), GetReviveDelayMs());
		room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), sendBuffer, true);
		// room->PushJob(&Room::RemoveObject, GetId());
	}
}

void Character::RemoveView(int objectId)
{
	auto it = find(_viewList.begin(), _viewList.end(), objectId);
	if (it != _viewList.end()) {
		*it = _viewList.back();
		_viewList.pop_back();
	}
}
