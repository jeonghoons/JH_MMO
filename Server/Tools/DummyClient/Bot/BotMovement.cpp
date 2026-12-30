// 이동·포털 도우미(옛 BotEngine.cpp에서 옮김, CC4b) — 서버 이동 검증에 맞춘 걸음, 길찾기 경로, Room 이동 포털 고르기
#include "Bot/BotInternal.h"

namespace BotDetail
{
// 서버의 속도 검증(MovementTable 허용치)에 걸리지 않도록, 마지막 이동 이후 경과 시간만큼만 움직인다(최대 1초 분량, 여유 10%).
float MaxStep(const Bot& b, long long now)
{
	// 이동 잠금(A5.2) 동안 서버는 이동 예산을 쌓지 않으므로 잠금이 끝난 시각부터 잰다
	const long long since = max(b.lastMoveSentUs, b.moveLockUntilUs);
	const double elapsedSec = max(0.0, min(1.0, (now - since) / 1e6));
	// 조준 중에는 서버가 AimMoveSpeedMul(활 0.4)을 곱하므로 그만큼만 움직인다
	const double aimMul = b.aiming ? 0.4 : 1.0;
	return static_cast<float>(b.moveSpeed * 0.9 * aimMul * elapsedSec);
}

void SendMove(Bot& b, long long now, float nx, float ny, float yaw, Protocol::MoveState state)
{
	// 공격 중 이동 잠금(A5.2, D-299): 실제 클라이언트처럼 휘두르는 동안은 움직이지 않는다(서버가 "acting"으로 거부·보정하는 이동을 만들지 않게)
	if (now < b.moveLockUntilUs && !GConfig.chaos)
	{
		GStat.moveHeldByLock.fetch_add(1);
		return;
	}
	Protocol::CS_MOVE_PACKET mv;
	Protocol::PositionInfo* p = mv.mutable_pos_info();
	// 높이는 새 위치의 바닥 기준(A5.1): 실제 클라이언트처럼 딛고 선 높이를 보낸다. 서버는 받은 z를 저장하고 다음 이동의 시작점을 그 위아래 3m에서 찾으므로,
	// 처음 z를 계속 보내면 언덕·내리막에서 이동이 모두 거부된다. 메시가 없거나 바닥을 못 찾으면 지금 z
	// z는 실제 클라이언트처럼 캐릭터 중심 높이(바닥 + 캡슐 반높이 96cm — BP_Player CapsuleHalfHeight, `MovementTable.ServerStandUpCm`과 같은 값. 봇은 그 표를 읽지 않으므로 바꾸면 함께).
	// 바닥 그대로 보내면 다른 클라이언트 화면에서 땅에 묻힌다
	constexpr float STAND_UP_CM = 96.f;
	float nz = b.z, ground = 0.f;
	if (BotNav::SnapZ(b.levelName, nx, ny, b.z, ground)) nz = ground + STAND_UP_CM;
	p->set_x(nx); p->set_y(ny); p->set_z(nz); p->set_yaw(yaw);
	p->set_state(state);
	// 실제 클라이언트처럼 속도를 싣는다(원격 클라이언트의 외삽·걷기 애니메이션이 이 값을 쓴다, MC4.1b). 이동 스탯 이하로 자른다.
	const double elapsedSec = (now - b.lastMoveSentUs) / 1e6;
	if (state == Protocol::MOVE_STATE_RUN && elapsedSec > 0.0 && b.lastMoveSentUs > 0)
	{
		float vx = static_cast<float>((nx - b.x) / elapsedSec), vy = static_cast<float>((ny - b.y) / elapsedSec);
		const float sp = sqrtf(vx * vx + vy * vy);
		if (sp > b.moveSpeed && sp > 0.f) { vx *= b.moveSpeed / sp; vy *= b.moveSpeed / sp; }
		p->set_v_x(vx); p->set_v_y(vy);
	}
	mv.set_correction_seq(b.correctionSeq);
	mv.set_client_time_ms(ClientTimeMs(now));

	// 오류 테스트: 일부 이동을 잘못된 값으로 바꾼다. 서버는 거부하고 보정(SC_MOVE)을 보내야 한다. 내 위치는 바꾸지 않는다.
	if (GConfig.chaos && rand() % 100 < 10)
	{
		switch (rand() % 4)
		{
		case 0: p->set_x(b.x + 5000.f); break;                                       // 순간이동
		case 1: p->set_x(std::numeric_limits<float>::quiet_NaN()); break;             // NaN
		case 2: p->set_y(b.y + 3.f * b.moveSpeed); break;                             // 3배 속도
		default: mv.set_correction_seq(b.correctionSeq + 7); break;                   // 맞지 않는 보정 순번(무시돼야 함)
		}
		SendPacket(b, Protocol::CS_MOVE, mv);
		b.lastMoveSentUs = now;
		return;
	}

	SendPacket(b, Protocol::CS_MOVE, mv);
	b.lastMoveSentUs = now;
	b.x = nx; b.y = ny; b.z = nz;   // 서버가 거부하면 보정 패킷(SC_MOVE_OBJECT)으로 되돌려진다.
}

// (tx, ty)를 향한 한 걸음(최대 stride). 내비메시가 있으면 걷는 영역 위의 길(꺾이는 점)을 따라가고, 없으면 직선(A5.1).
// 목표가 2m 넘게 바뀌었거나 길을 다 걸었으면 길을 다시 찾는다. 목표에 닿을 수 없으면 가장 가까이 갈 수 있는 곳까지 간다.
void StepToward(Bot& b, float tx, float ty, float stride, float& nx, float& ny, float& yaw)
{
	nx = b.x; ny = b.y;
	if (BotNav::Has(b.levelName))
	{
		const float gdx = tx - b.pathGoalX, gdy = ty - b.pathGoalY;
		if (!b.pathValid || b.pathIdx >= b.path.size() || gdx * gdx + gdy * gdy > 200.f * 200.f)
		{
			b.pathValid = BotNav::FindPath(b.levelName, b.x, b.y, b.z, tx, ty, b.path);
			b.pathIdx = 0;
			b.pathGoalX = tx; b.pathGoalY = ty;
			GStat.pathSearch.fetch_add(1);
			if (!b.pathValid) GStat.pathFail.fetch_add(1);
		}
		if (b.pathValid)
		{
			float remain = stride;
			while (remain > 0.f && b.pathIdx < b.path.size())
			{
				const array<float, 3>& wp = b.path[b.pathIdx];
				const float dx = wp[0] - nx, dy = wp[1] - ny;
				const float d = sqrtf(dx * dx + dy * dy);
				if (d > 1.f) yaw = atan2f(dy, dx) * 180.f / 3.14159265f;
				if (d <= remain) { nx = wp[0]; ny = wp[1]; remain -= d; ++b.pathIdx; }
				else { nx += dx / d * remain; ny += dy / d * remain; remain = 0.f; }
			}
			return;
		}
	}
	const float dx = tx - b.x, dy = ty - b.y;
	const float d = sqrtf(dx * dx + dy * dy);
	if (d > 1.f)
	{
		const float s = min(stride, d);
		nx = b.x + dx / d * s; ny = b.y + dy / d * s;
		yaw = atan2f(dy, dx) * 180.f / 3.14159265f;
	}
}

// 무작위 목표를 길이 닿는 곳으로 바꾼다: 길의 끝(닿을 수 있는 가장 가까운 곳)을 목표로 삼아, 막힌 목표 앞에서 제자리걸음하지 않게 한다
// 길을 못 찾으면(목표가 걷는 영역에서 멀리 떨어짐 등) false — 부르는 쪽이 다른 목표를 고른다. 메시가 없으면 늘 true(직선)
bool ClampGoalToPath(Bot& b)
{
	if (!BotNav::Has(b.levelName)) return true;
	b.pathValid = BotNav::FindPath(b.levelName, b.x, b.y, b.z, b.goalX, b.goalY, b.path);
	b.pathIdx = 0;
	GStat.pathSearch.fetch_add(1);
	if (!b.pathValid) { GStat.pathFail.fetch_add(1); return false; }
	b.goalX = b.path.back()[0]; b.goalY = b.path.back()[1];
	b.pathGoalX = b.goalX; b.pathGoalY = b.goalY;
	return true;
}

// ---------------------------------------------------------------- Room 이동 (DG3b)
// 마을 Room의 문 포털은 101~103이고 사냥터 쪽은 201~203이다. 던전 입구(100)·정거장(110)은 다른 레벨로 가므로 봇은 쓰지 않는다.

// 던전 포털 id(임시 던전 레벨, DG3c): 사냥터의 입구 100, 던전 안의 출구 900

// hunt 봇이 찾아갈 몬스터 스폰 목록: 던전 Room 안이면 던전 레벨의 것
const vector<pair<float, float>>& HuntSpawns(const Bot& b)
{
	return b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON) ? GDungeonSpawns : GMonsterSpawns;
}

