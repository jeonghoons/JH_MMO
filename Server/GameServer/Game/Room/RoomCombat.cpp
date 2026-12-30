#include "pch.h"
#include "Game/Room/RoomCombat.h"
#include "Game/Room/Room.h"
#include "Network/Session.h"
#include "Packet/PacketHandler.h"
#include "Game/Object/Player.h"
#include "Game/Object/Monster.h"
#include "Game/Object/DropItem.h"
#include "Game/Object/TownNpc.h"
#include "Game/Combat/CombatProcessor.h"
#include "Data/ServerData.h"
#include "Utils/Metrics.h"
#include "Db/DatabaseWorker.h"
#include "Game/Auction/AuctionService.h"

void RoomCombat::PlayerSkillAim(shared_ptr<Player> player, int slot, bool active, uint32_t seq, long long playerMs)
{
	if (player == nullptr || !_room.IsInRoom(player)) return;
	if (player->roomMove.transfer) return;   // Room 이동 표시 중(DG3b)

	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	player->aim.seq = seq;

	// 끄기: 조준 중일 때만 해제하고 다른 사람에게 알린다. 빈도 제한 없이 항상 받는다(버리면 서버만 느린 상태로 남는다).
	if (!active)
	{
		if (!player->IsSkillAiming()) return;
		player->SetSkillAim(nullptr, playerMs, nowMs);
		Metrics::AimOff.fetch_add(1);
		_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, 0));
		return;
	}

	// 켜기: 생존 → 조준할 수 있는 스킬(슬롯 1~5, AimMaxMs > 0) → 쿨타임 → 빈도. 피격 경직·시전 중은 허용한다(확정할 때 CastSkill이 다시 본다).
	const SkillData* skill = player->FindSlotSkill(slot);
	const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);   // 서버 시작 때 존재를 확인했다
	const char* reason = nullptr;
	if (player->GetStat().IsDead()) reason = "dead";
	else if (skill == nullptr || skill->slot == 0 || skill->aimMaxMs <= 0) reason = "not-aimable";
	else if (!player->IsSkillReady(skill->skillId)) reason = "cooldown";
	else if (!player->aim.onCooldown.IsReady()) reason = "too-frequent";

	if (reason != nullptr)
	{
		LOG_DEBUG("Aim", "거부 player={} slot={} seq={} reason={}", player->GetId(), slot, seq, reason);
		Metrics::AimReject.fetch_add(1);
		// 거부는 본인에게만(seq 포함 — 본인 클라이언트는 seq가 최신일 때만 끈다). 이미 조준 중이었다면 클라이언트가 끄게 되므로
		// 서버도 함께 해제하고 다른 사람에게 알린다.
		if (player->IsSkillAiming())
		{
			player->SetSkillAim(nullptr, playerMs, nowMs);
			_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, 0));
		}
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, seq));
		return;
	}

	player->aim.onCooldown.Reset(rule->aimMinIntervalMs);
	player->SetSkillAim(skill, playerMs, nowMs);
	Metrics::AimOn.fetch_add(1);
	_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), skill->skillId, true, 0), true);
}

void RoomCombat::UpdateAims(long long nowMs)
{
	for (const auto& [id, player] : _room._players)
	{
		if (!player->IsSkillAiming() || nowMs < player->aim.deadlineMs) continue;

		player->CancelSkillAim();
		Metrics::AimTimeout.fetch_add(1);
		_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(id, 0, false, 0));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_SKILL_AIM(id, 0, false, player->aim.seq));
	}
}

