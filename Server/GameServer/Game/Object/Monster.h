#pragma once
#include "pch.h"
#include "Game/Object/Character.h"

class Player;

enum class MonsterState
{
	None,
	Patrol,
	Trace,
	Attack,
	Hit,
	Return   // 추격을 끊고 홈(스폰된 자리)으로 돌아가는 중 (L3, D-193)
};
ostream& operator<<(ostream& os, MonsterState state);
class Monster : public Character
{
public:
	// templateId = MonsterTable ID(스폰 마커의 monsterTemplateId). 스탯·스킬을 그 행에서 읽는다.
	explicit Monster(int templateId);
	virtual ~Monster();

	friend ostream& operator<<(ostream& os, MonsterState state)
	{
		switch (state)
		{
		case MonsterState::None:   return os << "NONE";
		case MonsterState::Patrol: return os << "PATROL";
		case MonsterState::Trace:  return os << "TRACE";
		case MonsterState::Attack: return os << "ATTACK";
		case MonsterState::Hit:    return os << "HIT";
		case MonsterState::Return: return os << "RETURN";
		default: return os << "UNKNOWN";
		}
	}

public:
	virtual void Update(float deltaTime) override;
	virtual void StopMove() override;
	virtual void OnDead(std::shared_ptr<Character> attacker) override;
	virtual float GetBodyRadius() const override { return _bodyRadius; }
	virtual void OnDamaged(int damage, int attackerId, std::shared_ptr<Character> attacker, int skillId) override;



public:
	
	void WakeUpByPlayer(std::shared_ptr<Player> player);
	// 시야에 살아 있는 플레이어가 없으면 잠든다(시체만 보여도 잠듦). 싸우던 중이면 홈으로 복귀한 뒤 잠든다
	void SleepIfNoPlayer();

	// 무리 호출(D-334): 같은 스폰 지점의 다른 몬스터가 부른다. 살아 있고 대상이 없고 복귀 중이 아니며 target을 대상으로 삼을 수 있을 때만 응한다.
	// 응하면 그 대상을 쫓고, 불려 온 몬스터는 복귀할 때까지 다시 부르지 않는다.
	bool AnswerCall(const std::shared_ptr<Player>& target);

	// FSM
	void UpdateAI();
	void ChangeState(MonsterState newState);
	// ObjectInfo.target_id를 지금 대상에 맞추고 바뀌었으면 SC_MOVE로 알린다(FP1, D-286 — 클라이언트 HP바 숨김용)
	void SyncTargetId();

	void UpdateNone();
	void UpdatePatrol();
	void UpdateTrace();
	void UpdateAttack();
	void UpdateHit();
	void UpdateReturn();

	void SetPath(const std::vector<Protocol::PositionInfo>& path);

	// 이 몬스터를 만든 스폰 마커(GameMap::GetMonsterSpawns 인덱스). 리스폰 시 같은 마커에서 같은 종류로 다시 만든다.
	int GetSpawnIndex() const { return _spawnIndex; }
	// respawnMs = SpawnTable.RespawnSec(ms). 0이면 MonsterTable.RespawnSec 을 쓴다.
	int GetRespawnMs() const { return _respawnMs; }
	void SetSpawnInfo(int index, int respawnMs) { _spawnIndex = index; _respawnMs = respawnMs; }
	// 던전의 우두머리(DG3c): 죽으면 RoomTransfer::OnBossDead
	void SetBoss(bool boss) { _isBoss = boss; }

	// 홈 = 실제로 스폰된 자리(Room::SpawnMonster가 넣는다). 배회의 중심이고 추격 제한(LeashRangeCm)의 기준이다.
	void SetHome(const Protocol::PositionInfo& pos) { _homePos = pos; _hasHome = true; }

	// 보스 전투(D-338) — RoomCombat이 경고 패턴을 만들고 판정할 때 부른다
	bool IsReturning() const { return _monsterState == MonsterState::Return; }
	// 지금 시전하는 원 패턴의 지점들(MonsterSkillTable.Aim으로 고름 — 시전 호출 동안만 채워짐)
	const std::vector<std::pair<float, float>>& GetPatternPoints() const { return _patternPoints; }
	// 돌진 판정 뒤 끝점으로 옮긴다(끝점·높이는 시전 때 RoomCombat::BuildTelegraph가 내비메시로 정함)
	void FinishDash(float x, float y, float z, float yaw);
	// 리셋 세대: 복귀·잠듦으로 패턴을 끊을 때마다 1 오른다. 시전 때 값과 판정 때 값이 다르면 그 경고는 취소
	int GetPatternEpoch() const { return _patternEpoch; }
	// 시험용(CS_DEV_MONSTER): 이 몬스터의 MonsterSkillTable 행인가 / HP를 최대치의 pct%로(단계 전환 검사 포함) / 다음 판단 때 그 행을 거리·쿨타임과 상관없이 씀
	bool HasPatternRow(int rowId) const;
	void DevSetHpPct(int pct);
	void DevForcePattern(int rowId) { _forcedRowId = rowId; }

private:
	// A* 경로를 따라 걷는 물리 시뮬레이션
	void FollowPath(float deltaTime);

