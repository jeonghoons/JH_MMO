#include "pch.h"
#include "Game/Room/RoomTransfer.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomCombat.h"
#include "Game/Room/RoomDrops.h"
#include "Game/Room/RoomGrowth.h"
#include "Game/Room/RoomNpcs.h"
#include "Game/Room/RoomSaves.h"
#include "Game/Room/RoomAuction.h"
#include "Game/Room/RoomItems.h"
#include "Game/Room/RoomQuest.h"
#include "Game/Room/RoomShop.h"
#include "Game/Room/RoomTrade.h"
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

// 시작 마커 z = 지면 + 100cm(캐릭터 중심 높이). 내비메시 보정은 지면 높이를 주므로 캐릭터를 세울 때 이만큼 올린다
static constexpr float START_UP_CM = 100.f;

// 더미 봇의 캐릭터 중심 높이 = 바닥 + 플레이어 캡슐 반높이(BP_Player·BP_MyPlayer CapsuleHalfHeight 96, 메시 Z −88).
// 원격 캐릭터는 중력 없이 받은 z에 그대로 서므로 시작 마커의 +100을 쓰면 4cm 떠 보인다(A5.1). 봇(DummyClient `Bot/BotMovement.cpp` SendMove)과 같은 값
static constexpr float DUMMY_STAND_UP_CM = 96.f;

// [Debug] DummySpawnZone 원 안에서 내비메시 위의 점을 고른다(핫존·시야 경계 시험). 구역이 없거나 다 찼거나 못 찾으면 false
bool RoomTransfer::PickDummyZonePosition(Protocol::PositionInfo& out)
{
	// 서버 전체에서 들어온 순서대로 앞 구역부터 n명씩 채운다(방이 여러 개여도 순서는 하나).
	static atomic<int> dummyIndex = 0;
	int index = dummyIndex.fetch_add(1);
	const ServerConfig::DummyZone* zone = nullptr;
	for (const ServerConfig::DummyZone& z : GServerConfig.dummyZones)
	{
		if (z.count == 0 || index < z.count) { zone = &z; break; }
		index -= z.count;
	}
	if (zone == nullptr) return false;

	const float cx = zone->x, cy = zone->y, r = zone->r;
	const float zGuess = _room._gameMap.GetPlayerStarts().empty() ? 0.f : _room._gameMap.GetPlayerStarts()[0].Pos.Z;
	if (PickNavPointInCircle(cx, cy, r, zGuess, false, out)) return true;
	LOG_WARN("Room", "DummySpawnZone({},{},{}) 안에서 내비메시 위치를 찾지 못해 무작위 위치에 배치합니다", cx, cy, r);
	return false;
}

bool RoomTransfer::PickNavPointInCircle(float cx, float cy, float r, float zGuess, bool avoidSafe, Protocol::PositionInfo& out)
{
	NavmeshManager* nav = _room._gameMap.GetNavManager();
	if (nav == nullptr) return false;
	for (int i = 0; i < 30; ++i)
	{
		const float angle = Utils::GetRandom<float>(0.f, 6.2831853f);
		const float dist = r * sqrtf(Utils::GetRandom<float>(0.f, 1.f));
		out.set_x(cx + cosf(angle) * dist);
		out.set_y(cy + sinf(angle) * dist);
		out.set_z(zGuess);
		if (!nav->AdjustPositionToNavMesh(out)) continue;
		const float dx = out.x() - cx, dy = out.y() - cy;
		if (dx * dx + dy * dy > r * r) continue;
		if (avoidSafe && (_room._gameMap.IsInSafeZone(out.x(), out.y()) || _room._gameMap.IsInOtherAreaZone(out.x(), out.y()))) continue;
		return true;
	}
	return false;
}

bool RoomTransfer::PickDummySpreadPosition(Protocol::PositionInfo& out)
{
	NavmeshManager* nav = _room._gameMap.GetNavManager();
	if (nav == nullptr) return false;

	if (_room._info.kind == RoomKind::Town)
	{
		// 마을: 이 구역 안전 구역 원 안. 원이 벽 밖 땅에 걸칠 수 있으므로 이 구역 시작 지점에서 길이 이어지는 점만 쓴다.
		const PlayerStartPoint* start = nullptr;
		for (const PlayerStartPoint& p : _room._gameMap.GetPlayerStarts())
			if (_room._gameMap.InArea(p.Area)) { start = &p; break; }
		vector<const SafeZonePoint*> zones;
		for (const SafeZonePoint& z : _room._gameMap.GetSafeZones())
			if (_room._gameMap.InArea(z.Area)) zones.push_back(&z);
		if (start == nullptr || zones.empty()) return false;

		Protocol::PositionInfo from;
		from.set_x(start->Pos.X); from.set_y(start->Pos.Y); from.set_z(start->Pos.Z);
		if (!nav->AdjustPositionToNavMesh(from)) return false;
		const size_t zoneIndex = _dummySpreadSeq++ % zones.size();
		const SafeZonePoint& zone = *zones[zoneIndex];
		for (int i = 0; i < 10; ++i)
		{
			if (!PickNavPointInCircle(zone.Pos.X, zone.Pos.Y, zone.Radius, zone.Pos.Z, false, out)) continue;
			vector<Protocol::PositionInfo> path;
			if (!nav->FindPath(from, out, path) || path.empty()) continue;
			const float dx = path.back().x() - out.x(), dy = path.back().y() - out.y();
			if (dx * dx + dy * dy <= 100.f * 100.f) { CountDummySpread(zoneIndex, zones.size()); return true; }   // 끝점이 목표에 닿음 = 벽 안
		}
		return false;
	}

	// 사냥터: 이 구역의 몬스터 스폰 지점을 차례로 돌며 스폰 원 + 5m 둘레(안전 구역 밖)
	constexpr float SPREAD_EXTRA_CM = 500.f;
	vector<const MonsterSpawnPoint*> spawns;
	for (const MonsterSpawnPoint& sp : _room._gameMap.GetMonsterSpawns())
		if (_room._gameMap.InArea(sp.Area) && !_room._gameMap.IsInSafeZone(sp.Pos.X, sp.Pos.Y)) spawns.push_back(&sp);
	if (spawns.empty()) return false;
	const size_t spawnIndex = _dummySpreadSeq++ % spawns.size();
	const MonsterSpawnPoint& sp = *spawns[spawnIndex];
	if (!PickNavPointInCircle(sp.Pos.X, sp.Pos.Y, sp.SpawnRadius + SPREAD_EXTRA_CM, sp.Pos.Z, true, out)) return false;
	CountDummySpread(spawnIndex, spawns.size());
	return true;
}