void RoomCombat::CastSkill(shared_ptr<Character> caster, int slot, int targetId, float aimYaw, float aimX, float aimY, uint32_t seq, long long playerMs)
{
	if (caster == nullptr) return;
	if (_room.GetGameObject(caster->GetId()) == nullptr) return;   // 이 방에 없는 시전자

	const bool casterIsPlayer = (caster->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER);

	// 스킬 조준 중이었다면 공격 요청을 받는 순간(검증 전) 해제한다(MC4.2d-1, DECISIONS 2026-11-09).
	// 본인 클라이언트는 공격을 보내면서 이미 껐다. 시전이 확정되면 SC_PLAYER_ATTACK이 다른 사람에게 해제를 뜻하고,
	// 아래 검증에서 실패해 돌아가면 소멸자가 다른 사람에게 false를 보낸다(조준 자세가 남지 않게).
	struct AimClearNotice
	{
		Room* room = nullptr;
		shared_ptr<Character> caster;
		bool pending = false;
		~AimClearNotice()
		{
			if (pending)
				room->BroadcastAOI(caster, PacketSerializer::MAKE_SC_SKILL_AIM(caster->GetId(), 0, false, 0));
		}
	} aimNotice{ &_room, caster, false };
	if (casterIsPlayer)
	{
		shared_ptr<Player> player = static_pointer_cast<Player>(caster);
		if (player->IsSkillAiming())
		{
			player->SetSkillAim(nullptr, playerMs, chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count());
			Metrics::AimCastClear.fetch_add(1);
			aimNotice.pending = true;
		}
	}

	// 거부(CP1, D-211): 플레이어 본인에게만 사유와 요청 순번을 돌려준다. 클라이언트는 입력 때 먼저 시작한 시전을 되돌린다.
	auto reject = [&](Protocol::AttackResult result, long long remainMs = 0) {
		if (!casterIsPlayer) return;
		Metrics::AttackRejected.fetch_add(1);
		LOG_DEBUG("Attack", "거부 player={} slot={} seq={} result={} remain={}ms", caster->GetId(), slot, seq, Protocol::AttackResult_Name(result), remainMs);
		if (shared_ptr<Session> session = static_pointer_cast<Player>(caster)->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ATTACK_RESULT(result, seq, slot, static_cast<int>(remainMs)));
	};

	// Room 이동 표시 중에는 시전을 받지 않는다(DG3b) — 클라이언트는 곧 오는 SC_ROOM_CHANGE에서 먼저 시작한 시전을 버린다.
	if (casterIsPlayer && static_pointer_cast<Player>(caster)->roomMove.transfer) return reject(Protocol::ATTACK_RESULT_ACTING);

	// 무기 교체가 DB에 가 있는 동안에는 시전을 받지 않는다(A3.3). 결과가 오면 스왑 잠금이 걸리고 스킬 구성도 바뀐다.
	if (casterIsPlayer && static_pointer_cast<Player>(caster)->itemOp.weaponSwapPending) return reject(Protocol::ATTACK_RESULT_SWAP_PENDING);

	// 허용 오차(D-213)는 플레이어만: 지연이 흔들려 앞 동작·쿨타임이 끝나기 조금 전에 도착한 요청을 받아 준다(기본 0 = 끔).
	Character::CastCheck check;
	const SkillData* skill = caster->FindCastableSkill(slot, &check, casterIsPlayer ? GServerConfig.attackEarlyToleranceMs : 0);
	if (skill == nullptr) return reject(check.reason, check.remainMs);

	const Protocol::PositionInfo& pos = caster->GetPosition();
	constexpr float RAD_TO_DEG = 180.0f / MathUtils::PI;

	float yaw = aimYaw;
	float ax = aimX;
	float ay = aimY;

	// 근접 단일 타겟팅(투사체 속도 0)인데 대상이 없으면 헛스윙으로 받는다(D-278): 동작·쿨타임·이동 잠금은 그대로, 판정 때 대상이 없어 피해는 없음.
	const bool whiff = skill->targeting == SkillTargeting::Targeted && casterIsPlayer && targetId == 0 && skill->projSpeed <= 0.f;
	if (whiff)
	{
		if (!std::isfinite(yaw)) return reject(Protocol::ATTACK_RESULT_BAD_REQUEST);
	}
	else if (skill->targeting == SkillTargeting::Targeted)
	{
		// 클라이언트가 보낸 대상 id는 신뢰하지 않고, 존재/생존/적대 관계/사거리를 서버에서 다시 확인한다.
		shared_ptr<GameObject> targetObj = _room.GetGameObject(targetId);
		if (targetObj == nullptr) return reject(Protocol::ATTACK_RESULT_NO_TARGET);

		const Protocol::ObjectType wantedType = casterIsPlayer ? Protocol::ObjectType::OBJECT_TYPE_MONSTER : Protocol::ObjectType::OBJECT_TYPE_PLAYER;
		if (targetObj->GetType() != wantedType) return reject(Protocol::ATTACK_RESULT_NO_TARGET);
		if (static_pointer_cast<Character>(targetObj)->GetStat().IsDead()) return reject(Protocol::ATTACK_RESULT_TARGET_DEAD);

		const float dx = targetObj->GetPosition().x() - pos.x();
		const float dy = targetObj->GetPosition().y() - pos.y();
		const float dist = std::sqrt(dx * dx + dy * dy);
		// 이동 지연을 감안한 10% 여유 + 대상의 몸 반경(MN1, D-198)
		if (dist > skill->castRange * 1.1f + static_pointer_cast<Character>(targetObj)->GetBodyRadius()) return reject(Protocol::ATTACK_RESULT_TOO_FAR);

		yaw = std::atan2(dy, dx) * RAD_TO_DEG;
	}
	else
	{
		if (!std::isfinite(yaw)) return reject(Protocol::ATTACK_RESULT_BAD_REQUEST);

		if (skill->hitShape == HitShape::Zone)
		{
			if (!std::isfinite(ax) || !std::isfinite(ay)) return reject(Protocol::ATTACK_RESULT_BAD_REQUEST);

			// 사거리를 넘는 지점은 사거리 끝으로 보정한다.
			float dx = ax - pos.x();
			float dy = ay - pos.y();
			const float dist = std::sqrt(dx * dx + dy * dy);
			if (dist > skill->castRange && dist > 0.f)
			{
				const float scale = skill->castRange / dist;
				dx *= scale;
				dy *= scale;
				ax = pos.x() + dx;
				ay = pos.y() + dy;
			}
			if (dist > 0.f) yaw = std::atan2(dy, dx) * RAD_TO_DEG;
		}
	}

	// MP(A2.3b, D-253·D-254): 대상·사거리 검사를 통과한 뒤 마지막으로 본다. 몬스터는 MP가 없어 MpCost를 무시한다.
	if (casterIsPlayer && skill->mpCost > 0)
	{
		StatComponent& stat = caster->GetStat();
		if (stat.GetMp() < skill->mpCost) return reject(Protocol::ATTACK_RESULT_NOT_ENOUGH_MP);
		stat.SetMp(stat.GetMp() - skill->mpCost);
		if (shared_ptr<Session> session = static_pointer_cast<Player>(caster)->GetSession())
			session->Send(PacketSerializer::MAKE_SC_CHANGE_MP(stat.GetMp()));
	}

	// 여기부터 시전이 확정된다. 조준 해제는 SC_PLAYER_ATTACK이 알린다.
	aimNotice.pending = false;
	CommitCast(caster, *skill, check.actionCarryMs, check.cooldownCarryMs, targetId, yaw, ax, ay, seq, playerMs);
}