	// 피격 경직 중인가(HitStunMs 동안 공격하지 않는다). 몬스터만 있고 플레이어는 맞아도 시전이 막히지 않는다
	bool IsHit() const { return !_hitTimer.IsReady(); }

	// 홈까지의 수평 거리 제곱. 홈이 없으면 0
	float DistSqToHome() const;
	// 홈에서 (x, y)까지의 수평 거리 제곱. 홈이 없으면 0
	float DistSqFromHome(float x, float y) const;
	// 지금 대상으로 삼을 수 있는가: 살아 있고, 내 시야에 있고(방을 나갔거나 멀어지면 빠진다), 안전 구역 밖
	bool IsTargetable(const std::shared_ptr<Player>& player) const;
	// 내가 안전 구역 안에 들어와 있는가
	bool IsInSafeZone() const;
	// 홈에 도착했을 때: ReturnMode 1이면 HP를 가득 채워 알리고, 배회로 돌아간다.
	void ArriveHome();
	// 시야 목록에 살아 있는 플레이어가 있는가
	bool HasLivePlayerInView() const;
	// 방 틱마다(판단 주기와 따로, D-335): 추격·공격 중 홈에서 추격 제한을 넘었거나 안전 구역에 닿았으면 복귀한다
	void CheckLeash();
	// 어그로로 대상을 고른다(D-335): 지금 대상을 다른 플레이어의 누적 피해가 AggroSwitchPct% 이상 넘으면 바꾸고,
	// 지금 대상을 잃었으면 남은 어그로 중 최고(대상으로 삼을 수 있는 사람)로 넘어간다. 아무도 없으면 nullptr
	std::shared_ptr<Player> PickTarget();
	// 무리 호출(D-334): CallRadiusCm > 0이고 내가 불려 온 몬스터가 아니면 같은 스폰 지점·반경 안의 몬스터를 부른다
	void CallPack(const std::shared_ptr<Player>& target);
	// 패턴 스킬(MonsterSkillTable, D-336): 단계·거리·행 쿨타임이 맞는 행을 가중치로 하나 골라 시전한다. 시전했으면 true
	bool TryPatternSkill(const std::shared_ptr<Player>& target, float dist);
	// 대상과의 사이를 벽이 막는가. 막혔으면 기본 공격과 경고 없는 패턴을 쓰지 않고 다가간다
	bool IsWallBetween(const std::shared_ptr<Player>& target) const;
	// 원거리 후퇴(D-334): 대상이 KeepRangeCm보다 가까우면 반대쪽으로 길을 찾아 물러난다. 한 번 물러나면 다음 공격 전까지는 다시 물러나지 않는다.
	// 물러날 자리가 추격 제한 밖이거나 대상에게서 벽에 가려지거나 길이 없으면 false(그 자리에서 공격)
	bool TryRetreat(const std::shared_ptr<Player>& target, float dist);
	// 대상 쪽으로 돌아서 slot의 스킬을 시전한다(aim 지점 = 대상 위치). 받아들여졌으면 true
	bool CastAtTarget(int slot, const std::shared_ptr<Player>& target);
	// 패턴 행 하나를 시전한다: 원 지점을 고르고(BuildPatternPoints) 시전, 받아들여지면 행 쿨타임·반복을 건다(반복 시전이면 쿨타임은 그대로). 시전했으면 true
	bool CastPatternRow(const MonsterSkillData& row, const std::shared_ptr<Player>& target, bool isRepeat);
	// 원 패턴의 지점(Aim): Target = 대상 발밑, Self = 내 자리, Spread = 대상 + 시야 안 대상 가능 플레이어(가까운 순)로 targetCount개, 모자라면 대상 둘레
	void BuildPatternPoints(const MonsterSkillData& row, const std::shared_ptr<Player>& target);
	const MonsterSkillData* FindPatternRow(int rowId) const;
	// 보스 단계(MonsterPhaseTable): HP가 다음 단계 기준 아래면 올리고 알린다(여러 단계를 한 번에 넘을 수 있음). 진입 스킬은 다음 판단 때 먼저 쓴다
	void CheckPhase();
	void BroadcastPhase();
	// 복귀를 시작하거나 잠들 때: 진행 중인 경고(세대 +1)·반복·대기 중인 진입 스킬·강제 행을 버린다. 단계·HP는 그대로
	void CancelPattern();
	// 홈에 닿아 HP가 가득 찼을 때(보스만 — 단계 행이 있는 몬스터): 1단계(바뀌었으면 알림)·행 쿨타임을 처음으로 (D-338 리셋).
	// 단계는 HP와 함께 돌아가야 한다(HP가 그대로인데 1단계로 돌리면 다음 피해에 다시 2단계로 오름)
	void ResetPattern();


private:
	MonsterState _monsterState = MonsterState::None;
	bool _wakeUp = false;