void RoomTransfer::CountDummySpread(size_t index, size_t pointCount)
{
	if (_dummySpreadCount.size() != pointCount) _dummySpreadCount.assign(pointCount, 0);
	++_dummySpreadCount[index];
	int total = 0;
	for (int c : _dummySpreadCount) total += c;
	if (total % 50 != 0) return;
	const auto [lo, hi] = minmax_element(_dummySpreadCount.begin(), _dummySpreadCount.end());
	LOG_INFO("Room", "Room {}({}) 더미 분산 배치 {}명: 지점 {}곳, 지점별 {}~{}명", _room._info.roomId, _room._info.area, total, pointCount, *lo, *hi);
}

void RoomTransfer::PlayerRevive(shared_ptr<Player> player)
{
	if (player == nullptr || _room.Id2Player(player->GetId()) == nullptr) return;
	if (player->roomMove.Active()) return;   // 이미 이동 대기·이동 중(중복 부활 요청 포함 — DG3b)

	const WorldData* world = _room._world;
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();

	// 검증: 죽어 있는가 → 대기 시간이 지났는가. 살아 있을 때 온 요청(중복 부활 포함)과 이른 요청은 응답 없이 버린다.
	const char* reason = nullptr;
	if (!player->GetStat().IsDead()) reason = "alive";
	else if (nowMs - player->deadAtMs < static_cast<long long>(world->reviveDelaySec) * 1000) reason = "too-early";
	if (reason != nullptr)
	{
		LOG_DEBUG("Revive", "거부 player={} reason={}", player->GetId(), reason);
		Metrics::ReviveReject.fetch_add(1);
		return;
	}

	// 사냥터에서 죽으면 같은 채널의 마을 Room에서 부활한다(D-216): 죽은 채로 Room을 옮기고, HP 회복과 SC_REVIVE는 도착 Room이 한다(PlayerArriveRoom).
	// 이 방의 사람들에게는 떠날 때 SC_REMOVE_OBJECT만 간다.
	if (_room._info.kind == RoomKind::Field && !_room._info.area.empty())
	{
		MoveRequest request;
		request.area = AREA_TOWN;
		BeginMove(player, Player::MoveReason::Revive, request, nullptr);
		return;
	}

	// 위치 = 구역이 있는 Room(마을)은 새로 고른 시작 지점, 구역이 없는 Room은 입장 때 배치된 자리. HP = 최대치 × ReviveHpPercent.
	player->GetStat().Revive(world->reviveHpPercent);
	player->ClearActionLocks();
	player->deadAtMs = 0;
	if (_room._info.area.empty())
		player->SetPosition(player->spawnPosition);
	else
	{
		Protocol::PositionInfo startPos = PickStartPosition();
		player->SetPosition(startPos);
		player->spawnPosition = startPos;
	}

	// 죽기 전·죽은 동안 보낸 이동이 뒤늦게 와도 버려지도록 보정 순번을 올리고, 이동 예산은 0에서 다시 모은다.
	Player::MoveGuard& guard = player->moveGuard;
	++guard.correctionSeq;
	guard.budgetCm = 0.f;
	guard.lastAccrueMs = nowMs;

	Metrics::Revives.fetch_add(1);
	LOG_DEBUG("Revive", "player={} hp={} pos=({:.0f},{:.0f},{:.0f})", player->GetId(), player->GetStat().GetHp(),
		player->GetPosition().x(), player->GetPosition().y(), player->GetPosition().z());

	// 죽은 자리에서 보던 사람들에게 먼저 알리고(본인 포함), 그 다음 시야를 새 위치 기준으로 갱신한다.
	// 새 위치에서 처음 보게 된 사람은 UpdateView의 SC_ADD_OBJECT(hp > 0)로 살아 있는 모습을 받는다.
	_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_REVIVE(player, guard.correctionSeq), true);

	ViewUpdate result = _room._gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->GetViewList());
	if (!result.entered.empty() || !result.leaved.empty())
		_room.UpdateView(player, result);

	// 시체만 보여 잠든 몬스터(D-334)는 시야에 새로 들어올 때만 깨므로, 부활한 자리에서 계속 보이던 몬스터를 여기서 깨운다
	for (int objectId : player->GetViewList())
	{
		shared_ptr<GameObject> obj = _room.GetGameObject(objectId);
		if (obj && obj->GetType() == Protocol::ObjectType::OBJECT_TYPE_MONSTER)
			static_pointer_cast<Monster>(obj)->WakeUpByPlayer(player);
	}

	_room.GetDrops().UpdateDropView(player);
	_room.GetNpcs().UpdateNpcView(player);
}

PortalRoute RoomTransfer::ResolvePortalTarget(const PortalTriggerPoint& portal, Protocol::PositionInfo& outPos, string& outArea) const
{
	// 다른 레벨로 가는 포털(던전 입구·던전 출구·정거장). 도착 Room과 자리는 서비스와 도착 Room이 정한다(DG3c) — 받을지는 부르는 쪽이 WorldTable로 본다.
	if (portal.TargetMap != _room._info.levelName) return PortalRoute::OtherLevel;

	// 도착 마커는 다른 구역에 있을 수 있다(마커 목록은 레벨 전체).
	const PortalTriggerPoint* target = _room._gameMap.FindPortal(portal.TargetPointId);
	if (target == nullptr || target->PointId == portal.PointId) return PortalRoute::None;

	outPos.set_x(target->Pos.X);
	outPos.set_y(target->Pos.Y);
	outPos.set_z(target->Pos.Z);
	outArea = target->Area;
	return _room._gameMap.InArea(target->Area) ? PortalRoute::SameRoom : PortalRoute::OtherRoom;
}