void RoomCombat::CommitCast(shared_ptr<Character> caster, const SkillData& skillRef, long long actionCarryMs, long long cooldownCarryMs, int targetId, float yaw, float ax, float ay, uint32_t seq, long long playerMs)
{
	const SkillData* skill = &skillRef;
	const bool casterIsPlayer = (caster->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER);
	caster->GetMutablePosition()->set_yaw(yaw);
	const Character::CastTiming timing = caster->BeginCast(*skill, actionCarryMs, cooldownCarryMs);
	if (casterIsPlayer)
	{
		Metrics::AttackAccepted.fetch_add(1);
		if (actionCarryMs > 0 || cooldownCarryMs > 0) Metrics::AttackEarlyAccepted.fetch_add(1);
		// 이동 잠금(D-199): 휘두르기가 끝날 때까지 이동을 받지 않는다. 보낸 시각부터 재므로 뒤늦게 온 이동도 시전 앞뒤가 맞게 판정된다. 판정 원점(castOrigin)이 시전한 자리에 머문다.
		if (const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID))
			static_pointer_cast<Player>(caster)->BeginMoveLock(playerMs, timing.moveLockMs, *rule);
	}

	// 느린 관통 투사체는 지면 목표가 없으므로 aim 지점 자리에 벽·지형에 막혀 멈추는 끝점을 싣는다(FP1 — 클라이언트 화살이 같은 곳에서 멈춤).
	// 이동 잠금으로 판정 시점의 출발점도 이 자리라 CreatePierceProjectile이 다시 계산해도 같은 값이 나온다.
	if (skill->hitShape == HitShape::Pierce)
	{
		const Protocol::PositionInfo& from = caster->GetPosition();
		const float range = ComputePierceRange(from, yaw, *skill);
		const float yawRad = yaw * MathUtils::PI / 180.0f;
		ax = from.x() + std::cos(yawRad) * range;
		ay = from.y() + std::sin(yawRad) * range;
	}

	// 몬스터 경고 패턴(보스 전투, D-338): 원 지점·돌진 끝을 정해 경고 칸에 싣고, 경고가 끝나는 순간(timing.hitDelayMs = TelegraphMs) 한 번 판정한다
	if (!casterIsPlayer && skill->telegraphMs > 0)
	{
		MonsterTelegraph telegraph = BuildTelegraph(caster, *skill, yaw, ax, ay);
		if (telegraph.shape == Protocol::TELEGRAPH_SHAPE_RECT) { ax = telegraph.endX; ay = telegraph.endY; }
		_room.BroadcastAOI(caster, PacketSerializer::MAKE_SC_MONSTER_ATTACK(caster->GetId(), skill->skillId, targetId, yaw, ax, ay, &telegraph), true);
		const int epoch = caster->GetType() == Protocol::ObjectType::OBJECT_TYPE_MONSTER ? static_pointer_cast<Monster>(caster)->GetPatternEpoch() : 0;
		const int id = ++_nextTelegraphId;
		_telegraphs[id] = PendingTelegraph{ caster->GetId(), skill->skillId, ComputeSkillDamage(*skill, caster->GetStat().GetAttackDamage()), epoch, std::move(telegraph) };
		_room.ReserveJob(static_cast<DWORD>(timing.hitDelayMs), &RoomCombat::ExecuteTelegraphHit, id);
		return;
	}

	// 플레이어와 몬스터는 패킷을 나눈다(D-337): 플레이어는 쿨타임·요청 순번, 몬스터는 경고 정보(경고 패턴은 위에서)
	if (casterIsPlayer)
		_room.BroadcastAOI(caster, PacketSerializer::MAKE_SC_PLAYER_ATTACK(caster->GetId(), skill->skillId, targetId, yaw, ax, ay, static_cast<int>(timing.cooldownMs), seq), true);
	else
		_room.BroadcastAOI(caster, PacketSerializer::MAKE_SC_MONSTER_ATTACK(caster->GetId(), skill->skillId, targetId, yaw, ax, ay), true);

	// 피해 = 스킬 BaseDamage + 시전자 공격력 × AttackScale ÷ 100 (D-112·D-253). 시전 순간에 확정해 즉시 판정·투사체·장판(틱마다 같은 값)에 쓴다
	// (판정 전에 무기를 바꿔도 이미 나간 공격은 그대로 — Docs/Server/Combat.md "피해와 판정"). 방어력 감소는 나중(Character::OnDamaged).
	const int damage = ComputeSkillDamage(*skill, caster->GetStat().GetAttackDamage());

	_room.ReserveJob(static_cast<DWORD>(timing.hitDelayMs), &RoomCombat::ExecuteSkillHit, caster->GetId(), skill->skillId, targetId, yaw, ax, ay, damage);
}