	std::weak_ptr<Player> _targetPlayer;
	// 어그로(D-335): 플레이어 id → 받은 피해 누적. 복귀·잠들면 비운다
	std::unordered_map<int, long long> _aggro;
	bool _called = false;                 // 무리 호출로 불려 왔다(복귀할 때까지 다시 부르지 않음)
	bool _attackedSinceRetreat = true;    // 마지막 후퇴 뒤 한 번이라도 공격했다
	int _phase = 1;                       // 보스 단계(MonsterPhaseTable, 1부터). 단계 행이 없는 몬스터는 계속 1
	int _patternSkillId = 0;              // 시전 중인 패턴 스킬(GetSlotSkill(1)이 돌려준다 — 시전 호출 동안만)
	std::vector<std::pair<float, float>> _patternPoints;   // 시전 중인 원 패턴의 지점(시전 호출 동안만)
	std::unordered_map<int, Cooldown> _patternCooldowns;   // key = MonsterSkillTable 행 번호
	int _repeatRowId = 0;                 // 반복 중인 행(Repeat > 1)
	int _repeatLeft = 0;                  // 남은 반복 횟수
	Cooldown _repeatTimer;                // 다음 반복 시각 = 앞 시전의 행동 잠금이 끝난 뒤 RepeatGapMs
	int _pendingEnterSkillId = 0;         // 단계 진입 스킬(다음 판단 때 먼저 씀)
	int _forcedRowId = 0;                 // 시험용 강제 행(CS_DEV_MONSTER)
	int _patternEpoch = 0;                // 리셋 세대(GetPatternEpoch)

private:
	Cooldown _hitTimer;               // 피격 경직
	Cooldown _aiDecisionTimer;
	Cooldown _patrolTimer;
	Cooldown _pathSearchTimer;

	std::vector<Protocol::PositionInfo> _path;
	int _pathIndex = 0;
	bool _hasPath = false;
	Protocol::PositionInfo _lastTargetPos;

	int _spawnIndex = -1;
	int _respawnMs = 0;
	bool _isBoss = false;

	Protocol::PositionInfo _homePos;
	bool _hasHome = false;
	Cooldown _returnTimer;            // 이 시간 안에 홈에 닿지 못하면 홈으로 옮긴다(경로 실패 대비)

	// MonsterTable 행동 값 (L3, D-193)
	float _wanderRadius = 500.f;      // WanderRadiusCm: 홈 중심 배회 반경
	float _aggroRange = 0.f;          // AggroRangeCm: 0 = 비선공
	float _leashRange = 2500.f;       // LeashRangeCm: 홈에서 이만큼 멀어지면 추격을 끊는다
	int _returnMode = 0;              // ReturnMode: MONSTER_RETURN_WALK / MONSTER_RETURN_EVADE
	int _hitStunMs = 0;               // HitStunMs
	float _bodyRadius = 0.f;          // BodyRadiusCm
	float _attackRange = 0.f;         // 기본 공격이 닿는 거리(GetSkillReachCm — 판정 종류별, D-334)
	float _callRadius = 0.f;          // CallRadiusCm: 무리 호출 반경(0 = 부르지 않음)
	float _keepRange = 0.f;           // KeepRangeCm: 원거리형이 유지하려는 최소 거리(0 = 근접형)
	int _skillId = 0;          // 기본 공격 = MonsterTable.SkillId

protected:
	// 슬롯 0 = 기본 공격, 슬롯 1 = 지금 시전하는 패턴 스킬(TryPatternSkill이 시전 호출 동안만 정함 — D-336)
	virtual const SkillData* GetSlotSkill(int slot) const override
	{
		if (slot == 0) return DataManager::GetSkillData(_skillId);
		if (slot == 1 && _patternSkillId != 0) return DataManager::GetSkillData(_patternSkillId);
		return nullptr;
	}
};