void RoomTransfer::PlayerUsePortal(shared_ptr<Player> player, int portalId)
{
	if (player == nullptr || _room.Id2Player(player->GetId()) == nullptr) return;
	if (player->roomMove.Active()) return;   // 이미 이동 대기·이동 중(같은 요청이 또 옴 — DG3b)

	const WorldData* world = _room._world;
	const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();

	// 검증: 생존 → 시전·이동 잠금 아님 → 재사용 대기 → 포털 존재 → 도착지 → 거리.
	// 거리는 서버가 아는 내 위치 기준이고, 이동 패킷 사이에 벌어지는 만큼(ServerMoveSlackCm + ServerNavToleranceCm)을 더 받아 준다.
	const PortalTriggerPoint* portal = nullptr;
	Protocol::PositionInfo targetPos;
	string targetArea;
	PortalRoute route = PortalRoute::None;
	const char* reason = nullptr;
	bool unavailable = false;
	if (player->GetStat().IsDead()) reason = "dead";
	else if (player->IsCasting() || player->IsMoveLocked(nowMs)) reason = "acting";
	else if (!player->portalCooldown.IsReady()) reason = "too-frequent";
	else if ((portal = _room._gameMap.FindPortal(portalId)) == nullptr || !_room._gameMap.InArea(portal->Area)) reason = "no-portal";
	else if ((route = ResolvePortalTarget(*portal, targetPos, targetArea)) == PortalRoute::None) reason = "no-target";
	else if (route == PortalRoute::OtherLevel && DataManager::GetWorldData(portal->TargetMap) == nullptr) { reason = "no-target"; unavailable = true; }   // 이 서버가 띄우지 않는 레벨(정거장)
	else
	{
		const float dx = player->GetPosition().x() - portal->Pos.X, dy = player->GetPosition().y() - portal->Pos.Y;
		const float range = portal->TriggerRadius + rule->moveSlackCm + rule->navToleranceCm;
		if (dx * dx + dy * dy > range * range && !GServerConfig.portalNoRange) reason = "too-far";
	}
	if (reason != nullptr)
	{
		LOG_DEBUG("Portal", "거부 player={} portal={} reason={}", player->GetId(), portalId, reason);
		Metrics::PortalReject.fetch_add(1);
		// 갈 수 없는 포털(이 서버에 없는 레벨)만 사유를 알린다. 재사용 대기를 걸어 응답을 도배에 쓰지 못하게 한다.
		if (unavailable)
		{
			player->portalCooldown.Reset(world->portalCooldownMs);
			Metrics::RoomMoveRejected.fetch_add(1);
			if (shared_ptr<Session> session = player->GetSession())
				session->Send(PacketSerializer::MAKE_SC_MOVE_RESULT(Protocol::MOVE_RESULT_NOT_AVAILABLE));
		}
		return;
	}

	player->portalCooldown.Reset(world->portalCooldownMs);

	// 조준 중이면 해제한다(시간 초과와 같은 알림: 다른 사람 + 본인에게 seq).
	if (player->IsSkillAiming())
	{
		player->SetSkillAim(nullptr, nowMs);
		_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, 0));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, player->aim.seq));
	}

	// 다른 레벨로 가는 포털(던전 입구·출구, DG3c): 도착 Room(인스턴스 생성·합류 포함)은 서비스가, 자리는 도착 Room이 정한다.
	if (route == PortalRoute::OtherLevel)
	{
		Metrics::PortalUsed.fetch_add(1);
		LOG_DEBUG("Portal", "player={} portal={} -> 레벨 '{}' 지점 {}", player->GetId(), portalId, portal->TargetMap, portal->TargetPointId);
		MoveRequest request;
		request.kind = MoveRequest::Kind::LevelPortal;
		request.levelName = portal->TargetMap;
		request.pointId = portal->TargetPointId;
		BeginMove(player, Player::MoveReason::Portal, request, nullptr);
		return;
	}

	// 위치: 방향은 그대로, 속도는 0.
	Protocol::PositionInfo newPos = player->GetPosition();
	newPos.set_x(targetPos.x());
	newPos.set_y(targetPos.y());
	newPos.set_z(targetPos.z());
	newPos.set_v_x(0.f);
	newPos.set_v_y(0.f);
	newPos.set_v_z(0.f);

	// 도착지가 다른 구역이면 같은 채널의 그 구역 Room으로 옮긴다(DG3b). 위치는 도착 Room이 넣는다.
	if (route == PortalRoute::OtherRoom)
	{
		Metrics::PortalUsed.fetch_add(1);
		LOG_DEBUG("Portal", "player={} portal={} -> {} (구역 '{}' Room으로 이동)", player->GetId(), portalId, portal->TargetPointId, targetArea);
		MoveRequest request;
		request.area = targetArea;
		BeginMove(player, Player::MoveReason::Portal, request, &newPos);
		return;
	}
	player->SetPosition(newPos);

	// 이동 전에 보낸 이동 패킷이 뒤늦게 와도 버려지도록 보정 순번을 올리고, 이동 예산은 0에서 다시 모은다(부활과 같음).
	Player::MoveGuard& guard = player->moveGuard;
	++guard.correctionSeq;
	guard.budgetCm = 0.f;
	guard.lastAccrueMs = nowMs;

	Metrics::PortalUsed.fetch_add(1);
	LOG_DEBUG("Portal", "player={} portal={} -> {} pos=({:.0f},{:.0f},{:.0f})", player->GetId(), portalId, portal->TargetPointId,
		newPos.x(), newPos.y(), newPos.z());

	// 떠나는 자리에서 보던 사람들에게 먼저 알리고(본인 포함), 그 다음 시야를 새 위치 기준으로 갱신한다.
	// 계속 보이는 사람은 SC_TELEPORT의 위치로 옮기고, 새 자리에서 처음 보게 된 사람은 UpdateView의 SC_ADD_OBJECT로 받는다.
	_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_TELEPORT(player, guard.correctionSeq), true);

	ViewUpdate result = _room._gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->GetViewList());
	if (!result.entered.empty() || !result.leaved.empty())
		_room.UpdateView(player, result);

	_room.GetDrops().UpdateDropView(player);
	_room.GetNpcs().UpdateNpcView(player);

	// 거래 중이면 상대와의 거리를 본다(PlayerMove와 같음): TradeRangeCm을 넘으면 취소. 확정 중이면 DB 결과를 기다린다.
	if (player->tradeId != 0)
	{
		const TradeSession* trade = _room.GetTrade().FindTrade(player);
		if (trade != nullptr && trade->phase != Protocol::TRADE_PHASE_CONFIRMING && !_room.GetTrade().IsTradeRangeOk(*trade))
			_room.GetTrade().EndTrade(trade->id, Protocol::TRADE_RESULT_TOO_FAR);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Room 간 이동 (DG3b, D-216 — DESIGN_PARTY_DUNGEON §4-2)
// 규칙: Player의 필드는 그 플레이어를 가진 Room(_ownerRoom)의 잡 안에서만 만진다. 출발 Room이 _objects·_players에서 뺀 뒤
// _ownerRoom을 도착 Room으로 바꾸고 들어오기 잡을 넣으면, 그 뒤로는 도착 Room만 이 플레이어를 만진다.
// DB 결과는 요청한 Room으로 돌아오므로(DatabaseWorker), 떠나기 전에 DB에 가 있는 작업이 0건이어야 한다(Player::HasUnfinishedWork)
// — 대기·이동 표시 중에는 새 DB 작업을 시작하지 않는다(CheckItemRequest·장착·액티브 칸·거래 신청·주기 저장).
// ---------------------------------------------------------------------------------------------------------------
namespace
{
	Protocol::RoomKind ToProtoKind(RoomKind kind)
	{
		switch (kind)
		{
		case RoomKind::Town: return Protocol::ROOM_KIND_TOWN;
		case RoomKind::Field: return Protocol::ROOM_KIND_FIELD;
		case RoomKind::Dungeon: return Protocol::ROOM_KIND_DUNGEON;
		}
		return Protocol::ROOM_KIND_NONE;
	}
}

Protocol::PositionInfo RoomTransfer::PickStartPosition()
{
	Protocol::PositionInfo pos;
	const vector<PlayerStartPoint>& starts = _room._gameMap.GetPlayerStarts();
	if (starts.empty()) return pos;

	// 이 구역에 시작 지점이 없으면(잘못된 배치) 레벨의 첫 지점을 쓴다.
	const PlayerStartPoint& start = _startIndices.empty() ? starts[0] : starts[_startIndices[_nextStart++ % _startIndices.size()]];
	pos.set_x(start.Pos.X);
	pos.set_y(start.Pos.Y);
	pos.set_z(start.Pos.Z);
	pos.set_yaw(start.Pos.Yaw);
	if (_room._info.area.empty()) return pos;   // 구역이 없는 Room(옛 맵): 마커 자리 그대로

	// 마커 중심에서 반경 3m 안의 걷는 자리. 마커 z는 지면 + 100cm이고 내비메시 보정은 지면 높이를 주므로 같은 만큼 올린다.
	constexpr float START_SCATTER_CM = 300.f;
	NavmeshManager* nav = _room.GetNavManager();
	for (int i = 0; i < 8 && nav != nullptr; ++i)
	{
		const float angle = Utils::GetRandom<float>(0.f, 6.2831853f);
		const float dist = START_SCATTER_CM * sqrtf(Utils::GetRandom<float>(0.f, 1.f));
		Protocol::PositionInfo candidate;
		candidate.set_x(start.Pos.X + cosf(angle) * dist);
		candidate.set_y(start.Pos.Y + sinf(angle) * dist);
		candidate.set_z(start.Pos.Z);
		if (!nav->AdjustPositionToNavMesh(candidate)) continue;
		const float dx = candidate.x() - start.Pos.X, dy = candidate.y() - start.Pos.Y;
		if (dx * dx + dy * dy > (START_SCATTER_CM + 100.f) * (START_SCATTER_CM + 100.f)) continue;   // 보정이 멀리 끌고 갔다(장애물 옆)
		pos.set_x(candidate.x());
		pos.set_y(candidate.y());
		pos.set_z(candidate.z() + START_UP_CM);
		break;
	}
	return pos;
}

void RoomTransfer::PlaceNewPlayer(const shared_ptr<Player>& player)
{
	const bool placeAsDummy = player->isDummy || player->isLoadBot;   // 부하 시험 계정도 더미처럼 배치(A5.2, D-297)
	if (_room._gameMap.GetPlayerStarts().empty() && !placeAsDummy) return;   // 시작 지점이 없는 맵: 지금 위치 그대로(기존 동작)

	Protocol::PositionInfo pos = PickStartPosition();
	if (placeAsDummy)
	{
		// 더미 봇([Debug]): DummySpawnZone이 있으면 그 안, DummyRoom=spread면 PickDummySpreadPosition, 그 밖에 구역이 있는 마을 Room은 시작 지점(실제 규칙),
		// 그 밖(사냥터 Room·구역이 없는 Room)은 걷는 영역 전체에서 무작위(다른 구역 Room의 땅 = 마을 안은 피한다).
		// 세 경우 모두 높이는 내비메시 바닥이므로 캐릭터 중심 높이(바닥 + DUMMY_STAND_UP_CM)로 올린다 —
		// 클라이언트는 받은 z를 캡슐 중심으로 쓰므로 바닥 그대로면 원격 캐릭터가 땅에 묻혀 보인다(A5.1).
		Protocol::PositionInfo dummyPos;
		bool picked = false;
		if (PickDummyZonePosition(dummyPos))
			picked = true;
		else if (GServerConfig.dummyRoom == "spread" && !_room._info.area.empty() && _room._info.kind != RoomKind::Dungeon && PickDummySpreadPosition(dummyPos))
			picked = true;   // 마을·사냥터에 고르게(A5.1, D-292). 못 찾으면 아래 기존 규칙
		else if (_room._info.area.empty() || _room._info.kind != RoomKind::Town)
		{
			for (int i = 0; i < 20; ++i)
			{
				dummyPos = _room._gameMap.GetNavManager()->GetRandomPosition();
				if (!_room._gameMap.IsInOtherAreaZone(dummyPos.x(), dummyPos.y())) break;
			}
			picked = true;
		}
		if (picked)
		{
			dummyPos.set_z(dummyPos.z() + DUMMY_STAND_UP_CM);
			pos = dummyPos;
		}
	}
	player->SetPosition(pos);
	player->spawnPosition = pos;
}

void RoomTransfer::BeginMove(const shared_ptr<Player>& player, Player::MoveReason reason, const MoveRequest& request, const Protocol::PositionInfo* destPos)
{
	Player::RoomMoveState& move = player->roomMove;
	if (move.Active()) return;

	// 확정 전의 거래는 지금 취소한다 — 대기하는 동안 상대의 확정으로 DB 작업이 새로 시작되지 않게(확정 중이면 그대로 두고 결과를 기다린다).
	_room.GetTrade().CancelTradeOf(player, Protocol::TRADE_RESULT_MOVED);

	move = {};
	move.waiting = true;
	move.reason = reason;
	move.request = request;
	if (destPos != nullptr)
	{
		move.hasDestPos = true;
		move.destPos = *destPos;
	}
	move.deadlineMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count() + GServerConfig.moveWaitTimeoutMs;
	Metrics::RoomMoveStarted.fetch_add(1);
	TryAdvanceMove(player);
}

void RoomTransfer::TryAdvanceMove(const shared_ptr<Player>& player)
{
	if (player == nullptr || !player->roomMove.waiting) return;
	if (!_room.IsInRoom(player)) return;   // 그 사이 접속 해제로 나갔다(퇴장이 이동 상태를 지웠다)

	// 대기 중에 죽으면 포털 이동은 취소한다(부활·따라가기·내보냄은 죽은 채로 간다).
	if (player->roomMove.reason == Player::MoveReason::Portal && player->GetStat().IsDead())
	{
		CancelMove(player, Protocol::MOVE_RESULT_NONE);
		return;
	}
	if (player->HasUnfinishedWork()) return;   // 아직 DB에 가 있는 작업이 있다 — 결과 처리 끝에서 다시 온다

	// ③ 이동 표시. 이 뒤로 이 플레이어의 요청은 버리고(중복 요청 포함), 새 DB 작업도 시작하지 않는다.
	player->roomMove.waiting = false;
	player->roomMove.transfer = true;
	GWorld->PushJob(&WorldService::RequestMove, player, _room.shared_from_this(), player->channel, player->roomMove.request);
}

void RoomTransfer::CancelMove(const shared_ptr<Player>& player, Protocol::MoveResult notify)
{
	if (!player->roomMove.Active()) return;
	LOG_DEBUG("RoomMove", "취소 player={} result={}", player->GetId(), Protocol::MoveResult_Name(notify));
	const Player::MoveReason reason = player->roomMove.reason;
	player->roomMove = {};

	if (notify == Protocol::MOVE_RESULT_TIMEOUT) Metrics::RoomMoveTimeout.fetch_add(1);
	else if (notify == Protocol::MOVE_RESULT_NONE) Metrics::RoomMoveCanceled.fetch_add(1);
	else Metrics::RoomMoveRejected.fetch_add(1);   // 갈 수 없음(NOT_AVAILABLE·DUNGEON_FULL·NOT_LEADER·DUNGEON_CLEARED)

	// 파티장을 따라가려던 이동·서버가 내보내려던 이동은 본인이 요청한 것이 아니라 사유를 알리지 않는다.
	if (notify != Protocol::MOVE_RESULT_NONE && reason != Player::MoveReason::Follow && reason != Player::MoveReason::Eject)
	{
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_MOVE_RESULT(notify));
	}

	// 다른 이동의 응답을 기다리느라 미뤄 둔 내보내기(EjectPlayer)를 이어서 한다. 접속이 끊긴 사람은 퇴장 잡이 정리한다.
	if (player->ejectPending)
	{
		player->ejectPending = false;
		const shared_ptr<GameSession> session = player->GetSession();
		if (_room.IsInRoom(player) && session != nullptr && session->IsConnected())
			EjectPlayer(player);
	}
}

