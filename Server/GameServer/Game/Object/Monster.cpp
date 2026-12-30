#include "pch.h"
#include "Game/Object/Monster.h"
#include "Game/Object/Player.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomCombat.h"
#include "Game/Room/RoomDrops.h"
#include "Game/Room/RoomGrowth.h"
#include "Game/World/NavmeshManager.h"
#include "Data/ServerData.h"
#include "Game/Room/RoomQuest.h"
#include "Game/Room/RoomTransfer.h"

Monster::Monster(int templateId) : Character(Protocol::ObjectType::OBJECT_TYPE_MONSTER)
{
	// 몬스터 종류는 template_id(MonsterTable ID)로 알린다. PlayerType은 플레이어 체형 전용이라 NONE.
	_objectInfo.set_player_type(Protocol::PLAYER_TYPE_NONE);
	_objectInfo.set_template_id(templateId);

	// MonsterTable 행이 스탯(고정 공격력 포함)과 기본 공격 스킬을 정한다. 로더가 SkillId의 존재를, Room이 템플릿의 존재를 보장한다.
	if (const MonsterData* monsterData = DataManager::GetMonsterData(templateId)) {
		_statInfo.InitFromData(_objectInfo.mutable_stat(), monsterData->stat);
		_skillId = monsterData->skillId;
		// 기본 공격이 닿는 거리 = 판정 종류별(대상 지정 CastRange, 관통 투사체 Range, 그 밖 Radius — D-334)
		if (const SkillData* skill = DataManager::GetSkillData(_skillId)) {
			_attackRange = GetSkillReachCm(*skill);
		}
		_callRadius = static_cast<float>(monsterData->callRadiusCm);
		_keepRange = static_cast<float>(monsterData->keepRangeCm);
		_wanderRadius = static_cast<float>(monsterData->wanderRadiusCm);
		_aggroRange = static_cast<float>(monsterData->aggroRangeCm);
		_leashRange = static_cast<float>(monsterData->leashRangeCm);
		_returnMode = monsterData->returnMode;
		_hitStunMs = monsterData->hitStunMs;
		_bodyRadius = static_cast<float>(monsterData->bodyRadiusCm);
	}

	_maxSpeed = _statInfo.GetMoveSpeed();

	_aiDecisionTimer.Reset(0);
}

Monster::~Monster()
{
}

void Monster::Update(float deltaTime)
{
	if (_statInfo.IsDead()) return;

	if (!_wakeUp) return;

	// 추격 제한·안전 구역은 방 틱마다, 대상·스킬 고르기는 WorldTable.AiDecisionMs마다(D-335)
	CheckLeash();
	if (_aiDecisionTimer.IsReady())
	{
		auto room = GetCurrentRoom();
		const WorldData* world = room ? room->GetWorldData() : nullptr;
		_aiDecisionTimer.Reset(world ? world->aiDecisionMs : 200);
		UpdateAI();
		if (!_wakeUp) return;   // 판단 중에 잠들었다(시야에 살아 있는 플레이어 없음)
	}

	const float prevX = _objectInfo.position().x(), prevY = _objectInfo.position().y();
	if (_hasPath) {
		FollowPath(deltaTime);
	}

	// 실제 위치 이동은 여기(MovableObject::ApplyMovement)에서 일어난다. FollowPath는 방향만 정한다.
	Character::Update(deltaTime);

	// 이번 틱에 위치가 바뀌었으면 이동이 끝난 뒤의 위치로 시야(AOI)를 갱신한다.
	// (이동 전에 갱신하면 AOI가 한 틱 늦은 위치를 갖고, 마지막 걸음은 상태가 IDLE로 바뀌어 빠진다 — A1.3c 시야 감사로 발견)
	if (_objectInfo.position().x() != prevX || _objectInfo.position().y() != prevY)
	{
		if (auto room = GetCurrentRoom()) {
			room->NpcMove(std::static_pointer_cast<Monster>(shared_from_this()));
		}
	}

	SyncTargetId();
}

void Monster::SyncTargetId()
{
	// 대상이 바뀐 경로가 여러 곳(피격·색적·복귀·잠듦)이라 틱 끝에서 한 번 비교해 바뀌었을 때만 알린다(FP1, D-286).
	// 클라이언트는 이 값으로 몬스터 HP바를 숨긴다 — 복귀(RETURN)·배회 중에는 0.
	int targetId = 0;
	if (_monsterState == MonsterState::Trace || _monsterState == MonsterState::Attack || _monsterState == MonsterState::Hit)
		if (auto target = _targetPlayer.lock()) targetId = target->GetId();
	if (_objectInfo.target_id() == targetId) return;
	_objectInfo.set_target_id(targetId);
	if (auto room = GetCurrentRoom())
		room->QueueMove(static_pointer_cast<Character>(shared_from_this()));   // 이동 묶음에 실림(P2, D-307)
}