bool RoomCombat::IsWallBetween(const Protocol::PositionInfo& a, const Protocol::PositionInfo& b) const
{
	NavmeshManager* nav = _room.GetNavManager();
	return nav != nullptr && !nav->HasClearLine(a, b);
}

void RoomCombat::ExecuteSkillHit(int attackerId, int skillId, int targetId, float aimYaw, float aimX, float aimY, int damage)
{
	auto attackerObj = _room.GetGameObject(attackerId);
	if (attackerObj == nullptr) return;

	auto attackerChar = std::static_pointer_cast<Character>(attackerObj);

	Protocol::PositionInfo origin = attackerChar->GetPosition();
	if (attackerChar->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER)
		origin = static_pointer_cast<Player>(attackerChar)->castOrigin.value_or(origin);
	CombatProcessor::ProcessSkillHit(_room.shared_from_this(), attackerChar, origin, skillId, targetId, aimYaw, aimX, aimY, damage);
}

MonsterTelegraph RoomCombat::BuildTelegraph(const shared_ptr<Character>& caster, const SkillData& skill, float yaw, float ax, float ay)
{
	MonsterTelegraph t;
	t.telegraphMs = skill.telegraphMs;
	t.yaw = yaw;
	const Protocol::PositionInfo& from = caster->GetPosition();
	if (skill.hitShape == HitShape::Dash)
	{
		// 돌진: Range 고정, 벽·지형에 막히면 몸 반경만큼 앞에서 멈춘다(D-338). 끝점은 여기서 한 번 정하고(높이까지 내비메시에 맞춤)
		// 경고 칸·판정 직사각형·판정 뒤 이동이 모두 이 값을 쓴다. 시작점이 내비메시 밖이거나 끝점을 못 맞추면 제자리(길이 0)
		Protocol::PositionInfo end = from;
		if (NavmeshManager* nav = _room.GetNavManager())
			nav->FindDashEnd(from, yaw, skill.range, caster->GetBodyRadius(), end);
		else
		{
			const float yawRad = yaw * MathUtils::PI / 180.0f;
			end.set_x(from.x() + std::cos(yawRad) * skill.range);
			end.set_y(from.y() + std::sin(yawRad) * skill.range);
		}
		t.shape = Protocol::TELEGRAPH_SHAPE_RECT;
		t.width = skill.width;
		t.dashMs = skill.durationMs;
		t.startX = from.x();
		t.startY = from.y();
		t.endX = end.x();
		t.endY = end.y();
		t.endZ = end.z();
		return t;
	}
	// 원(Circle — 로더가 경고 스킬은 Circle·Dash뿐임을 보장): 지점은 몬스터가 MonsterSkillTable.Aim으로 골랐다(Target·Self·Spread)
	t.shape = Protocol::TELEGRAPH_SHAPE_CIRCLE;
	t.radius = skill.radius;
	if (caster->GetType() == Protocol::ObjectType::OBJECT_TYPE_MONSTER)
		t.points = static_pointer_cast<Monster>(caster)->GetPatternPoints();
	if (t.points.empty()) t.points.emplace_back(ax, ay);
	return t;
}