void RoomTransfer::UpdateMoves(long long nowMs)
{
	// CancelMove → EjectPlayer가 이동 상태를 다시 켤 수 있지만 _players 자체는 바뀌지 않는다.
	for (const auto& [id, player] : _room._players)
	{
		if (!player->roomMove.waiting) continue;
		if (nowMs >= player->roomMove.deadlineMs)
		{
			// 서버가 내보내는 이동은 포기하지 않는다(남으면 닫혀야 할 인스턴스에 사람이 남는다) — 시한만 다시 잡고 계속 기다린다.
			if (player->roomMove.reason == Player::MoveReason::Eject)
			{
				LOG_WARN("RoomMove", "내보내기 대기가 {}ms를 넘겼습니다 (PlayerId {}, itemOp {} progress {} quickSlot {}) — 계속 기다립니다", GServerConfig.moveWaitTimeoutMs,
					player->GetPlayerUID(), player->itemOp.inFlight, player->progressSave.inFlight, player->quickSlotSave.inFlight);
				player->roomMove.deadlineMs = nowMs + GServerConfig.moveWaitTimeoutMs;
				TryAdvanceMove(player);
			}
			else
				CancelMove(player, Protocol::MOVE_RESULT_TIMEOUT);
		}
		else
			TryAdvanceMove(player);
	}
}