void Monster::OnDamaged(int damage, int attackerId, std::shared_ptr<Character> attacker, int skillId)
{
	if (_statInfo.IsDead()) return;

	std::shared_ptr<Player> attackerPlayer;
	if (attacker && attacker->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER)
		attackerPlayer = std::static_pointer_cast<Player>(attacker);

	// 안전 구역 안에서 준 피해는 받지 않는다(양방향 차단, D-195). 공격자가 이미 사라졌으면(nullptr) 그대로 적용한다.
	if (attackerPlayer) {
		auto room = GetCurrentRoom();
		if (room && room->GetGameMap().IsInSafeZone(attackerPlayer->GetPosition())) return;
	}

	// 복귀 중 피해 무시(ReturnMode 1)
	if (_monsterState == MonsterState::Return && _returnMode == MONSTER_RETURN_EVADE) return;

	const int hpBefore = _statInfo.GetHp();
	_hitTimer.Reset(_hitStunMs);
	Character::OnDamaged(damage, attackerId, attacker, skillId);

	// 이 피해로 죽었으면 OnDead가 상태를 정리했다. 죽은 몬스터의 상태를 다시 바꾸지 않는다.
	if (_statInfo.IsDead()) return;

	// 보스 단계(D-338): HP가 기준 아래로 처음 내려가면 다음 단계로. 패턴 중에도 상태는 바꾸지 않는다(아래 분기는 대상이 있으면 어그로만 쌓음)
	CheckPhase();

	// 어그로 = 실제로 깎인 HP 누적(D-335). 대상 교체는 판단 때(PickTarget) 한다
	if (attackerPlayer)
		_aggro[attackerPlayer->GetId()] += max(0, hpBefore - _statInfo.GetHp());

	// 걸어서 복귀 중(ReturnMode 0): 나와 공격자가 모두 추격 제한 안일 때만 다시 쫓는다. 아니면 맞으면서 계속 돌아간다.
	if (_monsterState == MonsterState::Return)
	{
		const float leashSq = _leashRange * _leashRange;
		if (attackerPlayer && IsTargetable(attackerPlayer) && DistSqToHome() <= leashSq &&
			DistSqFromHome(attackerPlayer->GetPosition().x(), attackerPlayer->GetPosition().y()) <= leashSq)
		{
			_targetPlayer = attackerPlayer;
			ChangeState(MonsterState::Trace);
			CallPack(attackerPlayer);
		}
		return;
	}

	// 이미 쫓거나 싸우는 대상이 있으면 그대로 둔다(교체는 어그로로 판단 때 — D-335). 무리는 맞을 때마다 부른다(대상 없는 몬스터만 응함).
	if ((_monsterState == MonsterState::Trace || _monsterState == MonsterState::Attack) && IsTargetable(_targetPlayer.lock()))
	{
		if (attackerPlayer && IsTargetable(attackerPlayer)) CallPack(attackerPlayer);
		return;
	}

	ChangeState(MonsterState::Hit);

	// 대상이 없을 때 맞으면 선공·비선공 모두 공격자를 쫓는다(거리 무관 — 포기는 추격 제한이 정한다).
	// 공격자가 사라졌거나 대상으로 삼을 수 없으면 HIT에 머물다 경직이 끝나면 배회로 돌아간다(UpdateHit).
	if (attackerPlayer && IsTargetable(attackerPlayer)) {
		_targetPlayer = attackerPlayer;
		ChangeState(MonsterState::Trace);
		CallPack(attackerPlayer);
	}
}

bool Monster::AnswerCall(const std::shared_ptr<Player>& target)
{
	if (_statInfo.IsDead() || _monsterState == MonsterState::Return) return false;
	if ((_monsterState == MonsterState::Trace || _monsterState == MonsterState::Attack || _monsterState == MonsterState::Hit) &&
		IsTargetable(_targetPlayer.lock())) return false;
	if (!IsTargetable(target)) return false;

	_called = true;
	_wakeUp = true;
	_targetPlayer = target;
	ChangeState(MonsterState::Trace);
	return true;
}

void Monster::CallPack(const std::shared_ptr<Player>& target)
{
	if (_callRadius <= 0.f || _called || _spawnIndex < 0) return;
	auto room = GetCurrentRoom();
	if (room == nullptr) return;

	const float radiusSq = _callRadius * _callRadius;
	int answered = 0;
	for (const auto& [id, other] : room->GetMonsters())
	{
		if (other.get() == this || other->GetSpawnIndex() != _spawnIndex) continue;
		const float dx = other->GetPosition().x() - GetPosition().x();
		const float dy = other->GetPosition().y() - GetPosition().y();
		if (dx * dx + dy * dy > radiusSq) continue;
		if (other->AnswerCall(target)) ++answered;
	}
	if (answered > 0)
		LOG_DEBUG("Monster", "무리 호출 monster={} target={} 응답 {}마리", GetId(), target->GetId(), answered);
}

void Monster::OnDead(std::shared_ptr<Character> attacker)
{
	Character::OnDead(attacker);
	StopMove();
	ChangeState(MonsterState::None);

	// 사망 연출 시간이 지나면 월드에서 제거하고, 그 시점부터 리스폰을 예약한다. (Room::RemoveMonster)
	if (auto room = GetCurrentRoom()) {
		const MonsterData* data = DataManager::GetMonsterData(_objectInfo.template_id());
		const int removeDelayMs = data ? data->deathRemoveDelayMs : 3000;
		room->ReserveJob(removeDelayMs, &Room::RemoveMonster, GetId());

		// 처치를 인정받는 사람(막타 + 시야 안 파티원)은 한 번만 계산해 경험치와 퀘스트 처치 인정이 함께 쓴다(Q1, D-261).
		const vector<shared_ptr<Player>> receivers = room->GetGrowth().GetKillReceivers(attacker);
		// 처치 경험치(A2.3b, D-254): 드랍 롤보다 먼저. 막타 + 시야 안 파티원이 나눈다.
		room->GetGrowth().GrantKillExp(receivers, _objectInfo.template_id());
		// 퀘스트 처치 인정(Q1): 경험치가 0인 몬스터도 센다. 던전에서는 같은 방의 파티원 전원.
		room->GetQuest().CreditKill(receivers, _objectInfo.template_id());

		// 드랍 롤(A3.4, D-157): DropTable의 이 몬스터 행을 각각 굴려 사망 지점 둘레에 떨어뜨린다. 소유권은 막타(attacker).
		room->GetDrops().SpawnMonsterDrops(_objectInfo.template_id(), GetPosition(), attacker);

		if (_isBoss) room->GetTransfer().OnBossDead();
	}
}