void RoomCombat::ExecuteTelegraphHit(int telegraphId)
{
	auto it = _telegraphs.find(telegraphId);
	if (it == _telegraphs.end()) return;
	const PendingTelegraph pending = std::move(it->second);
	_telegraphs.erase(it);
	const MonsterTelegraph& t = pending.telegraph;

	shared_ptr<GameObject> attackerObj = _room.GetGameObject(pending.attackerId);
	if (attackerObj == nullptr) return;
	shared_ptr<Character> attacker = static_pointer_cast<Character>(attackerObj);
	if (attacker->GetStat().IsDead()) return;
	// 경고 중 복귀·잠듦으로 리셋됐으면(그 뒤 다시 싸우는 중이어도) 판정·돌진 이동을 하지 않는다 — 끝난 전투의 패턴이 뒤늦게 때리지 않게
	shared_ptr<Monster> monster = attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_MONSTER ? static_pointer_cast<Monster>(attacker) : nullptr;
	if (monster && (monster->GetPatternEpoch() != pending.patternEpoch || monster->IsReturning()))
	{
		LOG_DEBUG("Combat", "경고 패턴 취소(리셋) monster={} skill={}", pending.attackerId, pending.skillId);
		return;
	}

	// 판정 순간의 서버 위치로 본다(D-338). 시야 안 살아 있는 플레이어만, 대상의 몸 반경을 더한다(MN1 — 플레이어는 0). 안전 구역은 Player::OnDamaged가 막는다
	// 돌진 직사각형: 시작→끝 방향 축으로 앞뒤 [-몸, 길이 + 몸], 옆 |폭/2 + 몸| (모서리까지 경고 칸과 같게 — MathUtils::CheckLine은 거리로 먼저 잘라 모서리가 빠짐)
	const float dashLen = std::sqrt((t.endX - t.startX) * (t.endX - t.startX) + (t.endY - t.startY) * (t.endY - t.startY));
	const float yawRad = t.yaw * MathUtils::PI / 180.0f;
	const float dirX = dashLen > 1.f ? (t.endX - t.startX) / dashLen : std::cos(yawRad);
	const float dirY = dashLen > 1.f ? (t.endY - t.startY) / dashLen : std::sin(yawRad);
	int hits = 0;
	for (int viewId : attacker->GetViewList())
	{
		shared_ptr<GameObject> obj = _room.GetGameObject(viewId);
		if (obj == nullptr || obj->GetType() != Protocol::ObjectType::OBJECT_TYPE_PLAYER) continue;
		shared_ptr<Character> target = static_pointer_cast<Character>(obj);
		if (target->GetStat().IsDead()) continue;

		const float body = target->GetBodyRadius();
		bool hit = false;
		if (t.shape == Protocol::TELEGRAPH_SHAPE_RECT)
		{
			const float vx = target->GetPosition().x() - t.startX, vy = target->GetPosition().y() - t.startY;
			const float fwd = vx * dirX + vy * dirY;
			const float side = std::fabs(vx * dirY - vy * dirX);
			hit = fwd >= -body && fwd <= dashLen + body && side <= t.width * 0.5f + body;
		}
		else
		{
			// 지점이 여러 개여도 한 사람은 한 번만 맞는다
			const float reach = t.radius + body;
			for (const auto& [px, py] : t.points)
			{
				const float dx = target->GetPosition().x() - px, dy = target->GetPosition().y() - py;
				if (dx * dx + dy * dy <= reach * reach) { hit = true; break; }
			}
		}
		if (!hit) continue;
		++hits;
		target->OnDamaged(pending.damage, pending.attackerId, attacker, pending.skillId);
	}
	LOG_DEBUG("Combat", "경고 패턴 판정 monster={} skill={} 맞음 {}명", pending.attackerId, pending.skillId, hits);

	// 돌진: 판정 뒤 끝점으로 옮긴다. 클라이언트는 SC_MONSTER_ATTACK의 dash_end·dash_ms로 따라간다
	if (monster && t.shape == Protocol::TELEGRAPH_SHAPE_RECT)
		monster->FinishDash(t.endX, t.endY, t.endZ, t.yaw);
}