void RoomTransfer::EjectPlayer(shared_ptr<Player> player)
{
	// 방에 없으면(이미 나갔거나, 아직 로딩 대기 중이거나, 접속이 끝남) 할 일이 없다 — 로딩을 마치면 서비스가 다시 본다(WorldService::OnPlayerMoved).
	if (player == nullptr || !_room.IsInRoom(player)) return;

	Player::RoomMoveState& move = player->roomMove;
	if (move.transfer)
	{
		// 다른 이동(출구 포털 등)의 응답을 기다리는 중: 그 이동이 되면 어차피 이 방을 떠나고, 취소되면 CancelMove가 이어서 내보낸다.
		player->ejectPending = true;
		return;
	}
	if (move.waiting && move.reason == Player::MoveReason::Eject) return;   // 이미 내보내는 중

	// 대기 중이던 다른 이동(출구 포털)은 내보내기로 바꾼다.
	if (move.waiting)
	{
		Metrics::RoomMoveCanceled.fetch_add(1);
		move = {};
	}
	MoveRequest request;
	request.area = AREA_TOWN;
	LOG_DEBUG("RoomMove", "내보내기 player={} Room {} -> 마을", player->GetId(), _room._info.roomId);
	BeginMove(player, Player::MoveReason::Eject, request, nullptr);
}

void RoomTransfer::EjectAll()
{
	// BeginMove는 _players를 바꾸지 않는다(떠나기는 서비스의 응답 잡에서).
	for (const auto& [id, player] : _room._players)
		EjectPlayer(player);
}