void Monster::UpdateAI()
{
	// 시야에 살아 있는 플레이어가 없다(시체만 보고 깨어 있지 않게 — 부활하면 RoomTransfer가 다시 깨운다)
	if (!HasLivePlayerInView())
	{
		if (_monsterState == MonsterState::Return)
			UpdateReturn();
		else
			SleepIfNoPlayer();
		return;
	}

	switch (_monsterState)
	{
	case MonsterState::None:   UpdateNone();   break;
	case MonsterState::Patrol: UpdatePatrol(); break;
	case MonsterState::Trace:  UpdateTrace();  break;
	case MonsterState::Attack: UpdateAttack(); break;
	case MonsterState::Hit:    UpdateHit();    break;
	case MonsterState::Return: UpdateReturn(); break;
	}
}

void Monster::ChangeState(MonsterState newState)
{
	if (_monsterState == newState) return;

	StopMove();
	_monsterState = newState;

	if (_monsterState == MonsterState::Trace) {
		_pathSearchTimer.Reset(0);
	}
	else if (_monsterState == MonsterState::Patrol) {
		_patrolTimer.Reset(1000);
	}
	else if (_monsterState == MonsterState::Return) {
		_targetPlayer.reset();
		_aggro.clear();
		_called = false;
		_attackedSinceRetreat = true;
		CancelPattern();
		_pathSearchTimer.Reset(0);
		// 홈까지 걷는 데 걸릴 시간의 두 배 + 5초 안에 닿지 못하면 홈으로 옮긴다(UpdateReturn).
		const float distCm = sqrtf(DistSqToHome());
		_returnTimer.Reset(static_cast<long long>(distCm / max(_maxSpeed, 1.f) * 2000.f) + 5000);
	}
}

void Monster::UpdateNone()
{

}

float Monster::DistSqFromHome(float x, float y) const
{
	if (!_hasHome) return 0.f;
	const float dx = x - _homePos.x(), dy = y - _homePos.y();
	return dx * dx + dy * dy;
}

float Monster::DistSqToHome() const
{
	return DistSqFromHome(_objectInfo.position().x(), _objectInfo.position().y());
}

bool Monster::IsTargetable(const std::shared_ptr<Player>& player) const
{
	if (player == nullptr) return false;
	// 내 시야 목록에 없으면 방을 나갔거나 시야 밖이다(Player 객체는 세션이 잡고 있어 방을 나가도 살아 있다).
	// 시야 목록(이 Room의 데이터)을 먼저 본다 — 다른 Room으로 옮긴 플레이어의 필드는 그 Room 스레드의 것이라 읽지 않는다(DG3b).
	if (std::find(_viewList.begin(), _viewList.end(), player->GetId()) == _viewList.end()) return false;
	if (player->GetStat().IsDead()) return false;
	auto room = GetCurrentRoom();
	if (room == nullptr) return false;
	return !room->GetGameMap().IsInSafeZone(player->GetPosition());
}

bool Monster::IsInSafeZone() const
{
	auto room = GetCurrentRoom();
	return room != nullptr && room->GetGameMap().IsInSafeZone(_objectInfo.position());
}

void Monster::UpdatePatrol()
{
	auto room = GetCurrentRoom();
	if (room == nullptr) return;

	// 홈에서 배회 반경 밖에 있으면(추격 중 잠들었다 깨어난 경우 등) 배회가 아니라 복귀부터 한다.
	const float homeSlack = _wanderRadius + 200.f;
	if (_hasHome && DistSqToHome() > homeSlack * homeSlack)
	{
		ChangeState(MonsterState::Return);
		return;
	}

	// 선공(AggroRangeCm > 0)만 먼저 찾는다. 후보 = 대상으로 삼을 수 있고, 인식 범위 안이고, 홈에서 추격 제한 안에 있는 가장 가까운 플레이어.
	// (추격 제한 밖의 플레이어를 잡으면 쫓자마자 복귀해 추격·복귀를 되풀이한다)
	if (_aggroRange > 0.f)
	{
		std::shared_ptr<Player> closestPlayer = nullptr;
		float currentMinDistSq = FLT_MAX;
		const float aggroRangeSq = _aggroRange * _aggroRange;
		const float leashSq = _leashRange * _leashRange;

		for (int objectId : _viewList)
		{
			auto object = room->GetGameObject(objectId);
			if (!object || object->GetType() != Protocol::ObjectType::OBJECT_TYPE_PLAYER) continue;

			shared_ptr<Player> player = std::static_pointer_cast<Player>(object);

			float diffX = player->GetPosition().x() - GetPosition().x();
			float diffY = player->GetPosition().y() - GetPosition().y();
			float distSq = diffX * diffX + diffY * diffY;

			if (distSq < currentMinDistSq && distSq <= aggroRangeSq && IsTargetable(player) &&
				DistSqFromHome(player->GetPosition().x(), player->GetPosition().y()) <= leashSq)
			{
				currentMinDistSq = distSq;
				closestPlayer = player;
			}
		}

		if (closestPlayer)
		{
			_targetPlayer = closestPlayer;
			ChangeState(MonsterState::Trace);
			return;
		}
	}

	if (!_hasPath && _patrolTimer.IsReady())
	{
		// 배회: 홈 중심 MonsterTable.WanderRadiusCm 안의 임의 지점(현재 위치 기준으로 고르면 걸을수록 스폰 지점에서 멀어진다)
		Protocol::PositionInfo randomDest = room->GetGameMap().GetRandomPosNear(_hasHome ? _homePos : _objectInfo.position(), _wanderRadius);

		std::vector<Protocol::PositionInfo> newPath;
		if (room->GetNavManager()->FindPath(_objectInfo.position(), randomDest, newPath))
		{
			SetPath(newPath);
			long long waitTime = 1000;
			_patrolTimer.Reset(waitTime);
		}
		else
		{
			_patrolTimer.Reset(500);
		}
	}
}