bool IsTownDoorPortal(float id) { return id >= 101.f && id <= 103.f; }

// 가장 가까운 마을 쪽 포털. 목록에 없으면 nullptr.
const array<float, 3>* NearestTownPortal(const Bot& b)
{
	const array<float, 3>* best = nullptr;
	float bestSq = FLT_MAX;
	for (const array<float, 3>& p : b.portals)
	{
		if (!IsTownDoorPortal(p[2])) continue;
		const float dx = p[0] - b.x, dy = p[1] - b.y;
		if (dx * dx + dy * dy < bestSq) { bestSq = dx * dx + dy * dy; best = &p; }
	}
	return best;
}

// 사냥 봇이 지금 마을 포털로 나가야 하면 그 포털을, 아니면 nullptr.
// 사냥터 Room(inField)과 던전은 아니다. 마을 Room(TOWN)이면 마을 쪽 포털이 목록에 있을 때 그렇다.
// 아직 모르면(로그인 직후) 몬스터가 안 보이고 마을 쪽 포털이 목록에 있을 때만 그렇다 — 사냥터의 포털 목록에는 마을 쪽 포털이 없다.
const array<float, 3>* HuntTownPortal(const Bot& b)
{
	if (!IsHunter(b) || b.inField || WandersTown(b) || OnTownTrip(b)) return nullptr;
	if (b.roomKind == static_cast<int>(Protocol::ROOM_KIND_FIELD) || b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON)) return nullptr;
	if (b.roomKind == static_cast<int>(Protocol::ROOM_KIND_NONE) && !b.monsters.empty()) return nullptr;
	return NearestTownPortal(b);
}