void RoomTransfer::OnMoveResolved(shared_ptr<Player> player, MoveGrant grant)
{
	// 가지 못하게 되면 서비스가 잡아 둔 인스턴스 자리를 돌려준다(자리가 남으면 그 인스턴스가 닫히지 않는다).
	auto releaseSeat = [&]() {
		if (grant.instanceId != 0 && player != nullptr)
			GWorld->PushJob(&WorldService::OnMoveAborted, player->GetId(), grant.instanceId);
	};

	if (player == nullptr || !_room.IsInRoom(player)) { releaseSeat(); return; }   // 그 사이 접속 해제로 나갔다
	if (!player->roomMove.transfer) { releaseSeat(); return; }

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || !session->IsConnected())
	{
		// 퇴장 잡이 뒤따라온다 — 여기서는 이동만 취소한다.
		releaseSeat();
		CancelMove(player, Protocol::MOVE_RESULT_NONE);
		return;
	}
	if (grant.dest == nullptr || grant.dest.get() == &_room)
	{
		releaseSeat();
		CancelMove(player, grant.dest == nullptr ? grant.result : Protocol::MOVE_RESULT_NOT_AVAILABLE);
		return;
	}
	if (player->roomMove.reason == Player::MoveReason::Portal && player->GetStat().IsDead())
	{
		releaseSeat();
		CancelMove(player, Protocol::MOVE_RESULT_NONE);
		return;
	}
	if (player->HasUnfinishedWork())
	{
		// 이동 표시 뒤에는 새 DB 작업이 시작되지 않아야 한다. 왔다면 막지 못한 경로가 있는 것 — 결과가 옛 Room으로 돌아오지 않게 이동을 취소한다.
		LOG_ERROR("RoomMove", "떠나기 직전에 끝나지 않은 DB 작업이 있습니다 (PlayerId {}, itemOp {} progress {} quickSlot {}) — 이동을 취소합니다",
			player->GetPlayerUID(), player->itemOp.inFlight, player->progressSave.inFlight, player->quickSlotSave.inFlight);
		Metrics::RoomMoveAbortBusy.fetch_add(1);
		releaseSeat();
		CancelMove(player, Protocol::MOVE_RESULT_TIMEOUT);
		return;
	}

	// ⑤ 떠나기(PlayerLeaveRoom에서 접속 해제 전용인 저장 요청·정리 신호를 뺀 것). 이동 상태(roomMove)는 도착 Room이 읽고 지운다.
	const int playerId = player->GetId();
	ViewUpdate result = _room._gameMap.LeaveMap(playerId, player->GetViewList());
	if (!result.leaved.empty())
		_room.UpdateView(player, result);
	player->GetViewList().clear();

	if (false == _room.RemoveObject(playerId))
		LOG_ERROR("RoomMove", "방에 없는 플레이어 id {}", playerId);
	if (_room._players.erase(playerId) > 0)
		_room._playerCount.fetch_sub(1);

	_room.GetTrade().CancelTradeOf(player, Protocol::TRADE_RESULT_MOVED);   // BeginMove에서 이미 끝냈다(남아 있을 수 없지만 안전하게)
	player->dropView.clear();
	player->npcView.clear();
	if (player->IsSkillAiming())
		player->SetSkillAim(nullptr, chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count());
	player->ejectPending = false;   // 이 방을 떠난다 — 미뤄 둔 내보내기는 필요 없다
	// 레벨이 바뀌면 도착 Room이 클라이언트의 로딩을 기다린다(DG3c).
	player->roomMove.crossLevel = grant.dest->GetInfo().levelName != _room._info.levelName;

	LOG_DEBUG("RoomMove", "player={} Room {} -> Room {}", playerId, _room._info.roomId, grant.dest->GetRoomId());

	// 소유 Room을 먼저 바꾸고 들어오기 잡을 넣는다(WorldService::EnterWorld와 같은 순서) — 이 뒤에 끊긴 세션의 퇴장 잡은 도착 Room으로 간다.
	// 이 줄 뒤로 이 Room은 이 플레이어의 필드를 만지지 않는다.
	player->SetOwnerRoom(grant.dest);
	if (GServerConfig.moveHandoffDelayMs > 0)
		grant.dest->ReserveJobAlways(static_cast<DWORD>(GServerConfig.moveHandoffDelayMs), &RoomTransfer::PlayerArriveRoom, player);
	else
		grant.dest->PushJob(&RoomTransfer::PlayerArriveRoom, player);

	// 파티장의 던전 입장: 같은 방의 파티원도 그 인스턴스로 보낸다(D-218). 멀리 있어도, 전투·거래 중이어도, 죽어 있어도 간다.
	// 이미 다른 이동 중인 사람과 끝나지 않은 DB 작업이 시한(MoveWaitTimeoutMs)을 넘긴 사람은 남는다(나중에 입구에서 합류).
	for (const int followerId : grant.followers)
	{
		const shared_ptr<Player> follower = _room.Id2Player(followerId);
		if (follower == nullptr || follower->roomMove.Active()) continue;
		const shared_ptr<GameSession> followerSession = follower->GetSession();
		if (followerSession == nullptr || !followerSession->IsConnected()) continue;

		MoveRequest request;
		request.kind = MoveRequest::Kind::Instance;
		request.instanceId = grant.instanceId;
		BeginMove(follower, Player::MoveReason::Follow, request, nullptr);
	}
}