void Monster::UpdateTrace()
{
	// 대상을 잃으면 남은 어그로로 넘어가고, 아무도 없을 때만 복귀한다(D-335). 추격 제한·안전 구역은 CheckLeash가 틱마다 본다.
	// 대상과의 거리로는 포기하지 않는다(원거리 공격을 맞고도 쫓아가야 한다).
	shared_ptr<Player> target = PickTarget();
	if (target == nullptr)
	{
		ChangeState(MonsterState::Return);
		return;
	}

	float diffX = target->GetPosition().x() - _objectInfo.position().x();
	float diffY = target->GetPosition().y() - _objectInfo.position().y();
	float distSq = diffX * diffX + diffY * diffY;

	// 쫓는 중에도 패턴 스킬(사거리가 긴 마법 등)이 맞으면 멈춰서 쓴다
	if (TryPatternSkill(target, sqrtf(distSq))) return;

	if (distSq <= _attackRange * _attackRange && !IsWallBetween(target))
	{
		ChangeState(MonsterState::Attack);
		return;
	}
	// 시전 동작 중에는 걷지 않는다(판정 원점이 시전한 자리에 머문다)
	if (IsActing()) return;

	const float movedX = target->GetPosition().x() - _lastTargetPos.x(), movedY = target->GetPosition().y() - _lastTargetPos.y();
	const float targetMovedDistSq = movedX * movedX + movedY * movedY;

	if ((!_hasPath || targetMovedDistSq > 10000.f) && _pathSearchTimer.IsReady())
	{
		auto room = GetCurrentRoom();
		if (room && room->GetNavManager())
		{
			std::vector<Protocol::PositionInfo> newPath;
			if (room->GetNavManager()->FindPath(GetPosition(), target->GetPosition(), newPath))
			{
				SetPath(newPath);
				_lastTargetPos = target->GetPosition();
				_pathSearchTimer.Reset(1000); 
			}
			else
			{
				_pathSearchTimer.Reset(500);
			}
		}
	}
}

void Monster::UpdateAttack()
{
	// 대상 고르기·포기 조건은 UpdateTrace와 같다.
	auto target = PickTarget();
	if (target == nullptr)
	{
		ChangeState(MonsterState::Return);
		return;
	}

	float diffX = target->GetPosition().x() - _objectInfo.position().x();
	float diffY = target->GetPosition().y() - _objectInfo.position().y();
	float distSq = diffX * diffX + diffY * diffY;

	// 거리가 멀어지면 다시 추적(후퇴 중이면 도착할 때까지 기다린다)
	if (distSq > _attackRange * _attackRange && !_hasPath)
	{
		ChangeState(MonsterState::Trace);
		return;
	}

	// 공격 간격은 공용 행동 잠금(Character::BeginCast, 애니메이션 1회 ÷ AttackSpeed)이 정한다. 물러나는 중에는 공격하지 않는다.
	if (IsActing() || IsHit() || _hasPath) return;

	// 벽에 가려졌으면 막히지 않는 자리까지 다시 쫓는다
	if (IsWallBetween(target))
	{
		ChangeState(MonsterState::Trace);
		return;
	}

	const float dist = sqrtf(distSq);
	if (TryRetreat(target, dist)) return;
	if (TryPatternSkill(target, dist)) return;
	if (CastAtTarget(0, target)) _attackedSinceRetreat = true;
}

bool Monster::CastAtTarget(int slot, const std::shared_ptr<Player>& target)
{
	shared_ptr<Room> room = GetCurrentRoom();
	if (room == nullptr) return false;

	const float tx = target->GetPosition().x(), ty = target->GetPosition().y();
	_objectInfo.mutable_position()->set_yaw(XMConvertToDegrees(atan2f(ty - _objectInfo.position().y(), tx - _objectInfo.position().x())));
	room->GetCombat().CastSkill(static_pointer_cast<Character>(shared_from_this()), slot, target->GetId(), _objectInfo.position().yaw(), tx, ty, 0u, 0LL);
	// 시전이 받아들여지면 행동 잠금이 걸린다(부르기 전에는 행동 중이 아니었다)
	return IsActing();
}