void RoomCombat::DevMonster(shared_ptr<Player> player, int monsterId, int hpPct, int nextPatternRow)
{
	if (player == nullptr || !_room.IsInRoom(player)) return;

	auto reject = [&](Protocol::ItemResult result, const char* why) {
		LOG_WARN("Dev", "몬스터 조작 거부 player={} monster={} hpPct={} row={} 이유={}", player->GetId(), monsterId, hpPct, nextPatternRow, why);
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_DEV_MONSTER, result));
	};

	if (false == GServerConfig.devCommands) return reject(Protocol::ITEM_RESULT_NOT_ALLOWED, "DevCommands 꺼짐");
	auto it = _room._monsters.find(monsterId);
	if (it == _room._monsters.end() || it->second->GetStat().IsDead()) return reject(Protocol::ITEM_RESULT_NO_ITEM, "같은 Room에 살아 있는 몬스터가 아님");
	const shared_ptr<Monster>& monster = it->second;
	if (hpPct < 0 || hpPct > 100) return reject(Protocol::ITEM_RESULT_NO_ITEM, "hp_pct는 0~100");
	if (nextPatternRow != 0 && !monster->HasPatternRow(nextPatternRow)) return reject(Protocol::ITEM_RESULT_NO_ITEM, "그 몬스터의 MonsterSkillTable 행이 아님");

	LOG_INFO("Dev", "몬스터 조작 player={} monster={} hpPct={} row={}", player->GetId(), monsterId, hpPct, nextPatternRow);
	if (hpPct > 0) monster->DevSetHpPct(hpPct);
	if (nextPatternRow != 0) monster->DevForcePattern(nextPatternRow);
}

std::optional<Protocol::PositionInfo> RoomCombat::FindZoneFloor(const Protocol::PositionInfo& casterPos, float x, float y) const
{
	NavmeshManager* nav = _room.GetNavManager();
	if (nav == nullptr) return std::nullopt;

	constexpr float STEP_CM = 50.f;   // AdjustPositionToNavMesh가 찾는 수평 범위와 같다
	const float dx = casterPos.x() - x, dy = casterPos.y() - y;
	const float dist = std::sqrt(dx * dx + dy * dy);
	for (float back = 0.f; back <= dist; back += STEP_CM)
	{
		const float ratio = dist > 0.f ? back / dist : 0.f;
		Protocol::PositionInfo floor = casterPos;
		floor.set_x(x + dx * ratio);
		floor.set_y(y + dy * ratio);
		if (nav->AdjustPositionToNavMesh(floor)) return floor;
	}
	return std::nullopt;
}

void RoomCombat::CreateZone(shared_ptr<Character> attacker, const SkillData& skill, float x, float y, int damage)
{
	if (_room._closed.load()) return;
	SkillZone zone;
	zone.attackerId = attacker->GetId();
	zone.skillId = skill.skillId;
	zone.x = x;
	zone.y = y;
	zone.wallCheckPos = FindZoneFloor(attacker->GetPosition(), x, y);
	zone.radius = skill.radius;
	zone.damage = damage;
	zone.tickMs = max(1, skill.tickMs);
	zone.endTime = chrono::steady_clock::now() + chrono::milliseconds(skill.durationMs);
	_zones.push_back(std::move(zone));
	Metrics::ZonesCreated.fetch_add(1);
}