Protocol::PositionInfo RoomTransfer::PickPositionNearPortal(const PortalTriggerPoint& portal)
{
	Protocol::PositionInfo pos;
	pos.set_x(portal.Pos.X);
	pos.set_y(portal.Pos.Y);
	pos.set_z(portal.Pos.Z);

	// 반경 바로 밖의 고리(반경 + 50 ~ 250cm) 안에서 걷는 자리. 마커 z는 지면 + 100cm이고 내비메시 보정은 지면 높이를 주므로 같은 만큼 올린다.
	constexpr float RING_MIN_CM = 50.f, RING_MAX_CM = 250.f, UP_CM = 100.f;
	NavmeshManager* nav = _room.GetNavManager();
	for (int i = 0; i < 12 && nav != nullptr; ++i)
	{
		const float angle = Utils::GetRandom<float>(0.f, 6.2831853f);
		const float dist = portal.TriggerRadius + Utils::GetRandom<float>(RING_MIN_CM, RING_MAX_CM);
		Protocol::PositionInfo candidate;
		candidate.set_x(portal.Pos.X + cosf(angle) * dist);
		candidate.set_y(portal.Pos.Y + sinf(angle) * dist);
		candidate.set_z(portal.Pos.Z);
		if (!nav->AdjustPositionToNavMesh(candidate)) continue;
		const float dx = candidate.x() - portal.Pos.X, dy = candidate.y() - portal.Pos.Y;
		const float d = sqrtf(dx * dx + dy * dy);
		if (d > portal.TriggerRadius + RING_MAX_CM + 100.f) continue;   // 보정이 멀리 끌고 갔다
		if (_room._gameMap.IsInOtherAreaZone(candidate.x(), candidate.y())) continue;   // 다른 구역 Room의 땅
		pos.set_x(candidate.x());
		pos.set_y(candidate.y());
		pos.set_z(candidate.z() + UP_CM);
		break;
	}
	return pos;
}

void RoomTransfer::PlayerArriveRoom(shared_ptr<Player> player)
{
	if (player == nullptr) return;
	if (player->GetCurrentRoom().get() != &_room)
	{
		LOG_ERROR("RoomMove", "들어오기: 플레이어 {} 의 소유 Room이 이 Room({})이 아닙니다", player->GetId(), _room._info.roomId);
		Metrics::OwnerViolation.fetch_add(1);
		return;
	}

	const Player::RoomMoveState move = player->roomMove;
	player->roomMove = {};

	// 떠난 뒤 이 잡 사이에 끊겼으면 들이지 않는다. 퇴장 잡이 먼저 왔든 뒤에 오든 정리 신호는 이 Room에서 한 번 나간다.
	// 떠난 Room은 저장을 요청하지 않았으므로 여기서 마지막 진행 상황을 저장한다(값이 DB와 다를 때만 보낸다).
	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || !session->IsConnected())
	{
		LOG_DEBUG("RoomMove", "Player[{}] 들어오기 취소: 세션 끊김", player->GetId());
		Metrics::RoomMoveCanceled.fetch_add(1);
		_room.GetSaves().RequestProgressSave(player);
		_room.GetSaves().RequestQuickSlotSave(player);
		_room.GetQuest().RequestQuestSave(player);   // 대기 중 미룬 퀘스트 진행도 여기서 저장(CL1 리뷰 S1)
		_room.GetSaves().NotifyClosedIfDone(player);
		return;
	}
	if (_room._closed.load())
	{
		// 서비스는 들어오는 사람이 있는 인스턴스를 닫지 않는다. 왔다면 자리 관리에 구멍이 있는 것 — 어느 방에도 없는 채 남지 않게 끊는다(퇴장 잡이 정리한다).
		LOG_ERROR("RoomMove", "닫힌 Room {} 에 플레이어 {} 가 도착했습니다 — 접속을 끊습니다", _room._info.roomId, player->GetId());
		session->ForceClose(L"RoomMove: arrived at a closed room");
		return;
	}

	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();

	// 위치: 같은 레벨 포털은 도착 마커(방향 유지), 다른 레벨의 포털 마커를 가리키면 그 마커 바로 밖(던전 출구 → 입구 앞),
	// 그 밖(부활·내보냄·던전 입장)은 이 Room의 시작 지점 가운데 하나. 속도는 0.
	Protocol::PositionInfo pos;
	const PortalTriggerPoint* arrivePortal = nullptr;
	if (move.hasDestPos)
		pos = move.destPos;
	else if (move.request.kind == MoveRequest::Kind::LevelPortal && move.request.pointId != 0
		&& (arrivePortal = _room._gameMap.FindPortal(move.request.pointId)) != nullptr)
		pos = PickPositionNearPortal(*arrivePortal);
	else
		pos = PickStartPosition();
	pos.set_v_x(0.f);
	pos.set_v_y(0.f);
	pos.set_v_z(0.f);
	player->SetPosition(pos);
	player->spawnPosition = pos;

	if (move.reason == Player::MoveReason::Revive)
	{
		player->GetStat().Revive(_room._world->reviveHpPercent);
		player->ClearActionLocks();
		player->deadAtMs = 0;
		Metrics::Revives.fetch_add(1);
	}
	// 시전 중에 끌려온 사람(파티장 따라가기·내보냄)의 행동 잠금을 푼다(D-225). 죽은 채 온 사람은 여기서 부활 요청을 보낸다.
	else if (move.reason == Player::MoveReason::Follow || move.reason == Player::MoveReason::Eject)
		player->ClearActionLocks();

	// 이동 전에 보낸 이동 패킷이 뒤늦게 와도 버려지도록 보정 순번을 올린다(0으로 되돌리지 않는다 — 클라이언트의 순번과 이어져야 한다). 이동 예산은 0에서 다시.
	// 스킬 쿨타임·포털 재사용 대기·아이템 재사용 시간·주기 저장 시각은 그대로 이어진다.
	Player::MoveGuard& guard = player->moveGuard;
	++guard.correctionSeq;
	guard.budgetCm = 0.f;
	guard.lastAccrueMs = nowMs;

	session->Send(PacketSerializer::MAKE_SC_ROOM_CHANGE(player, _room._info.levelName, ToProtoKind(_room._info.kind), _room._info.channel, guard.correctionSeq));

	// 레벨이 바뀌면 클라이언트가 그 레벨을 열고 CS_ENTER_ROOM을 보낼 때까지 기다린다 — 그동안 시야·전투에 넣지 않는다(DG3c).
	if (move.crossLevel)
	{
		LoadingEntry entry;
		entry.player = player;
		entry.reason = move.reason;
		entry.deadlineMs = nowMs + static_cast<long long>(GServerConfig.loadTimeoutSec) * 1000;
		_loading[player->GetId()] = std::move(entry);
		LOG_DEBUG("RoomMove", "Player[{}] 로딩 대기: Room {} 레벨 '{}'", player->GetId(), _room._info.roomId, _room._info.levelName);
		return;
	}
	FinishArrive(player, move.reason);
}