bool Monster::IsWallBetween(const std::shared_ptr<Player>& target) const
{
	auto room = GetCurrentRoom();
	return room != nullptr && room->GetCombat().IsWallBetween(target->GetPosition(), _objectInfo.position());
}

bool Monster::TryPatternSkill(const std::shared_ptr<Player>& target, float dist)
{
	if (IsActing() || IsHit()) return false;
	const std::vector<MonsterSkillData>& rows = DataManager::GetMonsterSkills(_objectInfo.template_id());

	// 1) 단계 진입 스킬(보스 전투, D-338): 거리·쿨타임과 상관없이 가장 먼저. 그 단계에 같은 스킬 행이 있으면 그 조준·쿨타임을 쓰고, 없으면 내 자리 중심
	if (_pendingEnterSkillId != 0)
	{
		const int skillId = _pendingEnterSkillId;
		_pendingEnterSkillId = 0;
		const MonsterSkillData* row = nullptr;
		for (const MonsterSkillData& r : rows)
			if (r.skillId == skillId && (r.phase == 0 || r.phase == _phase)) { row = &r; break; }
		MonsterSkillData selfRow{};
		if (row == nullptr)
		{
			selfRow.skillId = skillId;
			selfRow.aim = MonsterSkillAim::Self;
			selfRow.targetCount = 1;
			selfRow.repeat = 1;
			row = &selfRow;
		}
		return CastPatternRow(*row, target, false);
	}

	// 2) 반복(돌진 2연속 등): 앞 시전의 행동 잠금이 끝나고 RepeatGapMs가 지나면 대상을 다시 겨눠 쓴다. 기다리는 동안은 다른 행동을 하지 않는다
	if (_repeatLeft > 0)
	{
		if (!_repeatTimer.IsReady()) return true;
		const MonsterSkillData* row = FindPatternRow(_repeatRowId);
		--_repeatLeft;
		if (row != nullptr && CastPatternRow(*row, target, true)) return true;
		_repeatLeft = 0;
	}

	// 3) 시험용 강제 행(CS_DEV_MONSTER): 거리·쿨타임과 상관없이 한 번
	if (_forcedRowId != 0)
	{
		const MonsterSkillData* row = FindPatternRow(_forcedRowId);
		_forcedRowId = 0;
		if (row != nullptr && CastPatternRow(*row, target, false)) return true;
	}

	if (rows.empty()) return false;

	// 4) 단계·거리·행 쿨타임이 맞는 행 중 가중치로 하나
	const bool walled = IsWallBetween(target);
	auto isUsable = [&](const MonsterSkillData& row)
	{
		if (row.phase != 0 && row.phase != _phase) return false;
		if (dist < row.minRangeCm || dist > row.maxRangeCm) return false;
		auto it = _patternCooldowns.find(row.id);
		if (it != _patternCooldowns.end() && !it->second.IsReady()) return false;
		// 벽에 가려진 대상에게는 경고 패턴만 쓴다(표시된 원은 벽과 상관없이 맞는다)
		const SkillData* skill = DataManager::GetSkillData(row.skillId);
		return !walled || (skill != nullptr && skill->telegraphMs > 0);
	};
	int totalWeight = 0;
	for (const MonsterSkillData& row : rows)
		if (isUsable(row)) totalWeight += row.weight;
	if (totalWeight <= 0) return false;

	int pick = Utils::GetRandom(1, totalWeight);
	const MonsterSkillData* chosen = nullptr;
	for (const MonsterSkillData& row : rows)
	{
		if (!isUsable(row)) continue;
		pick -= row.weight;
		if (pick <= 0) { chosen = &row; break; }
	}
	if (chosen == nullptr) return false;
	return CastPatternRow(*chosen, target, false);
}

bool Monster::CastPatternRow(const MonsterSkillData& row, const std::shared_ptr<Player>& target, bool isRepeat)
{
	BuildPatternPoints(row, target);
	StopMove();
	_patternSkillId = row.skillId;
	const bool cast = CastAtTarget(1, target);
	_patternSkillId = 0;
	_patternPoints.clear();
	if (!cast) return false;

	if (!isRepeat)
	{
		if (row.id != 0) _patternCooldowns[row.id].Reset(row.cooldownMs);
		_repeatRowId = row.id;
		_repeatLeft = row.id != 0 ? row.repeat - 1 : 0;
	}
	if (_repeatLeft > 0) _repeatTimer.Reset(_actionTimer.RemainMs() + row.repeatGapMs);
	_attackedSinceRetreat = true;
	return true;
}