void RoomCombat::UpdateZones()
{
	if (_zones.empty()) return;

	const auto now = chrono::steady_clock::now();

	for (size_t i = 0; i < _zones.size();)
	{
		SkillZone& zone = _zones[i];

		shared_ptr<GameObject> attackerObj = _room.GetGameObject(zone.attackerId);
		if (now >= zone.endTime || attackerObj == nullptr)
		{
			_zones[i] = std::move(_zones.back());
			_zones.pop_back();
			continue;
		}

		shared_ptr<Character> attacker = static_pointer_cast<Character>(attackerObj);
		const float radiusSq = zone.radius * zone.radius;

		// 시전자가 플레이어면 몬스터를, 몬스터면 플레이어를 맞힌다. 장판 안에 들어온 순간 바로 피해를 주고 이후 tickMs마다 반복한다.
		auto hitTargets = [&](auto& container)
		{
			for (auto& [id, target] : container)
			{
				if (target->GetStat().IsDead()) continue;

				const float dx = target->GetPosition().x() - zone.x;
				const float dy = target->GetPosition().y() - zone.y;
				// 대상의 몸 반경만큼 장판을 넓게 본다(MN1, D-198). 플레이어는 0이라 radiusSq 그대로.
				const float body = target->GetBodyRadius();
				const float reachSq = body > 0.f ? (zone.radius + body) * (zone.radius + body) : radiusSq;
				if (dx * dx + dy * dy > reachSq) continue;

				auto& nextHit = zone.nextHit[id];
				if (now < nextHit) continue;
				if (zone.wallCheckPos && IsWallBetween(target->GetPosition(), *zone.wallCheckPos)) continue;

				nextHit = now + chrono::milliseconds(zone.tickMs);
				Metrics::ZoneHits.fetch_add(1);
				target->OnDamaged(zone.damage, zone.attackerId, attacker, zone.skillId);
			}
		};

		if (attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER) hitTargets(_room._monsters);
		else hitTargets(_room._players);

		++i;
	}
}
float RoomCombat::ComputePierceRange(const Protocol::PositionInfo& start, float yawDeg, const SkillData& skill)
{
	// 벽·지형에 막히면 거기서 멈춘다(D-278): 끝점이 막혀 있으면 막히지 않는 가장 먼 거리를 이분 탐색으로 찾는다(RayCast는 막히지 않으면 true).
	const float yawRad = yawDeg * MathUtils::PI / 180.0f;
	const float dirX = std::cos(yawRad), dirY = std::sin(yawRad);
	auto pointAt = [&](float dist)
	{
		Protocol::PositionInfo p = start;
		p.set_x(start.x() + dirX * dist);
		p.set_y(start.y() + dirY * dist);
		return p;
	};
	float maxDist = skill.range;
	NavmeshManager* nav = _room.GetNavManager();
	if (nav != nullptr && !nav->RayCast(start, pointAt(maxDist)))
	{
		float lo = 0.f, hi = maxDist;
		for (int i = 0; i < 8; ++i)   // 2500cm 기준 약 10cm 정밀도
		{
			const float mid = (lo + hi) * 0.5f;
			if (nav->RayCast(start, pointAt(mid))) lo = mid;
			else hi = mid;
		}
		maxDist = lo;
	}
	return maxDist;
}

void RoomCombat::CreatePierceProjectile(shared_ptr<Character> attacker, const Protocol::PositionInfo& start, const SkillData& skill, float yawDeg, int damage)
{
	if (_room._closed.load() || attacker == nullptr) return;

	SkillProjectile proj;
	proj.attackerId = attacker->GetId();
	proj.skillId = skill.skillId;
	const float yawRad = yawDeg * MathUtils::PI / 180.0f;
	proj.dirX = std::cos(yawRad);
	proj.dirY = std::sin(yawRad);
	// 출발점 = 시전자 중심 + 앞 ProjStartFwdCm(클라이언트 화살과 같은 자리, FP1 D-288). 끝점(벽)은 중심에서 잰 거리라 그만큼 뺀다
	proj.ox = start.x() + proj.dirX * skill.projStartFwdCm;
	proj.oy = start.y() + proj.dirY * skill.projStartFwdCm;
	proj.speed = skill.projSpeed;
	proj.halfWidth = skill.width * 0.5f;
	proj.damage = damage;
	proj.maxHits = skill.maxTargets;
	proj.lastTime = chrono::steady_clock::now();

	const float maxDist = ComputePierceRange(start, yawDeg, skill) - skill.projStartFwdCm;
	proj.maxDist = maxDist;
	LOG_DEBUG("Combat", "Pierce 생성: 시전자 {} 출발 ({:.0f}, {:.0f}) yaw {:.1f} 사거리 {:.0f}/{:.0f}", proj.attackerId, proj.ox, proj.oy, yawDeg, maxDist, skill.range);
	if (proj.maxDist <= 0.f) return;

	_projectiles.push_back(std::move(proj));
	// 방 틱(100ms)보다 촘촘히 판정한다 — 화살이 몸을 지나간 뒤 최대 100ms(100cm) 늦게 피해가 뜨던 것(FP1 D-288)
	if (!_projectileTickPending)
	{
		_projectileTickPending = true;
		_room.ReserveJob(PROJECTILE_TICK_MS, &RoomCombat::ProjectileTick);
	}
}