// 지금 마을 Room에 있는가. 로그인 직후(Room 종류를 아직 모름)에는 포털 목록에 마을 쪽 문 포털(101~103)이 있으면 마을이다
bool InTownRoom(const Bot& b)
{
	if (b.roomKind == static_cast<int>(Protocol::ROOM_KIND_TOWN)) return true;
	if (b.roomKind != static_cast<int>(Protocol::ROOM_KIND_NONE)) return false;
	for (const array<float, 3>& p : b.portals)
		if (IsTownDoorPortal(p[2])) return true;
	return false;
}

// --town-wander이고 마을 출신이며 지금 마을에 있으면 마을 안을 걷는다(포털로 나가지 않음). 거래·마을 채팅 봇은 마을에 있으면 늘 마을 안을 걷는다
bool WandersTown(const Bot& b)
{
	return ((GConfig.townWander && b.home == 1) || b.profile == BotProfile::Trade || b.profile == BotProfile::Town) && InTownRoom(b);
}

// 사냥터 쪽 문 포털(201~203 — 마을로 간다)
bool IsFieldDoorPortal(float id) { return id >= 201.f && id <= 203.f; }

// 마을에서 일하는 봇과 마을에 들르는 모험가 봇이 마을로 가야 하면 가장 가까운 사냥터 쪽 문 포털, 아니면 nullptr(마을에 있음·던전·포털 목록을 아직 모름)
const array<float, 3>* TownBoundPortal(const Bot& b)
{
	if ((!IsTownProfile(b) && !OnTownTrip(b)) || InTownRoom(b) || b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON)) return nullptr;
	const array<float, 3>* best = nullptr;
	float bestSq = FLT_MAX;
	for (const array<float, 3>& p : b.portals)
	{
		if (!IsFieldDoorPortal(p[2])) continue;
		const float dx = p[0] - b.x, dy = p[1] - b.y;
		if (dx * dx + dy * dy < bestSq) { bestSq = dx * dx + dy * dy; best = &p; }
	}
	return best;
}

// 지금 걸어가 요청할 문 포털(사냥 봇 = 마을에서 사냥터로, 거래·경매 봇 = 사냥터에서 마을로)
const array<float, 3>* DoorPortalGoal(const Bot& b)
{
	if (const array<float, 3>* p = HuntTownPortal(b)) return p;
	return TownBoundPortal(b);
}

const array<float, 3>* FindPortal(const Bot& b, int id)
{
	for (const array<float, 3>& p : b.portals)
		if (static_cast<int>(p[2]) == id) return &p;
	return nullptr;
}

bool IsNear(const Bot& b, float x, float y, float rangeCm)
{
	const float dx = x - b.x, dy = y - b.y;
	return dx * dx + dy * dy <= rangeCm * rangeCm;
}

bool TravelGoal(const Bot& b, float& x, float& y, float& stopCm)
{
	if (InTownRoom(b))
	{
		const NpcSpot* npc = b.profile == BotProfile::Shop || b.trip == TripStage::Shop ? &GShopSpot : b.trip == TripStage::Quest ? &GQuestSpot : nullptr;
		if (npc == nullptr || !npc->known) return false;
		x = npc->x; y = npc->y; stopCm = NPC_STOP_CM;
		return true;
	}
	if (UsesHuntSpot(b) && !OnTownTrip(b) && b.huntSpot >= 0 && !b.atHuntSpot)
	{
		x = GMonsterSpawns[b.huntSpot].first; y = GMonsterSpawns[b.huntSpot].second; stopCm = 200.f;
		return true;
	}
	if (b.profile != BotProfile::Dungeon || OnTownTrip(b)) return false;
	// 던전 봇: 사냥터에서는 입구로, 던전에서 나갈 때가 됐으면 출구로
	const bool leaving = InDungeonRoom(b) && b.dungeonExitAtUs != 0 && NowUs() >= b.dungeonExitAtUs;
	const array<float, 3>* portal = InDungeonRoom(b) ? (leaving ? FindPortal(b, DUNGEON_EXIT_PORTAL) : nullptr) : FindPortal(b, DUNGEON_ENTRANCE_PORTAL);
	if (portal == nullptr) return false;
	x = (*portal)[0]; y = (*portal)[1]; stopCm = 100.f;
	return true;
}

}