void Monster::BuildPatternPoints(const MonsterSkillData& row, const std::shared_ptr<Player>& target)
{
	_patternPoints.clear();
	const SkillData* skill = DataManager::GetSkillData(row.skillId);
	if (skill == nullptr || skill->hitShape != HitShape::Circle) return;

	switch (row.aim)
	{
	case MonsterSkillAim::Target:
		_patternPoints.emplace_back(target->GetPosition().x(), target->GetPosition().y());
		break;
	case MonsterSkillAim::Self:
		_patternPoints.emplace_back(_objectInfo.position().x(), _objectInfo.position().y());
		break;
	case MonsterSkillAim::Spread:
	{
		// 대상 먼저, 그다음 시야 안 대상 가능 플레이어를 가까운 순으로
		_patternPoints.emplace_back(target->GetPosition().x(), target->GetPosition().y());
		std::vector<std::pair<float, std::shared_ptr<Player>>> others;
		if (auto room = GetCurrentRoom())
		{
			for (int objectId : _viewList)
			{
				if (objectId == target->GetId()) continue;
				auto obj = room->GetGameObject(objectId);
				if (obj == nullptr || obj->GetType() != Protocol::ObjectType::OBJECT_TYPE_PLAYER) continue;
				auto player = std::static_pointer_cast<Player>(obj);
				if (!IsTargetable(player)) continue;
				const float dx = player->GetPosition().x() - GetPosition().x(), dy = player->GetPosition().y() - GetPosition().y();
				others.emplace_back(dx * dx + dy * dy, player);
			}
		}
		std::sort(others.begin(), others.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		for (const auto& [distSq, player] : others)
		{
			if (static_cast<int>(_patternPoints.size()) >= row.targetCount) break;
			_patternPoints.emplace_back(player->GetPosition().x(), player->GetPosition().y());
		}
		// 모자라면 대상 둘레에 고르게(반지름 × 1.6 — 원끼리 조금 겹치지 않게), 시작 각도는 무작위
		const int missing = row.targetCount - static_cast<int>(_patternPoints.size());
		if (missing > 0)
		{
			const float ring = skill->radius * 1.6f;
			const float start = XMConvertToRadians(static_cast<float>(Utils::GetRandom(0, 359)));
			for (int i = 0; i < missing; ++i)
			{
				const float a = start + XM_2PI * i / missing;
				_patternPoints.emplace_back(target->GetPosition().x() + cosf(a) * ring, target->GetPosition().y() + sinf(a) * ring);
			}
		}
		break;
	}
	}
}

const MonsterSkillData* Monster::FindPatternRow(int rowId) const
{
	for (const MonsterSkillData& row : DataManager::GetMonsterSkills(_objectInfo.template_id()))
		if (row.id == rowId) return &row;
	return nullptr;
}

bool Monster::HasPatternRow(int rowId) const
{
	return FindPatternRow(rowId) != nullptr;
}

void Monster::CheckPhase()
{
	const std::vector<MonsterPhaseData>& phases = DataManager::GetMonsterPhases(_objectInfo.template_id());
	int next = _phase;
	// phases[i]는 i + 1단계(로더가 1부터 빠짐없음을 보장). 지금 단계 다음부터 HP 기준을 넘은 만큼 오른다
	for (size_t i = static_cast<size_t>(_phase); i < phases.size(); ++i)
	{
		const MonsterPhaseData& p = phases[i];
		if (p.trigger == MonsterPhaseTrigger::HpBelowPct &&
			static_cast<long long>(_statInfo.GetHp()) * 100 < static_cast<long long>(_statInfo.GetMaxHp()) * p.triggerValue)
			next = p.phase;
		else
			break;
	}
	if (next == _phase) return;

	_phase = next;
	_pendingEnterSkillId = phases[next - 1].enterSkillId;
	_repeatLeft = 0;   // 앞 단계의 반복은 버린다
	LOG_DEBUG("Monster", "보스 단계 monster={} phase={} hp={}/{}", GetId(), _phase, _statInfo.GetHp(), _statInfo.GetMaxHp());
	BroadcastPhase();
}

void Monster::BroadcastPhase()
{
	const std::vector<MonsterPhaseData>& phases = DataManager::GetMonsterPhases(_objectInfo.template_id());
	if (_phase < 1 || _phase > static_cast<int>(phases.size())) return;
	if (auto room = GetCurrentRoom())
		room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), PacketSerializer::MAKE_SC_BOSS_PHASE(GetId(), _phase, phases[_phase - 1].id));
}

void Monster::CancelPattern()
{
	if (auto room = GetCurrentRoom())
		room->GetCombat().CancelTelegraphs(static_pointer_cast<Monster>(shared_from_this()));
	_repeatLeft = 0;
	_pendingEnterSkillId = 0;
	_forcedRowId = 0;
}

void Monster::ResetPattern()
{
	// 보스 = 단계 표(MonsterPhaseTable)에 행이 있는 몬스터. 일반 몬스터(1006 등)는 행 쿨타임을 복귀 뒤에도 이어 간다(GP2 동작 그대로)
	if (DataManager::GetMonsterPhases(_objectInfo.template_id()).empty()) return;
	CancelPattern();   // 복귀 중에 걸린 것(개발 명령으로 낮춘 HP의 진입 스킬 등)도 버린다
	_patternCooldowns.clear();
	if (_phase != 1)
	{
		_phase = 1;
		BroadcastPhase();
	}
}

void Monster::FinishDash(float x, float y, float z, float yaw)
{
	auto room = GetCurrentRoom();
	if (room == nullptr || _statInfo.IsDead()) return;

	StopMove();
	Protocol::PositionInfo pos = _objectInfo.position();
	pos.set_x(x);
	pos.set_y(y);
	pos.set_z(z);
	pos.set_yaw(yaw);
	pos.set_state(Protocol::MOVE_STATE_IDLE);
	SetPosition(pos);
	room->NpcMove(std::static_pointer_cast<Monster>(shared_from_this()));
	room->QueueMove(static_pointer_cast<Character>(shared_from_this()));
}

