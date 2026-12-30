#pragma once
#include "pch.h"

class Room;

// 몬스터 경고 패턴 하나(보스 전투, D-338): 시전 순간 정해 SC_MONSTER_ATTACK의 경고 칸에 싣고, 경고가 끝나면 RoomCombat::ExecuteTelegraphHit가 이 값으로 한 번 판정한다
struct MonsterTelegraph
{
	int telegraphMs = 0;
	Protocol::TelegraphShape shape = Protocol::TELEGRAPH_SHAPE_NONE;
	float radius = 0.f;                       // 원 반지름
	float width = 0.f;                        // 돌진 직사각형 폭
	vector<pair<float, float>> points;        // 원 중심들(x, y)
	float startX = 0.f, startY = 0.f;         // 돌진 시작 = 시전자 위치
	float endX = 0.f, endY = 0.f, endZ = 0.f; // 돌진 끝(벽 앞에서 몸 반경만큼 띄운 곳, 높이는 내비메시) — 시전 때 한 번 정해 경고·판정·이동이 함께 쓴다
	float yaw = 0.f;                          // 돌진 방향
	int dashMs = 0;                           // 판정 뒤 돌진 이동 시간(SkillTable.DurationMs — 클라이언트 연출)
};

// 전투: 스킬 시전·판정 예약·지연 피해, 지면 장판, 관통 투사체, 스킬 조준. 판정 도형은 CombatProcessor.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomCombat
{
public:
	explicit RoomCombat(Room& room) : _room(room) {}

	// 스킬 조준 켜기/끄기(MC4.2d-1, DECISIONS 2026-11-09). 켜기 성공 = AOI 전체(본인 포함) 방송, 거부 = 본인에게만 false + seq,
	// 끄기 = 조준 중일 때만 해제하고 본인 제외 방송(본인 클라이언트는 이미 껐다).
	void PlayerSkillAim(shared_ptr<Player> player, int slot, bool active, uint32_t seq, long long playerMs);
	// 슬롯(0 = 기본 공격)의 스킬을 시전한다. 사거리/대상/방향은 서버가 검증·보정하며, 실패하면 아무 일도 일어나지 않는다.
	// seq: 플레이어가 보낸 CS_ATTACK.seq(몬스터는 0). SC_PLAYER_ATTACK·SC_ATTACK_RESULT에 그대로 싣는다 (CP1, D-211)
	// playerMs = 플레이어가 시전을 보낸 시각(플레이어 시각 — 조준 정산과 이동 잠금에만 쓴다. 쿨타임·판정은 서버 시각). 몬스터는 0
	void CastSkill(shared_ptr<Character> caster, int slot, int targetId, float aimYaw, float aimX, float aimY, uint32_t seq, long long playerMs);
	// 검증을 마친 시전을 확정한다: 행동 잠금·쿨타임 시작, 시전 방송(플레이어 SC_PLAYER_ATTACK / 몬스터 SC_MONSTER_ATTACK, D-337), 판정 예약.
	// yaw·ax·ay는 서버가 확정한 값이어야 한다. carry는 FindCastableSkill 결과(CastCheck)의 허용 오차로 일찍 받은 시간(몬스터는 0).
	void CommitCast(shared_ptr<Character> caster, const SkillData& skill, long long actionCarryMs, long long cooldownCarryMs, int targetId, float yaw, float ax, float ay, uint32_t seq, long long playerMs);
	// damage: 시전 순간에 확정한 피해(BaseDamage + 시전자 공격력)
	void ExecuteSkillHit(int attackerId, int skillId, int targetId, float aimYaw, float aimX, float aimY, int damage);
	// 두 자리 사이를 벽이 막는가(NavmeshManager::HasClearLine)
	bool IsWallBetween(const Protocol::PositionInfo& a, const Protocol::PositionInfo& b) const;
	void ApplyDelayedDamage(int targetId, int attackerId, int damage, int skillId);
	// 경고 패턴 판정(보스 전투): 경고가 끝나는 순간 원·직사각형 안의 플레이어를 한 번씩 때리고, 돌진이면 시전자를 끝점으로 옮긴다.
	// 시전자가 없어졌거나 죽었으면 판정하지 않는다
	void ExecuteTelegraphHit(int telegraphId);
	// 이 몬스터의 아직 판정하지 않은 경고 패턴을 버리고 화면의 경고도 지우게 알린다(복귀·잠듦)
	void CancelTelegraphs(const shared_ptr<Monster>& monster);

	// 시험용 몬스터 조작(CS_DEV_MONSTER, [Debug] DevCommands=true일 때만): HP%(단계 전환 검사 포함)·다음 패턴 행. 거부는 SC_ITEM_RESULT(request = CS_DEV_MONSTER)
	void DevMonster(shared_ptr<Player> player, int monsterId, int hpPct, int nextPatternRow);

	// 지면 장판 (HitShape::Zone)
	void CreateZone(shared_ptr<Character> attacker, const SkillData& skill, float x, float y, int damage);
	// 느린 관통 투사체 (HitShape::Pierce, SK2 D-278): 시전자 위치에서 yaw 방향으로 날아가며 RoomCombat::UpdateProjectiles가 판정한다
	void CreatePierceProjectile(shared_ptr<Character> attacker, const Protocol::PositionInfo& start, const SkillData& skill, float yawDeg, int damage);
	void UpdateZones();
	// AimMaxMs가 지난 조준을 해제한다(Update마다). 본인에게는 seq를 실어, 다른 사람에게는 seq 없이 보낸다.
	void UpdateAims(long long nowMs);

	// Room::Close: 장판·투사체를 버린다
	void Clear() { _zones.clear(); _projectiles.clear(); _telegraphs.clear(); }

private:
	Room& _room;
	// 관통 투사체가 벽·지형(내비메시)에 막혀 멈추는 거리(최대 skill.range). SC_PLAYER_ATTACK·SC_MONSTER_ATTACK의 aim 지점(끝점)에도 쓴다(FP1)
	float ComputePierceRange(const Protocol::PositionInfo& start, float yawDeg, const SkillData& skill);
	// 몬스터 경고 패턴의 모양을 정한다: 원은 시전자(Monster::GetPatternPoints)가 고른 지점들(없으면 aim 지점), 돌진은 yaw 방향 Range를 벽 앞에서 자른 끝점
	MonsterTelegraph BuildTelegraph(const shared_ptr<Character>& caster, const SkillData& skill, float yaw, float ax, float ay);
	// 장판 가운데의 바닥. 가운데가 걷는 영역 밖(바위 위 등)이면 시전자 쪽으로 당겨 처음 만나는 바닥
	std::optional<Protocol::PositionInfo> FindZoneFloor(const Protocol::PositionInfo& casterPos, float x, float y) const;
	struct PendingTelegraph
	{
		int attackerId = 0;
		int skillId = 0;
		int damage = 0;
		MonsterTelegraph telegraph;
	};
	unordered_map<int, PendingTelegraph> _telegraphs;   // key = 판정 예약 번호(ExecuteTelegraphHit·CancelTelegraphs가 지운다)
	int _nextTelegraphId = 0;
	// 투사체 판정 예약 작업(ReserveJob)과 그 본문 — 부품 안에서만 부른다
	void ProjectileTick();
	void UpdateProjectiles();
	struct SkillZone
	{
		int attackerId = 0;
		int skillId = 0;                // SC_DAMAGE.skill_id(피격 이펙트, D-359)
		float x = 0.f, y = 0.f;
		std::optional<Protocol::PositionInfo> wallCheckPos;   // 대상과의 사이에 벽이 있는지 볼 바닥(FindZoneFloor). 없으면 벽을 보지 않는다
		float radius = 0.f;
		int damage = 0;
		int tickMs = 1000;
		chrono::steady_clock::time_point endTime;
		unordered_map<int, chrono::steady_clock::time_point> nextHit;   // 대상별 다음 피해 가능 시각
	};
	vector<SkillZone> _zones;
	struct SkillProjectile
	{
		int attackerId = 0;
		int skillId = 0;                // SC_DAMAGE.skill_id(피격 이펙트, D-359)
		float ox = 0.f, oy = 0.f;       // 출발점
		float dirX = 1.f, dirY = 0.f;   // 진행 방향(단위 벡터)
		float speed = 0.f;              // cm/s
		float maxDist = 0.f;            // 사거리(벽에 막히면 벽까지)
		float traveled = 0.f;           // 지금까지 간 거리
		float halfWidth = 0.f;          // 판정 폭의 절반
		int damage = 0;
		chrono::steady_clock::time_point lastTime;
		unordered_set<int> hitIds;      // 이미 맞은 대상(한 번씩만)
		int maxHits = 0;                // 이만큼 맞히면 멈춘다(SkillTable.MaxTargets, 0 = 관통 — D-334)
	};
	vector<SkillProjectile> _projectiles;
	// 투사체 판정 주기(방 틱 100ms와 따로, FP1 D-288). 투사체가 있을 때만 ProjectileTick이 자기를 다시 예약한다
	static constexpr DWORD PROJECTILE_TICK_MS = 33;
	bool _projectileTickPending = false;
};
