#include "pch.h"
#include "Game/Combat/CombatProcessor.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomCombat.h"
#include "Game/Object/Character.h"
#include "Data/ServerData.h"
#include "Game/World/NavmeshManager.h"

void CombatProcessor::ProcessSkillHit(std::shared_ptr<Room> room, std::shared_ptr<Character> attacker, int skillId, int targetId, float aimYaw, float aimX, float aimY, int damage)
{
	if (attacker == nullptr || attacker->GetStat().IsDead()) return;

	const SkillData* skillData = DataManager::GetSkillData(skillId);
	if (skillData == nullptr) return;

	// 시전 시점에 서버가 확정한 방향으로 판정한다. (히트 딜레이 동안 공격자가 이동/회전해도 판정 방향은 바뀌지 않는다)
	Protocol::PositionInfo origin = attacker->GetPosition();
	origin.set_yaw(aimYaw);

	// 지면 장판: 지점에 영역을 만들고 이후 RoomCombat::UpdateZones가 주기적으로 피해를 준다.
	if (skillData->hitShape == HitShape::Zone)
	{
		room->GetCombat().CreateZone(attacker, *skillData, aimX, aimY, damage);
		return;
	}

	// 느린 관통 투사체(SK2, D-278): 지금 위치에서 확정 방향으로 날려 보내고 이후 RoomCombat::UpdateProjectiles가 지나가는 대상마다 피해를 준다.
	if (skillData->hitShape == HitShape::Pierce)
	{
		room->GetCombat().CreatePierceProjectile(attacker, *skillData, aimYaw, damage);
		return;
	}

	Protocol::ObjectType targetTypeToFind = (attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER) ? Protocol::ObjectType::OBJECT_TYPE_MONSTER : Protocol::ObjectType::OBJECT_TYPE_PLAYER;

	// 대상 지정 투사체: 지정된 대상 한 명에게만 거리/비행 속도에 따른 지연 후 피해를 준다. (판정 모양 검사 없음)
	if (skillData->targeting == SkillTargeting::Targeted)
	{
		auto targetObj = room->GetGameObject(targetId);
		if (!targetObj || targetObj->GetType() != targetTypeToFind) return;

		auto targetChar = std::static_pointer_cast<Character>(targetObj);
		if (targetChar->GetStat().IsDead()) return;

		const float dx = targetChar->GetPosition().x() - attacker->GetPosition().x();
		const float dy = targetChar->GetPosition().y() - attacker->GetPosition().y();
		const float dist = std::sqrt(dx * dx + dy * dy);

		// 근접(투사체 속도 0): 휘두르는 동안 대상이 사거리 × 1.5 + 몸 반경 밖으로 도망갔으면 빗나간다(D-278).
		if (skillData->projSpeed <= 0.f && dist > skillData->castRange * 1.5f + targetChar->GetBodyRadius()) return;

		int flightTimeMs = 0;
		if (skillData->projSpeed > 0.f) {
			flightTimeMs = static_cast<int>((dist / skillData->projSpeed) * 1000.f);
		}

		if (flightTimeMs <= 0) {
			targetChar->OnDamaged(damage, attacker->GetId(), attacker, skillId);
		}
		else {
			room->ReserveJob(flightTimeMs, &RoomCombat::ApplyDelayedDamage, targetChar->GetId(), attacker->GetId(), damage, skillId);
		}
		return;
	}

	std::shared_ptr<Character> closestProjTarget = nullptr;
	float minProjDistSq = FLT_MAX;

	for (int viewId : attacker->GetViewList())
	{
		auto targetObj = room->GetGameObject(viewId);
		if (!targetObj || targetObj->GetType() != targetTypeToFind) continue;

		auto targetChar = std::static_pointer_cast<Character>(targetObj);
		if (targetChar->GetStat().IsDead()) continue;

		bool bIsHit = false;

		// 대상의 몸 반경만큼 판정을 넓힌다(MN1, D-198): 큰 몬스터는 더 멀리서 맞고 작은 몬스터는 가까이 가야 맞는다. 플레이어는 0.
		const float body = targetChar->GetBodyRadius();

		if (skillData->hitShape == HitShape::Sector) {
			bIsHit = MathUtils::CheckSector(origin, targetChar->GetPosition(), skillData->radius + body, skillData->angle);
		}
		else if (skillData->hitShape == HitShape::Line || skillData->hitShape == HitShape::Projectile) {
			bIsHit = MathUtils::CheckLine(origin, targetChar->GetPosition(), skillData->width + body * 2.f, skillData->range + body);
		}

		if (bIsHit)
		{
			bool hitRayCast = room->GetNavManager()->RayCast(attacker->GetPosition(), targetChar->GetPosition());

			if (hitRayCast)
			{
				if (skillData->hitShape == HitShape::Projectile)
				{
					float diffX = targetChar->GetPosition().x() - attacker->GetPosition().x();
					float diffY = targetChar->GetPosition().y() - attacker->GetPosition().y();
					float distSq = (diffX * diffX) + (diffY * diffY);

					if (distSq < minProjDistSq)
					{
						minProjDistSq = distSq;
						closestProjTarget = targetChar;
					}
				}
				else
				{
					targetChar->OnDamaged(damage, attacker->GetId(), attacker, skillId);
				}
			}
		}
	}

	// 방향 지정 투사체: 가장 가까운 적을 찾아 비행 시간 계산 후 데미지 예약
	if (skillData->hitShape == HitShape::Projectile && closestProjTarget != nullptr)
	{
		float dist = std::sqrt(minProjDistSq);
		int flightTimeMs = 0;

		if (skillData->projSpeed > 0.f) {
			flightTimeMs = static_cast<int>((dist / skillData->projSpeed) * 1000.f);
		}

		if (flightTimeMs <= 0) {
			closestProjTarget->OnDamaged(damage, attacker->GetId(), attacker, skillId);
		}
		else {
			room->ReserveJob(flightTimeMs, &RoomCombat::ApplyDelayedDamage, closestProjTarget->GetId(), attacker->GetId(), damage, skillId);
		}
	}
}