void Monster::DevSetHpPct(int pct)
{
	if (_statInfo.IsDead()) return;
	const int want = std::max(1, static_cast<int>(static_cast<long long>(_statInfo.GetMaxHp()) * pct / 100));
	const int hp = _statInfo.GetHp();
	if (want < hp) _statInfo.OnDamaged(hp - want);
	else if (want > hp) _statInfo.OnHealed(want - hp);
	if (auto room = GetCurrentRoom())
		room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), PacketSerializer::MAKE_SC_CHANGE_HP(GetId(), _statInfo.GetHp()));
	CheckPhase();
}

bool Monster::TryRetreat(const std::shared_ptr<Player>& target, float dist)
{
	if (_keepRange <= 0.f || dist >= _keepRange || !_attackedSinceRetreat) return false;
	auto room = GetCurrentRoom();
	if (room == nullptr || room->GetNavManager() == nullptr) return false;

	// 한 번 물러나면 다음 공격 전까지는 다시 물러나지 않는다(쫓아오는 근접 플레이어를 끝없이 피하지 않게)
	_attackedSinceRetreat = false;

	// 대상 반대쪽, 대상에서 (유지 거리 + 공격 거리) / 2 떨어진 지점
	float dirX = _objectInfo.position().x() - target->GetPosition().x();
	float dirY = _objectInfo.position().y() - target->GetPosition().y();
	const float len = sqrtf(dirX * dirX + dirY * dirY);
	if (len < 1.f)
	{
		const float yawRad = XMConvertToRadians(_objectInfo.position().yaw());
		dirX = -cosf(yawRad);
		dirY = -sinf(yawRad);
	}
	else
	{
		dirX /= len;
		dirY /= len;
	}
	const float want = (_keepRange + _attackRange) * 0.5f;
	Protocol::PositionInfo dest = _objectInfo.position();
	dest.set_x(target->GetPosition().x() + dirX * want);
	dest.set_y(target->GetPosition().y() + dirY * want);
	if (DistSqFromHome(dest.x(), dest.y()) > _leashRange * _leashRange) return false;
	// 벽 뒤로 물러나면 공격하지 못하고 다시 나와야 한다
	if (!room->GetNavManager()->AdjustPositionToNavMesh(dest) || room->GetCombat().IsWallBetween(target->GetPosition(), dest)) return false;

	std::vector<Protocol::PositionInfo> newPath;
	if (!room->GetNavManager()->FindPath(GetPosition(), dest, newPath) || newPath.empty()) return false;
	SetPath(newPath);
	return true;
}

void Monster::CheckLeash()
{
	if (_monsterState != MonsterState::Trace && _monsterState != MonsterState::Attack) return;
	if (DistSqToHome() > _leashRange * _leashRange || IsInSafeZone())
		ChangeState(MonsterState::Return);
}

std::shared_ptr<Player> Monster::PickTarget()
{
	auto room = GetCurrentRoom();
	if (room == nullptr) return nullptr;
	const WorldData* world = room->GetWorldData();
	const long long switchPct = world ? world->aggroSwitchPct : 110;

	shared_ptr<Player> current = _targetPlayer.lock();
	const bool currentOk = IsTargetable(current);
	const long long currentAggro = currentOk ? (_aggro.count(current->GetId()) ? _aggro[current->GetId()] : 0) : 0;

	// 지금 대상이 아닌 사람 중 어그로가 가장 높은, 대상으로 삼을 수 있는 플레이어
	shared_ptr<Player> best;
	long long bestAggro = 0;
	for (const auto& [playerId, aggro] : _aggro)
	{
		if (aggro <= 0 || aggro <= bestAggro || (current && playerId == current->GetId())) continue;
		auto obj = room->GetGameObject(playerId);
		if (obj == nullptr || obj->GetType() != Protocol::ObjectType::OBJECT_TYPE_PLAYER) continue;
		shared_ptr<Player> player = static_pointer_cast<Player>(obj);
		if (!IsTargetable(player)) continue;
		best = player;
		bestAggro = aggro;
	}

	if (!currentOk)
	{
		_targetPlayer = best;   // 없으면 비운다
		return best;
	}
	if (best && bestAggro * 100 >= currentAggro * switchPct)
	{
		LOG_DEBUG("Monster", "어그로 교체 monster={} {}({}) -> {}({})", GetId(), current->GetId(), currentAggro, best->GetId(), bestAggro);
		_targetPlayer = best;
		return best;
	}
	return current;
}

bool Monster::HasLivePlayerInView() const
{
	auto room = GetCurrentRoom();
	if (room == nullptr) return false;
	for (int objectId : _viewList)
	{
		auto obj = room->GetGameObject(objectId);
		if (obj && obj->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER && !static_pointer_cast<Player>(obj)->GetStat().IsDead())
			return true;
	}
	return false;
}

void Monster::UpdateHit()
{
	if (IsHit()) return;

	// 쫓을 대상 없이 맞은 경우(공격자가 사라짐)만 여기로 온다. 경직이 끝나면 배회로 돌아간다(NONE에 두면 다시 깨어날 때까지 멈춘다).
	ChangeState(MonsterState::Patrol);
}