void RoomTransfer::PlayerLoadDone(shared_ptr<Player> player)
{
	if (player == nullptr) return;
	const auto it = _loading.find(player->GetId());
	if (it == _loading.end() || it->second.player != player) return;   // 로딩 대기 중이 아니다(처음 입장의 중복 요청·같은 레벨 이동)

	const Player::MoveReason reason = it->second.reason;
	_loading.erase(it);

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || !session->IsConnected())
	{
		Metrics::RoomMoveCanceled.fetch_add(1);
		_room.GetSaves().RequestProgressSave(player);
		_room.GetSaves().RequestQuickSlotSave(player);
		_room.GetQuest().RequestQuestSave(player);   // CL1 리뷰 S1
		_room.GetSaves().NotifyClosedIfDone(player);
		return;
	}

	// 로딩하는 동안의 시간은 이동 예산에 넣지 않는다.
	player->moveGuard.budgetCm = 0.f;
	player->moveGuard.lastAccrueMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	FinishArrive(player, reason);
}

void RoomTransfer::UpdateLoading(long long nowMs)
{
	for (const auto& [id, entry] : _loading)
	{
		if (nowMs < entry.deadlineMs) continue;
		// 끊으면 퇴장 잡이 이 Room으로 와서 목록에서 빼고 정리한다(PlayerLeaveRoom). ForceClose는 여러 번 불러도 한 번만 동작한다.
		if (shared_ptr<GameSession> session = entry.player->GetSession())
		{
			LOG_WARN("RoomMove", "로딩 대기 {}초를 넘겼습니다 (PlayerId {}, Room {}) — 접속을 끊습니다", GServerConfig.loadTimeoutSec, entry.player->GetPlayerUID(), _room._info.roomId);
			session->ForceClose(L"RoomMove: load timeout");
		}
	}
}

void RoomTransfer::FinishArrive(const shared_ptr<Player>& player, Player::MoveReason reason)
{
	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr) return;

	if (false == _room.AddObject(player))
	{
		// 어느 방에도 없는 채 접속만 남지 않게 끊는다 — 퇴장 잡이 이 Room에서 정리 신호를 보낸다.
		session->ForceClose(L"RoomMove: AddObject failed");
		return;
	}
	if (_room._players.emplace(player->GetId(), player).second)
		_room._playerCount.fetch_add(1);

	session->Send(PacketSerializer::MAKE_SC_ADD_OBJECT_SELF(player));
	if (_room._portalListBuffer != nullptr)
		session->Send(_room._portalListBuffer);
	// 부활 이동: 본인에게만 알린다(이 Room의 다른 사람은 아래 SC_ADD_OBJECT로 살아 있는 모습을 처음 본다).
	if (reason == Player::MoveReason::Revive)
		session->Send(PacketSerializer::MAKE_SC_REVIVE(player, player->moveGuard.correctionSeq));
	if (_room._info.kind == RoomKind::Dungeon)
		session->Send(MakeDungeonStatePacket());

	ViewUpdate result = _room._gameMap.EnterMap(player->GetId(), player->GetPosition());
	if (!result.entered.empty())
		_room.UpdateView(player, result);

	player->dropView.clear();
	_room.GetDrops().UpdateDropView(player);
	player->npcView.clear();
	_room.GetNpcs().UpdateNpcView(player);

	Metrics::RoomMoveDone.fetch_add(1);
	LOG_DEBUG("RoomMove", "Player[{}] 들어옴: Room {} pos=({:.0f},{:.0f},{:.0f}) seq={}", player->GetId(), _room._info.roomId,
		player->GetPosition().x(), player->GetPosition().y(), player->GetPosition().z(), player->moveGuard.correctionSeq);

	// 대기·이동 중에 미뤄 둔 액티브 칸·퀘스트 진행 저장(값이 DB와 다를 때만 보낸다). 진행 상황은 주기 저장이 이어받는다.
	_room.GetSaves().RequestQuickSlotSave(player);
	_room.GetQuest().RequestQuestSave(player);

	// ⑧ 명부의 "지금 있는 Room" 갱신. 던전이면 서비스가 이 사람이 아직 들어올 자격이 있는지도 본다(그 사이 파티 탈퇴 → 내보냄).
	GWorld->PushJob(&WorldService::OnPlayerMoved, player->GetId(), _room.shared_from_this());
}

shared_ptr<SendBuffer> RoomTransfer::MakeDungeonStatePacket() const
{
	if (!_cleared)
		return PacketSerializer::MAKE_SC_DUNGEON_STATE(Protocol::DUNGEON_STATE_IN_PROGRESS, 0);
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	const long long remainMs = static_cast<long long>(_room._world->dungeonClearExitSec) * 1000 - (nowMs - _clearedAtMs);
	return PacketSerializer::MAKE_SC_DUNGEON_STATE(Protocol::DUNGEON_STATE_CLEARED, static_cast<int>(max<long long>(0, (remainMs + 999) / 1000)));
}

void RoomTransfer::OnBossDead()
{
	if (_room._info.kind != RoomKind::Dungeon || _cleared) return;
	if (--_bossAlive > 0) return;

	// 클리어(D-218): 안에 있는 전원에게 알리고, 서비스가 DungeonClearExitSec 뒤 남은 사람을 마을로 내보낸다. 새로 들어올 수는 없다.
	_cleared = true;
	_clearedAtMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	LOG_INFO("Room", "Room {} 던전 클리어 (안에 {}명)", _room._info.roomId, _room._players.size());
	_room.Broadcast(MakeDungeonStatePacket());
	GWorld->PushJob(&WorldService::OnDungeonCleared, _room._info.roomId);
}

// ---- Room이 쓰는 로딩 대기 목록 처리(CC8 리뷰 ② — 옛 Room::Close·PlayerLeaveRoom 안의 코드를 그대로 옮김) ----
void RoomTransfer::ForceCloseLoading()
{
	for (const auto& [id, entry] : _loading)
		if (shared_ptr<Session> session = entry.player->GetSession())
			session->ForceClose(L"Room: closed with players inside");
}

bool RoomTransfer::RemoveLoading(const shared_ptr<Player>& player)
{
	const auto loadingIt = _loading.find(player->GetId());
	if (loadingIt == _loading.end() || loadingIt->second.player != player) return false;
	_loading.erase(loadingIt);
	return true;
}