void RoomCombat::ProjectileTick()
{
	_projectileTickPending = false;
	UpdateProjectiles();
	if (!_projectiles.empty())
	{
		_projectileTickPending = true;
		_room.ReserveJob(PROJECTILE_TICK_MS, &RoomCombat::ProjectileTick);
	}
}

void RoomCombat::UpdateProjectiles()
{
	if (_projectiles.empty()) return;

	const auto now = chrono::steady_clock::now();

	for (size_t i = 0; i < _projectiles.size();)
	{
		SkillProjectile& proj = _projectiles[i];

		// 시전자가 방을 떠나면(다른 Room 이동·접속 종료) 투사체도 사라진다(D-278 — 장판과 같은 규칙).
		shared_ptr<GameObject> attackerObj = _room.GetGameObject(proj.attackerId);
		if (attackerObj == nullptr)
		{
			_projectiles[i] = std::move(_projectiles.back());
			_projectiles.pop_back();
			continue;
		}
		shared_ptr<Character> attacker = static_pointer_cast<Character>(attackerObj);

		float dt = chrono::duration<float>(now - proj.lastTime).count();
		if (dt < 0.f) dt = 0.f;
		if (dt > 0.5f) dt = 0.5f;
		proj.lastTime = now;
		const float from = proj.traveled;
		const float to = min(proj.maxDist, from + proj.speed * dt);

		// 이번 틱에 지나간 구간 [from, to] 안에서 폭 안에 있는 대상을 한 번씩 맞힌다. 몸 반경만큼 넓게 본다(MN1, D-198).
		// 맞힐 수가 정해져 있으면(MaxTargets, D-334) 앞에 있는 대상부터 맞히고 다 채우면 그 자리에서 멈춘다.
		struct Candidate { float along; int id; shared_ptr<Character> target; };
		vector<Candidate> candidates;
		auto collect = [&](auto& container)
		{
			for (auto& [id, target] : container)
			{
				if (target->GetStat().IsDead() || proj.hitIds.count(id)) continue;

				const float rx = target->GetPosition().x() - proj.ox;
				const float ry = target->GetPosition().y() - proj.oy;
				const float along = rx * proj.dirX + ry * proj.dirY;
				const float side = std::fabs(rx * proj.dirY - ry * proj.dirX);
				const float body = target->GetBodyRadius();
				if (along < from - body || along > to + body) continue;
				if (side > proj.halfWidth + body) continue;
				candidates.push_back({ along, id, target });
			}
		};

		if (attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER) collect(_room._monsters);
		else collect(_room._players);

		bool stopped = false;
		if (candidates.size() > 1)
			std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.along < b.along; });
		for (const Candidate& c : candidates)
		{
			proj.hitIds.insert(c.id);
			LOG_DEBUG("Combat", "Pierce 명중: 시전자 {} 대상 {} 진행 {:.0f} (구간 {:.0f}~{:.0f})", proj.attackerId, c.id, c.along, from, to);
			c.target->OnDamaged(proj.damage, proj.attackerId, attacker, proj.skillId);
			if (proj.maxHits > 0 && static_cast<int>(proj.hitIds.size()) >= proj.maxHits)
			{
				stopped = true;
				break;
			}
		}

		proj.traveled = to;
		if (stopped || proj.traveled >= proj.maxDist)
		{
			_projectiles[i] = std::move(_projectiles.back());
			_projectiles.pop_back();
			continue;
		}
		++i;
	}
}

void RoomCombat::ApplyDelayedDamage(int targetId, int attackerId, int damage, int skillId)
{
	auto targetObj = _room.GetGameObject(targetId);
	// 이미 발사된 투사체는 공격자가 날아가는 동안 사라졌어도(접속 종료 등) 피해를 준다. 이때 attackerObj는 nullptr다.
	auto attackerObj = _room.GetGameObject(attackerId);

	if (targetObj == nullptr) return;

	auto targetChar = std::static_pointer_cast<Character>(targetObj);

	if (!targetChar->GetStat().IsDead())
	{
		LOG_DEBUG("Room", "Target[{}] Dmg: {}", targetId, damage);
		targetChar->OnDamaged(damage, attackerId, static_pointer_cast<Character>(attackerObj), skillId);
	}
}