void Monster::UpdateReturn()
{
	auto room = GetCurrentRoom();
	if (room == nullptr) return;

	// 도착 판정은 수평 거리(홈은 내비메시 위로 보정된 자리라 경로 끝과 거의 같다)
	if (!_hasHome || DistSqToHome() <= 100.f * 100.f)
	{
		ArriveHome();
		return;
	}

	// 제한 시간 안에 닿지 못했다(경로가 끊겼거나 부분 경로만 나옴): 홈으로 옮긴다.
	if (_returnTimer.IsReady())
	{
		StopMove();
		Protocol::PositionInfo home = _homePos;
		home.set_state(Protocol::MOVE_STATE_IDLE);
		SetPosition(home);
		room->NpcMove(std::static_pointer_cast<Monster>(shared_from_this()));
		room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), PacketSerializer::MAKE_SC_MOVE_OBJECT(shared_from_this()));
		LOG_DEBUG("Monster", "몬스터 {} 가 제한 시간 안에 홈에 닿지 못해 홈으로 옮겼습니다", GetId());
		ArriveHome();
		return;
	}

	if (!_hasPath && _pathSearchTimer.IsReady() && room->GetNavManager())
	{
		std::vector<Protocol::PositionInfo> newPath;
		if (room->GetNavManager()->FindPath(GetPosition(), _homePos, newPath))
		{
			SetPath(newPath);
			_pathSearchTimer.Reset(1000);
		}
		else
		{
			_pathSearchTimer.Reset(500);
		}
	}
}

void Monster::ArriveHome()
{
	// ReturnMode 1: 복귀를 마치면 HP를 가득 채운다. 피해·아이템이 아닌 HP 변화라 SC_CHANGE_HP로 알린다.
	if (_returnMode == MONSTER_RETURN_EVADE && !_statInfo.IsDead() && _statInfo.GetHp() < _statInfo.GetMaxHp())
	{
		_statInfo.OnHealed(_statInfo.GetMaxHp());
		if (auto room = GetCurrentRoom())
			room->BroadcastAOI(static_pointer_cast<Character>(shared_from_this()), PacketSerializer::MAKE_SC_CHANGE_HP(GetId(), _statInfo.GetHp()));
	}
	// 보스 단계는 HP가 가득 찼을 때만 처음으로(ReturnMode 0이면 HP·단계 모두 그대로)
	if (!_statInfo.IsDead() && _statInfo.GetHp() >= _statInfo.GetMaxHp()) ResetPattern();
	ChangeState(MonsterState::Patrol);
}

void Monster::SetPath(const std::vector<Protocol::PositionInfo>& path)
{
	_path = path;
	_pathIndex = 0;
	if (_path.empty()) {
		StopMove();
	}
	else {
		_hasPath = true;
		_objectInfo.mutable_position()->set_state(Protocol::MOVE_STATE_RUN);
	}
}

void Monster::StopMove()
{
	if (_objectInfo.position().state() == Protocol::MoveState::MOVE_STATE_IDLE) return;

	_hasPath = false;
	MovableObject::StopMove();

	auto room = GetCurrentRoom();
	if (room != nullptr)
		room->QueueMove(static_pointer_cast<Character>(shared_from_this()));   // 이동 묶음(P2, D-307)
}

void Monster::WakeUpByPlayer(std::shared_ptr<Player> player)
{
	if (_statInfo.IsDead()) return;

	if (!_wakeUp)
	{
		_wakeUp = true;
		ChangeState(MonsterState::Patrol); // 깨어나면 패트롤(색적) 상태로 돌입
	}
}

void Monster::SleepIfNoPlayer()
{
	if (_statInfo.IsDead()) return;

	// _viewList에는 플레이어만 들어 있다. 살아 있는 사람이 없으면(시체만 보여도) 잠든다
	if (HasLivePlayerInView()) return;

	// 싸우던 몬스터는 홈에 닿아야 HP·보스 단계가 처음으로 돌아간다(ArriveHome). 여기서 바로 잠들면 깎인 채 남는다
	if (_monsterState == MonsterState::Return) return;
	if (_monsterState == MonsterState::Trace || _monsterState == MonsterState::Attack || _monsterState == MonsterState::Hit)
	{
		ChangeState(MonsterState::Return);
		return;
	}

	_wakeUp = false;
	_targetPlayer.reset();
	_aggro.clear();
	_called = false;
	CancelPattern();
	ChangeState(MonsterState::None);
}

void Monster::FollowPath(float deltaTime)
{
	if (!_hasPath || _pathIndex >= _path.size()) return;

	const Protocol::PositionInfo& pos = _objectInfo.position();

	while (_pathIndex < _path.size())
	{
		Protocol::PositionInfo& targetPos = _path[_pathIndex];

		XMVECTOR vCurr = XMVectorSet(pos.x(), pos.y(), pos.z(), 0.0f);
		XMVECTOR vDest = XMVectorSet(targetPos.x(), targetPos.y(), targetPos.z(), 0.0f);
		float dist = XMVectorGetX(XMVector3Length(XMVectorSubtract(vDest, vCurr)));

		if (dist < 50.0f)
		{
			_pathIndex++;
		}
		else
		{
			XMFLOAT3 desPos = { targetPos.x(), targetPos.y(), targetPos.z()};

			if (Move(desPos))
			{
				auto room = GetCurrentRoom();
				if (room != nullptr)
					room->QueueMove(static_pointer_cast<Character>(shared_from_this()));   // 이동 묶음(P2, D-307)
			}
			return;
		}
	}
	StopMove();
}
