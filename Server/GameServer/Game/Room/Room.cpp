#include "pch.h"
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
#include "DB/DatabaseWorker.h"
#include "Game/Auction/AuctionService.h"

Room::Room(shared_ptr<Timer> timer, HANDLE iocpHandle, RoomInfo info) : _info(std::move(info)), _timer(timer), _jobQueue(make_shared<JobQueue>(iocpHandle)),
	_combatPart(make_unique<RoomCombat>(*this)), _dropsPart(make_unique<RoomDrops>(*this)), _growthPart(make_unique<RoomGrowth>(*this)),
	_npcsPart(make_unique<RoomNpcs>(*this)), _savesPart(make_unique<RoomSaves>(*this)),
	_auctionPart(make_unique<RoomAuction>(*this)), _itemsPart(make_unique<RoomItems>(*this)), _questPart(make_unique<RoomQuest>(*this)), _shopPart(make_unique<RoomShop>(*this)), _tradePart(make_unique<RoomTrade>(*this))
{
	s_alive.fetch_add(1);
}
Room::~Room()
{
	s_alive.fetch_sub(1);
	LOG_DEBUG("Room", "Room {} 소멸", _info.roomId);
}

void Room::Close()
{
	if (_closed.load()) return;

	// 닫기 전에 비어 있어야 한다(WorldService가 안에 있는 사람·들어오는 사람이 0일 때만 닫는다). 남아 있으면 그 접속을 끊는다
	// — 퇴장 잡은 닫힌 방에서도 평소대로 돌아 저장·정리 신호까지 간다.
	if (!_players.empty() || !_loading.empty())
	{
		LOG_ERROR("Room", "Room {}: 플레이어 {}명(로딩 대기 {}명)이 남은 채 닫습니다 — 접속을 끊습니다", _info.roomId, _players.size(), _loading.size());
		for (const auto& [id, player] : _players)
			if (shared_ptr<Session> session = player->GetSession())
				session->ForceClose(L"Room: closed with players inside");
		for (const auto& [id, entry] : _loading)
			if (shared_ptr<Session> session = entry.player->GetSession())
				session->ForceClose(L"Room: closed with players inside");
	}

	_closed.store(true);

	// 몬스터·드랍·장판·NPC를 버린다. 보고 있는 사람이 없으므로 SC_REMOVE_OBJECT는 보내지 않는다. 전역 지표는 여기서 맞춘다.
	const size_t monsterCount = _monsters.size(), dropCount = Drops().Count();
	Metrics::Monsters.fetch_sub(static_cast<int>(monsterCount));
	Metrics::Drops.fetch_sub(static_cast<int>(dropCount));
	for (auto it = _objects.begin(); it != _objects.end();)
	{
		if (_monsters.count(it->first)) it = _objects.erase(it);
		else ++it;
	}
	_monsters.clear();
	Drops().Clear();
	Combat().Clear();
	Npcs().Clear();

	// 잡 큐의 보낼 세션 목록을 모두 내보낸다(Server/CLAUDE.md "송신 묶기" 주의 ②) — 방금 이 방을 떠난 세션이 목록에 남아 있을 수 있다.
	_jobQueue->CloseSendBatch();

	GRoomManager->Remove(_info.roomId);
	LOG_INFO("Room", "Room {}(채널 {}, {} 구역 '{}') 닫음: 남아 있던 몬스터 {}, 드랍 {}", _info.roomId, _info.channel, _info.levelName, _info.area, monsterCount, dropCount);
}

bool Room::InitRoom(bool allowBroken)
{
	// 레벨 수치(부활·포털 재사용 대기 등)는 이 Room 레벨의 WorldTable 행에서 읽는다. 행이 없으면 Room을 돌릴 수 없다.
	_world = DataManager::GetWorldData(_info.levelName);
	if (_world == nullptr)
	{
		LOG_ERROR("Room", "Room {}: WorldTable에 맵 '{}' 행이 없습니다", _info.roomId, _info.levelName);
		return false;
	}
	const bool mapOk = _gameMap.LoadMapData(_info.levelName, _info.area);
	if (!mapOk)
	{
		LOG_ERROR("Room", "Room {}(채널 {}, 맵 '{}'): 맵 초기화(LoadMapData) 중 일부 문제가 발생했습니다.", _info.roomId, _info.channel, _info.levelName);
		if (!allowBroken) return false;
	}
	_gameMap.Init(weak_from_this());

	// 송신 묶기(P1b, D-206): 방 작업 안의 Send는 잡 큐가 모아 세션당 WSASend 1회로 보낸다(JobQueue.h).
	// 큐가 비었는데 아직 보낼 때가 안 된 세션이 남으면 그 시각에 빈 작업을 예약해 깨운다.
	_jobQueue->SetSendBatch(GServerConfig.sendFlushIntervalMs, [weakRoom = weak_from_this()](int delayMs) {
		if (shared_ptr<Room> room = weakRoom.lock())
			room->ReserveJob(static_cast<DWORD>(delayMs), &Room::OnSendWake, Metrics::NowUs() + delayMs * 1000LL);
	});

	// 이 Room 구역의 시작 지점(DG3b). 구역에 시작 지점이 없으면(사냥터) 비어 있다.
	for (int i = 0; i < static_cast<int>(_gameMap.GetPlayerStarts().size()); ++i)
		if (_gameMap.InArea(_gameMap.GetPlayerStarts()[i].Area)) _startIndices.push_back(i);

	// 마커는 레벨 전체가 들어 있다 — 이 Room의 구역 것만 쓴다(GameMap::InArea).
	const auto& monsterSpawns = _gameMap.GetMonsterSpawns();
	int areaSpawnCount = 0;
	for (const MonsterSpawnPoint& spawn : monsterSpawns)
		if (_gameMap.InArea(spawn.Area)) ++areaSpawnCount;
	if (areaSpawnCount == 0)
	{
		// 구역으로 나뉜 레벨의 마을 Room은 스폰이 없는 것이 정상이다.
		if (_info.area.empty())
			LOG_ERROR("Room", "스폰 포인트가 없어 몬스터를 생성할 수 없습니다!");
		else
			LOG_INFO("Room", "Room {}(채널 {}, {} 구역 '{}'): 몬스터 스폰 없음", _info.roomId, _info.channel, _info.levelName, _info.area);
	}
	else
	{
		// 구역 이름이 있는 마커는 SpawnTable의 (맵, 구역) 행이 종류·수·리스폰을 정한다(L3, D-194). 한 구역에 여러 행이면 지점마다 행별 수만큼 섞어 놓는다.
		// 구역 이름이 없는 마커(옛 맵)는 마커의 monsterTemplateId·maxCount를 그대로 쓴다.
		std::map<string, int> zoneCounts;      // 구역 → 놓은 수 (시작 로그용)
		std::set<string> missingZones;
		for (int i = 0; i < static_cast<int>(monsterSpawns.size()); ++i) {
			const MonsterSpawnPoint& spawn = monsterSpawns[i];
			if (!_gameMap.InArea(spawn.Area)) continue;
			if (spawn.ZoneName.empty())
			{
				for (int n = 0; n < max(1, spawn.MaxCount); ++n)
					SpawnMonster(i, spawn.MonsterTemplateId, 0);
				zoneCounts["(마커 값)"] += max(1, spawn.MaxCount);
				continue;
			}
			const vector<SpawnData>& rows = DataManager::GetSpawns(_info.levelName, spawn.ZoneName);
			if (rows.empty())
			{
				// 방은 플레이어가 늘면 실행 중에도 만들어지므로 서버를 멈추지 않고 ERROR만 남긴다(구역마다 한 번).
				if (missingZones.insert(spawn.ZoneName).second)
					LOG_ERROR("Room", "스폰 마커의 구역 '{}' 이 SpawnTable(MapName '{}')에 없어 그 구역은 스폰하지 않습니다", spawn.ZoneName, _info.levelName);
				continue;
			}
			for (const SpawnData& row : rows)
			{
				for (int n = 0; n < row.countPerSpawn; ++n)
					SpawnMonster(i, row.monsterTemplateId, row.respawnMs);
				zoneCounts[spawn.ZoneName] += row.countPerSpawn;
			}
		}
		string summary;
		for (const auto& [zone, count] : zoneCounts)
			summary += (summary.empty() ? "" : ", ") + zone + " " + std::to_string(count);
		LOG_INFO("Room", "Room {}(채널 {}, {} 구역 '{}') 몬스터 스폰: 지점 {}곳, 몬스터 {}마리 ({})", _info.roomId, _info.channel, _info.levelName, _info.area, areaSpawnCount, _monsters.size(), summary);
	}
	
	// 마을 NPC(L4): Npc 마커 + NpcTable
	Npcs().SpawnTownNpcs();

	// 포털 목록(L5): 도착지가 정해지는 포털만 모아 패킷을 한 번 만들어 둔다.
	{
		// 이 Room 구역에 있고 도착지가 이 서버 안(같은 Room, 같은 레벨의 다른 구역 Room, WorldTable에 있는 다른 레벨 — DG3c)인 포털만.
		vector<PortalTriggerPoint> usable;
		vector<Protocol::PortalKind> kinds;
		Protocol::PositionInfo unusedPos;
		string unusedArea;
		for (const PortalTriggerPoint& portal : _gameMap.GetPortalTriggers())
		{
			if (!_gameMap.InArea(portal.Area)) continue;
			const PortalRoute route = ResolvePortalTarget(portal, unusedPos, unusedArea);
			if (route == PortalRoute::SameRoom || route == PortalRoute::OtherRoom)
			{
				usable.push_back(portal);
				kinds.push_back(Protocol::PORTAL_KIND_NORMAL);
			}
			else if (route == PortalRoute::OtherLevel)
			{
				const WorldData* target = DataManager::GetWorldData(portal.TargetMap);
				if (target == nullptr) continue;   // 이 서버가 띄우지 않는 레벨(정거장)
				usable.push_back(portal);
				kinds.push_back(target->isDungeon ? Protocol::PORTAL_KIND_DUNGEON_ENTER
					: (_info.kind == RoomKind::Dungeon ? Protocol::PORTAL_KIND_DUNGEON_EXIT : Protocol::PORTAL_KIND_NORMAL));
			}
		}
		if (!usable.empty())
			_portalListBuffer = PacketSerializer::MAKE_SC_PORTAL_LIST(usable, kinds);
		if (_info.kind == RoomKind::Dungeon && _bossAlive == 0)
			LOG_ERROR("Room", "Room {}: 던전 레벨 '{}' 에 우두머리 스폰(구역 '{}')이 없어 클리어할 수 없습니다", _info.roomId, _info.levelName, ZONE_BOSS);
		LOG_INFO("Room", "Room {} 포털: 마커 {}개 중 쓸 수 있는 것 {}개, 시작 지점 {}곳", _info.roomId, _gameMap.GetPortalTriggers().size(), usable.size(), _startIndices.size());
	}

	long long currentTick = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	Update(currentTick);
	return true;   // 맵을 읽지 못했어도 여기까지 왔으면(allowBroken) 방은 돌고 있다
}

// 시작 마커 z = 지면 + 100cm(캐릭터 중심 높이). 내비메시 보정은 지면 높이를 주므로 캐릭터를 세울 때 이만큼 올린다
static constexpr float START_UP_CM = 100.f;

// 더미 봇의 캐릭터 중심 높이 = 바닥 + 플레이어 캡슐 반높이(BP_Player·BP_MyPlayer CapsuleHalfHeight 96, 메시 Z −88).
// 원격 캐릭터는 중력 없이 받은 z에 그대로 서므로 시작 마커의 +100을 쓰면 4cm 떠 보인다(A5.1). 봇(DummyClient `Bot/BotMovement.cpp` SendMove)과 같은 값
static constexpr float DUMMY_STAND_UP_CM = 96.f;

// [Debug] DummySpawnZone 원 안에서 내비메시 위의 점을 고른다(핫존·시야 경계 시험). 구역이 없거나 다 찼거나 못 찾으면 false
bool Room::PickDummyZonePosition(Protocol::PositionInfo& out)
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
	const float zGuess = _gameMap.GetPlayerStarts().empty() ? 0.f : _gameMap.GetPlayerStarts()[0].Pos.Z;
	if (PickNavPointInCircle(cx, cy, r, zGuess, false, out)) return true;
	LOG_WARN("Room", "DummySpawnZone({},{},{}) 안에서 내비메시 위치를 찾지 못해 무작위 위치에 배치합니다", cx, cy, r);
	return false;
}

bool Room::PickNavPointInCircle(float cx, float cy, float r, float zGuess, bool avoidSafe, Protocol::PositionInfo& out)
{
	NavmeshManager* nav = _gameMap.GetNavManager();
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
		if (avoidSafe && (_gameMap.IsInSafeZone(out.x(), out.y()) || _gameMap.IsInOtherAreaZone(out.x(), out.y()))) continue;
		return true;
	}
	return false;
}

bool Room::PickDummySpreadPosition(Protocol::PositionInfo& out)
{
	NavmeshManager* nav = _gameMap.GetNavManager();
	if (nav == nullptr) return false;

	if (_info.kind == RoomKind::Town)
	{
		// 마을: 이 구역 안전 구역 원 안. 원이 벽 밖 땅에 걸칠 수 있으므로 이 구역 시작 지점에서 길이 이어지는 점만 쓴다.
		const PlayerStartPoint* start = nullptr;
		for (const PlayerStartPoint& p : _gameMap.GetPlayerStarts())
			if (_gameMap.InArea(p.Area)) { start = &p; break; }
		vector<const SafeZonePoint*> zones;
		for (const SafeZonePoint& z : _gameMap.GetSafeZones())
			if (_gameMap.InArea(z.Area)) zones.push_back(&z);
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
	for (const MonsterSpawnPoint& sp : _gameMap.GetMonsterSpawns())
		if (_gameMap.InArea(sp.Area) && !_gameMap.IsInSafeZone(sp.Pos.X, sp.Pos.Y)) spawns.push_back(&sp);
	if (spawns.empty()) return false;
	const size_t spawnIndex = _dummySpreadSeq++ % spawns.size();
	const MonsterSpawnPoint& sp = *spawns[spawnIndex];
	if (!PickNavPointInCircle(sp.Pos.X, sp.Pos.Y, sp.SpawnRadius + SPREAD_EXTRA_CM, sp.Pos.Z, true, out)) return false;
	CountDummySpread(spawnIndex, spawns.size());
	return true;
}

void Room::CountDummySpread(size_t index, size_t pointCount)
{
	if (_dummySpreadCount.size() != pointCount) _dummySpreadCount.assign(pointCount, 0);
	++_dummySpreadCount[index];
	int total = 0;
	for (int c : _dummySpreadCount) total += c;
	if (total % 50 != 0) return;
	const auto [lo, hi] = minmax_element(_dummySpreadCount.begin(), _dummySpreadCount.end());
	LOG_INFO("Room", "Room {}({}) 더미 분산 배치 {}명: 지점 {}곳, 지점별 {}~{}명", _info.roomId, _info.area, total, pointCount, *lo, *hi);
}

// [Debug] ViewAudit: 플레이어마다 방 안의 모든 캐릭터와의 실제 수평 거리를 직접 계산해(전수 검사 = 정답) 시야 목록과 비교한다.
// 거리 <= R 인데 시야에 없으면 누락, 거리 > R+H 인데 시야에 있으면 초과. R < 거리 <= R+H 는 어느 쪽이어도 정상(히스테리시스).
void Room::AuditViews()
{
	static atomic<int> warned = 0;   // 처음 몇 건만 로그로 남긴다
	const float r = _gameMap.GetViewRadius();
	const float rOut = r + _gameMap.GetViewHysteresis();

	long long must = 0, missing = 0, mustNot = 0, extra = 0;
	for (const auto& [viewerId, viewer] : _players)
	{
		const Protocol::PositionInfo& vp = viewer->GetPosition();
		const vector<int>& viewList = viewer->_viewList;
		for (const auto& [targetId, target] : _objects)
		{
			if (targetId == viewerId) continue;
			const Protocol::PositionInfo& tp = target->GetPosition();
			const float dist = sqrtf((tp.x() - vp.x()) * (tp.x() - vp.x()) + (tp.y() - vp.y()) * (tp.y() - vp.y()));
			const bool inView = find(viewList.begin(), viewList.end(), targetId) != viewList.end();

			const char* kind = nullptr;
			if (dist <= r) { ++must; if (!inView) { ++missing; kind = "누락"; } }
			else if (dist > rOut) { ++mustNot; if (inView) { ++extra; kind = "초과"; } }

			if (kind && warned.fetch_add(1) < 10)
				LOG_WARN("ViewAudit", "{}: 플레이어 {} → 대상 {} 거리 {:.0f}cm (R {:.0f}, R+H {:.0f})", kind, viewerId, targetId, dist, r, rOut);
		}
	}
	Metrics::ViewAuditMust.fetch_add(must);
	Metrics::ViewAuditMissing.fetch_add(missing);
	Metrics::ViewAuditMustNot.fetch_add(mustNot);
	Metrics::ViewAuditExtra.fetch_add(extra);
}

void Room::OnSendWake(long long dueUs)
{
	Metrics::SendWakeLate.Add(max<long long>(0, Metrics::NowUs() - dueUs));
}

void Room::Update(long long elapsedTime)
{
	if (_closed.load()) return;   // 닫힌 방은 틱을 다시 예약하지 않는다(DG3c)
	long long currentTick = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	ReserveJob(100, &Room::Update, currentTick);

	float dt = (currentTick - elapsedTime) / 1000.f;
	// 예정 간격(100ms)보다 얼마나 늦게 틱이 돌았는지 기록한다. 첫 틱(InitRoom에서 직접 호출)은 제외한다.
	if (elapsedTime != currentTick)
	{
		const long long lateUs = max<long long>(0, (currentTick - elapsedTime - 100) * 1000);
		Metrics::TickLate.Add(lateUs);
		Metrics::TickLateByKind[static_cast<int>(_info.kind)].Add(lateUs);

		// 틱 지연 분해(A5.4a): 예정 시각(직전 틱 시작 + 100ms) → 타이머가 큐에 넣음 → 실행 시작
		if (const Job* job = JobQueue::CurrentJob())
		{
			const long long dueUs = (elapsedTime + 100) * 1000;
			const long long startUs = JobQueue::NowUs();
			Metrics::TickTimerLate.Add(max<long long>(0, job->_enqueueUs - dueUs));
			Metrics::TickQueueWait.Add(max<long long>(0, startUs - job->_enqueueUs));
			Metrics::TickJobsAhead.Add(job->_aheadAtPush);
		}
		if (!_players.empty())
			Metrics::TickMoves.Add(_movesSinceTick);
	}
	_movesSinceTick = 0;

	// 서버가 멈췄다 재개되는 등 틱 간격이 비정상이면 한 번에 큰 이동이 일어나지 않게 기본 간격으로 대체한다.
	if (dt <= 0.f || dt > 0.5f) dt = 0.1f;

	const auto bodyStart = chrono::steady_clock::now();
	for (const auto& object : _objects) {
		object.second->Update(dt);
	}
	Combat().UpdateZones();
	// 투사체는 ProjectileTick(33ms)이 따로 돈다(FP1 D-288)
	Combat().UpdateAims(currentTick);
	{
		const long long bodyUs = chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now() - bodyStart).count();
		Metrics::TickBody.Add(bodyUs);
		Metrics::TickBodyByKind[static_cast<int>(_info.kind)].Add(bodyUs);
	}

	// 1초(10틱)마다 플레이어별 시야 인원을 표본으로 남긴다(지표용, 틱 본문 시간에는 넣지 않음).
	if (++_tickCount % 10 == 0)
	{
		if (GServerConfig.viewAudit) AuditViews();
		Growth().UpdateRegen(currentTick);
		Saves().UpdateSaves(currentTick);
		Trade().UpdateTrades(currentTick);
		if (!_loading.empty()) UpdateLoading(currentTick);

		const int nodes = _gameMap.GetAoi().NodeCount(), depth = _gameMap.GetAoi().MaxDepth();
		int prev = Metrics::AoiNodes.load();
		while (nodes > prev && !Metrics::AoiNodes.compare_exchange_weak(prev, nodes)) {}
		prev = Metrics::AoiDepth.load();
		while (depth > prev && !Metrics::AoiDepth.compare_exchange_weak(prev, depth)) {}

		for (const auto& [id, player] : _players)
		{
			long long viewPlayers = 0;
			for (int viewId : player->_viewList)
				if (_players.count(viewId)) ++viewPlayers;
			Metrics::ViewPlayers.Add(viewPlayers);
			Metrics::ViewObjects.Add(static_cast<long long>(player->_viewList.size()));
		}
	}
}

bool Room::AddObject(shared_ptr<GameObject> object)
{
	int objectId = object->GetId();

	auto [it, success] = _objects.emplace(objectId, object);
	if (!success) {
		LOG_ERROR("Room", "AddObject: 이미 있는 오브젝트 id {}", objectId);
		return false;
	}
	object->SetOwnerRoom(shared_from_this());

	// 플레이어의 자리는 부르는 쪽이 먼저 정한다(처음 입장 = PlaceNewPlayer, Room 이동 = PlayerArriveRoom — DG3b).
	Protocol::PositionInfo currentPos = object->GetPosition();

	if (_gameMap.IsOutOfBounds(currentPos))
	{
		LOG_WARN("Room", "오브젝트 스폰 위치가 맵(NavMesh) 바깥이거나 바닥이 없습니다! ID: {}, {}, {}, {}",
			objectId, currentPos.x(), currentPos.y(), currentPos.z());
	}

	object->SetPosition(currentPos);

	return true;
}

bool Room::RemoveObject(int objectId)
{
	return _objects.erase(objectId) > 0;
}

void Room::PlayerEnterRoom(shared_ptr<Player> player)
{
	// 입장 배정(WorldService::EnterWorld)과 이 잡 사이에 세션이 끊겼으면 들이지 않는다. 끊긴 세션의 OnDisconnected는
	// 아직 방에 없던 플레이어라 퇴장 잡을 넣지 않았을 수 있으므로, 여기서 들이면 유령 플레이어가 된다(감사 F1·F2).
	shared_ptr<GameSession> enterSession = player->GetSession();
	if (enterSession == nullptr || false == enterSession->IsConnected()) {
		LOG_DEBUG("Room", "Player[{}] Enter 취소: 세션 끊김", player->GetId());
		Saves().NotifyClosedIfDone(player);
		return;
	}

	PlaceNewPlayer(player);
	if (false == AddObject(player)) {
		// 같은 id가 이미 방에 있다(세션 id는 유일해 일어나지 않아야 한다). 어느 방에도 없는 채 접속만 남지 않게 끊는다 — 퇴장 잡이 정리 신호를 보낸다.
		enterSession->ForceClose(L"Room: AddObject failed");
		return;
	}

	if (_players.emplace(player->GetId(), player).second)
		_playerCount.fetch_add(1);
	player->roomMove = {};

	// 이동 검증 상태: 예산 0에서 시작해 시간이 지나면 모인다.
	player->moveGuard = {};
	player->moveGuard.lastAccrueMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	// 조준 상태도 새로 시작한다(seq는 클라이언트 값이라 그대로 둔다).
	player->SetSkillAim(nullptr, player->moveGuard.lastAccrueMs);
	player->deadAtMs = 0;
	player->portalCooldown.Reset(0);

	// 주기 저장 시각(A2.5): 입장 시각 + 간격에 id로 흩어 같은 틱에 몰리지 않게 한다.
	const long long saveIntervalMs = static_cast<long long>(GServerConfig.playerSaveIntervalSec) * 1000;
	player->nextProgressSaveMs = player->moveGuard.lastAccrueMs + saveIntervalMs + (player->GetId() % GServerConfig.playerSaveIntervalSec) * 1000LL;
	player->progressSaveRetries = 0;

	LOG_DEBUG("Room", "Client[{}] Enter Room", player->GetId());

	enterSession->Send(PacketSerializer::MAKE_SC_ADD_OBJECT_SELF(player));

	// 포털 목록(L5): 지금 쓸 수 있는(도착지가 정해지는) 포털만 본인에게 한 번. 목록은 InitRoom에서 만들어 둔다.
	if (_portalListBuffer != nullptr)
		enterSession->Send(_portalListBuffer);

	// 인벤토리(A3.3): 본인에게 전체를 한 번 보낸다. 더미 봇은 아이템 요청이 모두 거부되므로 보내지 않는다(D-164).
	if (!player->isDummy)
	{
		enterSession->Send(PacketSerializer::MAKE_SC_INVENTORY(player->inventory, player->GetGold(), player->quickSlots));
		// 퀘스트(Q1): 받은 퀘스트 전부를 한 번(비어 있어도 보낸다). Room을 옮길 때(FinishArrive)는 다시 보내지 않는다.
		enterSession->Send(PacketSerializer::MAKE_SC_QUEST_LIST(player));
		// 수령함 알림(D-262): 접속하지 않은 동안 팔리거나 만료된 것이 있으면 한 번 알린다.
		if (player->hasMailAtLogin)
		{
			player->hasMailAtLogin = false;
			Metrics::MailNotices.fetch_add(1);
			enterSession->Send(PacketSerializer::MAKE_SC_MAIL_NOTICE(Protocol::MAIL_KIND_NONE, 0, 0, 0, 0));
		}
		// 로그인 때 비운 액티브 칸(쓸 수 없는 종류)이 있으면 DB에서도 지운다.
		Saves().RequestQuickSlotSave(player);

		// 로그인 때 메모리에서 인벤토리로 내린 장착 행을 DB에도 반영한다. 끝날 때까지 이 플레이어의 다른 아이템 요청은 BUSY.
		if (!player->pendingEquipFix.empty())
		{
			DB_ItemOp fix;
			fix.kind = ItemOpKind::LoginFix;
			for (const auto& [dbId, slot] : player->pendingEquipFix)
			{
				fix.demoteDbIds.push_back(dbId);
				fix.demoteSlots.push_back(slot);
			}
			Items().StartItemOp(player, fix);
		}
	}

	// 맵 등록 및 시야 동기화
	ViewUpdate result = _gameMap.EnterMap(player->GetId(), player->GetPosition());
	if (!result.entered.empty()) {
		UpdateView(player, result);
	}

	// 주변 바닥 드랍(A3.4)
	player->dropView.clear();
	Drops().UpdateDropView(player);

	// 주변 마을 NPC(L4)
	player->npcView.clear();
	Npcs().UpdateNpcView(player);
}

void Room::PlayerLeaveRoom(shared_ptr<Player> player)
{
	LOG_DEBUG("Room", "Player[{}] Leave", player->GetId());

	int playerId = player->GetId();

	// 입장 잡보다 퇴장 잡이 먼저 실행됐거나(입장 잡은 세션 끊김을 보고 취소됨) 중복 퇴장이면 정리할 것이 없다.
	if (nullptr == Id2Player(playerId)) {
		// Room 이동으로 이미 다른 Room에 넘어갔다면(퇴장 잡이 옛 Room 큐에 들어온 경우) 그 Room이 정리한다 — 이 플레이어의 필드는 소유 Room 잡에서만 만진다(DG3b).
		// 도착 Room 큐에는 들어오기 잡이 먼저 들어 있어, 정리는 그 뒤에 그 Room 스레드 한 곳에서 일어난다.
		const shared_ptr<Room> owner = player->GetCurrentRoom();
		if (owner != nullptr && owner.get() != this)
		{
			LOG_DEBUG("Room", "Player[{}] Leave: Room {} 로 넘어감 → 퇴장 잡 전달", playerId, owner->GetRoomId());
			owner->PushJob(&Room::PlayerLeaveRoom, player);
			return;
		}
		// 로딩 대기 중에 끊겼다(DG3c): 목록에서 빼고, 떠난 Room이 하지 않은 마지막 저장을 여기서 요청한다.
		if (const auto loadingIt = _loading.find(playerId); loadingIt != _loading.end() && loadingIt->second.player == player)
		{
			LOG_DEBUG("Room", "Player[{}] Leave: 로딩 대기 중 끊김", playerId);
			_loading.erase(loadingIt);
			Metrics::RoomMoveCanceled.fetch_add(1);
			Saves().RequestProgressSave(player);
			Saves().RequestQuickSlotSave(player);
			Quest().RequestQuestSave(player);
			Saves().NotifyClosedIfDone(player);
			return;
		}
		LOG_DEBUG("Room", "Player[{}] Leave: 방에 없음(입장 취소·중복 퇴장)", playerId);
		Saves().NotifyClosedIfDone(player);
		return;
	}

	// 대기·이동 표시 중에 끊겼으면 이동을 취소한다(서비스의 응답은 "방에 없음"을 보고 버려진다).
	if (player->roomMove.Active())
	{
		Metrics::RoomMoveCanceled.fetch_add(1);
		player->roomMove = {};
	}
	player->ejectPending = false;

	ViewUpdate result = _gameMap.LeaveMap(playerId, player->_viewList);
	if (!result.leaved.empty()) {
		UpdateView(player, result);
	}


	if (false == RemoveObject(playerId)) {
		LOG_ERROR("Room", "LeaveRoom: 방에 없는 플레이어 id {}", playerId);
	}

	if (_players.erase(playerId) > 0)
		_playerCount.fetch_sub(1);

	// 거래 중이었다면 취소한다(A4.1). 확정 중(DB 결과 대기)이면 그대로 두고 결과 처리가 남은 쪽에만 반영한다.
	Trade().CancelTradeOf(player, Protocol::TRADE_RESULT_DISCONNECTED);

	// 드랍 시야는 목록만 비운다(나가는 클라이언트에는 보낼 것이 없다).
	player->dropView.clear();
	player->npcView.clear();

	// 조준 중이었다면 상태만 지운다(SC_REMOVE_OBJECT로 다른 사람의 표시는 사라진다).
	if (player->IsSkillAiming())
		player->SetSkillAim(nullptr, chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count());

	// 나갈 때의 진행 상황을 저장한다(A2.5). 진행 중인 저장이 있으면 OnProgressSaved가 이어서 최신 값으로 저장한다.
	Saves().RequestProgressSave(player);
	// 액티브 칸도 저장에 실패해 남은 것이 있으면 다시 보낸다(A3.6).
	Saves().RequestQuickSlotSave(player);
	// 퀘스트 처치 진행도 이동 중이라 미뤘거나 저장에 실패해 남은 것이 있으면 보낸다(Q1).
	Quest().RequestQuestSave(player);

	// 보낸 DB 작업이 없으면 바로, 있으면 결과가 올 때(OnItemOpDone·OnProgressSaved·OnQuickSlotsSaved·OnQuestSaved) 접속 목록에서 빼게 한다.
	Saves().NotifyClosedIfDone(player);
}

void Room::SetPlayerParty(shared_ptr<Player> player, int partyId, uint32_t seq)
{
	if (player == nullptr) return;

	// Player의 필드는 소유 Room 잡에서만 만진다(DG3b). 서비스가 알림을 넣은 뒤 Room을 옮겼으면 그 Room으로 넘긴다.
	const shared_ptr<Room> owner = player->GetCurrentRoom();
	if (owner != nullptr && owner.get() != this)
	{
		owner->PushJob(&Room::SetPlayerParty, player, partyId, seq);
		return;
	}

	// 넘기는 동안 더 새 알림이 먼저 적용됐으면 버린다.
	if (seq <= player->partySeq) return;
	player->partySeq = seq;
	player->partyId = partyId;
	LOG_DEBUG("Party", "Player[{}] partyId={} (Room {})", player->GetId(), partyId, _info.roomId);
}

void Room::PlayerMove(shared_ptr<Player> player, Protocol::PositionInfo position, uint32_t correctionSeq)
{
	++_movesSinceTick;   // 받은 이동 작업 수(버리는 것 포함 — 큐를 차지한 작업 수를 본다, A5.4a)
	if (nullptr == Id2Player(player->GetId()))
		return;
	// Room 이동 표시 중의 요청은 버린다(DG3b). 도착하면 SC_ROOM_CHANGE의 위치·보정 순번으로 다시 맞춰진다.
	if (player->roomMove.transfer)
		return;

	// 사망 중 이동은 조용히 버린다(A2.4, D-149). 보정을 보내지 않는다 — 클라이언트도 입력을 막고, 부활 때 SC_REVIVE로 위치를 맞춘다.
	if (player->GetStat().IsDead())
	{
		Metrics::MoveDroppedDead.fetch_add(1);
		return;
	}

	Player::MoveGuard& guard = player->moveGuard;

	// 1) 마지막 보정을 받기 전에 보낸 이동이다. 이미 보정 위치로 되돌렸으니 조용히 버린다(보정이 연쇄되지 않게).
	if (correctionSeq != guard.correctionSeq)
	{
		Metrics::MoveDroppedStale.fetch_add(1);
		return;
	}

	const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);   // 서버 시작 때 존재를 확인했다
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();

	// 2) 너무 잦은 이동 패킷은 처리하지 않는다(내비메시 검사 비용 보호). 다음 패킷이 그만큼의 거리를 함께 가져온다.
	if (nowMs - guard.lastRecvMs < rule->minMoveIntervalMs)
	{
		Metrics::MoveDroppedRate.fetch_add(1);
		return;
	}
	guard.lastRecvMs = nowMs;

	const Protocol::PositionInfo currentPos = player->GetPosition();

	// 이동을 거부하고 본인에게 서버 위치를 보낸다. 클라이언트는 그 위치로 돌아가고 이후 이동에 새 순번을 싣는다.
	auto reject = [&]() {
		++guard.correctionSeq;
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_MOVE_OBJECT(player, guard.correctionSeq));
	};

	// 3) 숫자가 아닌 값
	if (!std::isfinite(position.x()) || !std::isfinite(position.y()) || !std::isfinite(position.z()) || !std::isfinite(position.yaw()) ||
		!std::isfinite(position.v_x()) || !std::isfinite(position.v_y()) || !std::isfinite(position.v_z()))
	{
		Metrics::MoveRejectInvalid.fetch_add(1);
		reject();
		return;
	}

	// 4) 속도: 경과 시간 × 이동 속도 × 허용 배율만큼 예산이 모이고(상한 = BudgetMs 분량), 이동 거리만큼 쓴다.
	//    지연으로 패킷이 몰려 와도 평균 속도가 맞으면 통과한다.
	//    스킬 조준 중이면 속도 상한에 AimMoveSpeedMul이 곱해진다(MC4.2d-1).
	player->AccrueMoveBudget(nowMs, *rule);
	const float maxSpeed = player->GetMoveSpeedLimit(*rule);

	const float dx = position.x() - currentPos.x(), dy = position.y() - currentPos.y();
	const float dist = sqrtf(dx * dx + dy * dy);
	// 이동 잠금 중에는 패킷마다 인정하는 여유(ServerMoveSlackCm)를 주지 않는다. 잠금 시작 때 남긴 예산(ServerMoveLockSlackCm)이 전부다.
	const float slack = player->IsMoveLocked(nowMs) ? 0.f : rule->moveSlackCm;
	if (dist > guard.budgetCm + slack)
	{
		Metrics::MoveRejectSpeed.fetch_add(1);
		reject();
		return;
	}

	// 5) 지형: 현재 위치에서 목표까지 내비메시 위로 막힘 없이 갈 수 있어야 한다(경계 밖 ServerNavToleranceCm까지 허용).
	if (dist > 0.f && !_gameMap.CanMove(currentPos, position, rule->navToleranceCm))
	{
		Metrics::MoveRejectNav.fetch_add(1);
		reject();
		return;
	}

	guard.budgetCm = max(0.f, guard.budgetCm - dist);
	Metrics::MoveAccepted.fetch_add(1);

	// 다른 클라이언트의 외삽에 쓰이는 속도는 허용 속도로 자른다.
	const float speed2D = sqrtf(position.v_x() * position.v_x() + position.v_y() * position.v_y());
	if (speed2D > maxSpeed)
	{
		const float s = maxSpeed / speed2D;
		position.set_v_x(position.v_x() * s);
		position.set_v_y(position.v_y() * s);
	}

	player->SetPosition(position);

	QueueMove(static_pointer_cast<Character>(player));   // 다른 사람에게는 이동 묶음으로(P2, D-307)

	ViewUpdate result = _gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->_viewList);

	if (!result.entered.empty() || !result.leaved.empty()) {
		UpdateView(player, result);
	}

	Drops().UpdateDropView(player);
	Npcs().UpdateNpcView(player);

	// 거래 중이면 상대와의 거리를 본다(A4.1): TradeRangeCm을 넘으면 취소. 거리 안 이동은 허용한다. 확정 중이면 DB 결과를 기다린다.
	if (player->tradeId != 0)
	{
		const TradeSession* trade = Trade().FindTrade(player);
		if (trade != nullptr && trade->phase != Protocol::TRADE_PHASE_CONFIRMING && !Trade().IsTradeRangeOk(*trade))
			Trade().EndTrade(trade->id, Protocol::TRADE_RESULT_TOO_FAR);
	}
}

void Room::PlayerPing(shared_ptr<Player> player, long long clientTime)
{
	if (shared_ptr<Session> session = player->GetSession())
		session->Send(PacketSerializer::MAKE_SC_PONG(clientTime));
}

void Room::PlayerRevive(shared_ptr<Player> player)
{
	if (player == nullptr || Id2Player(player->GetId()) == nullptr) return;
	if (player->roomMove.Active()) return;   // 이미 이동 대기·이동 중(중복 부활 요청 포함 — DG3b)

	const WorldData* world = _world;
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
	if (_info.kind == RoomKind::Field && !_info.area.empty())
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
	if (_info.area.empty())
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
	BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_REVIVE(player, guard.correctionSeq), true);

	ViewUpdate result = _gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->_viewList);
	if (!result.entered.empty() || !result.leaved.empty())
		UpdateView(player, result);

	Drops().UpdateDropView(player);
	Npcs().UpdateNpcView(player);
}

PortalRoute Room::ResolvePortalTarget(const PortalTriggerPoint& portal, Protocol::PositionInfo& outPos, string& outArea) const
{
	// 다른 레벨로 가는 포털(던전 입구·던전 출구·정거장). 도착 Room과 자리는 서비스와 도착 Room이 정한다(DG3c) — 받을지는 부르는 쪽이 WorldTable로 본다.
	if (portal.TargetMap != _info.levelName) return PortalRoute::OtherLevel;

	// 도착 마커는 다른 구역에 있을 수 있다(마커 목록은 레벨 전체).
	const PortalTriggerPoint* target = _gameMap.FindPortal(portal.TargetPointId);
	if (target == nullptr || target->PointId == portal.PointId) return PortalRoute::None;

	outPos.set_x(target->Pos.X);
	outPos.set_y(target->Pos.Y);
	outPos.set_z(target->Pos.Z);
	outArea = target->Area;
	return _gameMap.InArea(target->Area) ? PortalRoute::SameRoom : PortalRoute::OtherRoom;
}

void Room::PlayerUsePortal(shared_ptr<Player> player, int portalId)
{
	if (player == nullptr || Id2Player(player->GetId()) == nullptr) return;
	if (player->roomMove.Active()) return;   // 이미 이동 대기·이동 중(같은 요청이 또 옴 — DG3b)

	const WorldData* world = _world;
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
	else if ((portal = _gameMap.FindPortal(portalId)) == nullptr || !_gameMap.InArea(portal->Area)) reason = "no-portal";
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
		BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_SKILL_AIM(player->GetId(), 0, false, 0));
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
	BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_TELEPORT(player, guard.correctionSeq), true);

	ViewUpdate result = _gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->_viewList);
	if (!result.entered.empty() || !result.leaved.empty())
		UpdateView(player, result);

	Drops().UpdateDropView(player);
	Npcs().UpdateNpcView(player);

	// 거래 중이면 상대와의 거리를 본다(PlayerMove와 같음): TradeRangeCm을 넘으면 취소. 확정 중이면 DB 결과를 기다린다.
	if (player->tradeId != 0)
	{
		const TradeSession* trade = Trade().FindTrade(player);
		if (trade != nullptr && trade->phase != Protocol::TRADE_PHASE_CONFIRMING && !Trade().IsTradeRangeOk(*trade))
			Trade().EndTrade(trade->id, Protocol::TRADE_RESULT_TOO_FAR);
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

Protocol::PositionInfo Room::PickStartPosition()
{
	Protocol::PositionInfo pos;
	const vector<PlayerStartPoint>& starts = _gameMap.GetPlayerStarts();
	if (starts.empty()) return pos;

	// 이 구역에 시작 지점이 없으면(잘못된 배치) 레벨의 첫 지점을 쓴다.
	const PlayerStartPoint& start = _startIndices.empty() ? starts[0] : starts[_startIndices[_nextStart++ % _startIndices.size()]];
	pos.set_x(start.Pos.X);
	pos.set_y(start.Pos.Y);
	pos.set_z(start.Pos.Z);
	pos.set_yaw(start.Pos.Yaw);
	if (_info.area.empty()) return pos;   // 구역이 없는 Room(옛 맵): 마커 자리 그대로

	// 마커 중심에서 반경 3m 안의 걷는 자리. 마커 z는 지면 + 100cm이고 내비메시 보정은 지면 높이를 주므로 같은 만큼 올린다.
	constexpr float START_SCATTER_CM = 300.f;
	NavmeshManager* nav = GetNavManager();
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

void Room::PlaceNewPlayer(const shared_ptr<Player>& player)
{
	const bool placeAsDummy = player->isDummy || player->isLoadBot;   // 부하 시험 계정도 더미처럼 배치(A5.2, D-297)
	if (_gameMap.GetPlayerStarts().empty() && !placeAsDummy) return;   // 시작 지점이 없는 맵: 지금 위치 그대로(기존 동작)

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
		else if (GServerConfig.dummyRoom == "spread" && !_info.area.empty() && _info.kind != RoomKind::Dungeon && PickDummySpreadPosition(dummyPos))
			picked = true;   // 마을·사냥터에 고르게(A5.1, D-292). 못 찾으면 아래 기존 규칙
		else if (_info.area.empty() || _info.kind != RoomKind::Town)
		{
			for (int i = 0; i < 20; ++i)
			{
				dummyPos = _gameMap.GetNavManager()->GetRandomPosition();
				if (!_gameMap.IsInOtherAreaZone(dummyPos.x(), dummyPos.y())) break;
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

void Room::BeginMove(const shared_ptr<Player>& player, Player::MoveReason reason, const MoveRequest& request, const Protocol::PositionInfo* destPos)
{
	Player::RoomMoveState& move = player->roomMove;
	if (move.Active()) return;

	// 확정 전의 거래는 지금 취소한다 — 대기하는 동안 상대의 확정으로 DB 작업이 새로 시작되지 않게(확정 중이면 그대로 두고 결과를 기다린다).
	Trade().CancelTradeOf(player, Protocol::TRADE_RESULT_MOVED);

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

void Room::TryAdvanceMove(const shared_ptr<Player>& player)
{
	if (player == nullptr || !player->roomMove.waiting) return;
	if (!IsInRoom(player)) return;   // 그 사이 접속 해제로 나갔다(퇴장이 이동 상태를 지웠다)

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
	GWorld->PushJob(&WorldService::RequestMove, player, shared_from_this(), player->channel, player->roomMove.request);
}

void Room::CancelMove(const shared_ptr<Player>& player, Protocol::MoveResult notify)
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
		if (IsInRoom(player) && session != nullptr && session->IsConnected())
			EjectPlayer(player);
	}
}

void Room::UpdateMoves(long long nowMs)
{
	// CancelMove → EjectPlayer가 이동 상태를 다시 켤 수 있지만 _players 자체는 바뀌지 않는다.
	for (const auto& [id, player] : _players)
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

void Room::EjectPlayer(shared_ptr<Player> player)
{
	// 방에 없으면(이미 나갔거나, 아직 로딩 대기 중이거나, 접속이 끝남) 할 일이 없다 — 로딩을 마치면 서비스가 다시 본다(WorldService::OnPlayerMoved).
	if (player == nullptr || !IsInRoom(player)) return;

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
	LOG_DEBUG("RoomMove", "내보내기 player={} Room {} -> 마을", player->GetId(), _info.roomId);
	BeginMove(player, Player::MoveReason::Eject, request, nullptr);
}

void Room::EjectAll()
{
	// BeginMove는 _players를 바꾸지 않는다(떠나기는 서비스의 응답 잡에서).
	for (const auto& [id, player] : _players)
		EjectPlayer(player);
}

void Room::OnMoveResolved(shared_ptr<Player> player, MoveGrant grant)
{
	// 가지 못하게 되면 서비스가 잡아 둔 인스턴스 자리를 돌려준다(자리가 남으면 그 인스턴스가 닫히지 않는다).
	auto releaseSeat = [&]() {
		if (grant.instanceId != 0 && player != nullptr)
			GWorld->PushJob(&WorldService::OnMoveAborted, player->GetId(), grant.instanceId);
	};

	if (player == nullptr || !IsInRoom(player)) { releaseSeat(); return; }   // 그 사이 접속 해제로 나갔다
	if (!player->roomMove.transfer) { releaseSeat(); return; }

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || !session->IsConnected())
	{
		// 퇴장 잡이 뒤따라온다 — 여기서는 이동만 취소한다.
		releaseSeat();
		CancelMove(player, Protocol::MOVE_RESULT_NONE);
		return;
	}
	if (grant.dest == nullptr || grant.dest.get() == this)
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
	ViewUpdate result = _gameMap.LeaveMap(playerId, player->_viewList);
	if (!result.leaved.empty())
		UpdateView(player, result);
	player->_viewList.clear();

	if (false == RemoveObject(playerId))
		LOG_ERROR("RoomMove", "방에 없는 플레이어 id {}", playerId);
	if (_players.erase(playerId) > 0)
		_playerCount.fetch_sub(1);

	Trade().CancelTradeOf(player, Protocol::TRADE_RESULT_MOVED);   // BeginMove에서 이미 끝냈다(남아 있을 수 없지만 안전하게)
	player->dropView.clear();
	player->npcView.clear();
	if (player->IsSkillAiming())
		player->SetSkillAim(nullptr, chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count());
	player->ejectPending = false;   // 이 방을 떠난다 — 미뤄 둔 내보내기는 필요 없다
	// 레벨이 바뀌면 도착 Room이 클라이언트의 로딩을 기다린다(DG3c).
	player->roomMove.crossLevel = grant.dest->GetInfo().levelName != _info.levelName;

	LOG_DEBUG("RoomMove", "player={} Room {} -> Room {}", playerId, _info.roomId, grant.dest->GetRoomId());

	// 소유 Room을 먼저 바꾸고 들어오기 잡을 넣는다(WorldService::EnterWorld와 같은 순서) — 이 뒤에 끊긴 세션의 퇴장 잡은 도착 Room으로 간다.
	// 이 줄 뒤로 이 Room은 이 플레이어의 필드를 만지지 않는다.
	player->SetOwnerRoom(grant.dest);
	if (GServerConfig.moveHandoffDelayMs > 0)
		grant.dest->ReserveJobAlways(static_cast<DWORD>(GServerConfig.moveHandoffDelayMs), &Room::PlayerArriveRoom, player);
	else
		grant.dest->PushJob(&Room::PlayerArriveRoom, player);

	// 파티장의 던전 입장: 같은 방의 파티원도 그 인스턴스로 보낸다(D-218). 멀리 있어도, 전투·거래 중이어도, 죽어 있어도 간다.
	// 이미 다른 이동 중인 사람과 끝나지 않은 DB 작업이 시한(MoveWaitTimeoutMs)을 넘긴 사람은 남는다(나중에 입구에서 합류).
	for (const int followerId : grant.followers)
	{
		const shared_ptr<Player> follower = Id2Player(followerId);
		if (follower == nullptr || follower->roomMove.Active()) continue;
		const shared_ptr<GameSession> followerSession = follower->GetSession();
		if (followerSession == nullptr || !followerSession->IsConnected()) continue;

		MoveRequest request;
		request.kind = MoveRequest::Kind::Instance;
		request.instanceId = grant.instanceId;
		BeginMove(follower, Player::MoveReason::Follow, request, nullptr);
	}
}

Protocol::PositionInfo Room::PickPositionNearPortal(const PortalTriggerPoint& portal)
{
	Protocol::PositionInfo pos;
	pos.set_x(portal.Pos.X);
	pos.set_y(portal.Pos.Y);
	pos.set_z(portal.Pos.Z);

	// 반경 바로 밖의 고리(반경 + 50 ~ 250cm) 안에서 걷는 자리. 마커 z는 지면 + 100cm이고 내비메시 보정은 지면 높이를 주므로 같은 만큼 올린다.
	constexpr float RING_MIN_CM = 50.f, RING_MAX_CM = 250.f, UP_CM = 100.f;
	NavmeshManager* nav = GetNavManager();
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
		if (_gameMap.IsInOtherAreaZone(candidate.x(), candidate.y())) continue;   // 다른 구역 Room의 땅
		pos.set_x(candidate.x());
		pos.set_y(candidate.y());
		pos.set_z(candidate.z() + UP_CM);
		break;
	}
	return pos;
}

void Room::PlayerArriveRoom(shared_ptr<Player> player)
{
	if (player == nullptr) return;
	if (player->GetCurrentRoom().get() != this)
	{
		LOG_ERROR("RoomMove", "들어오기: 플레이어 {} 의 소유 Room이 이 Room({})이 아닙니다", player->GetId(), _info.roomId);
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
		Saves().RequestProgressSave(player);
		Saves().RequestQuickSlotSave(player);
		Quest().RequestQuestSave(player);   // 대기 중 미룬 퀘스트 진행도 여기서 저장(CL1 리뷰 S1)
		Saves().NotifyClosedIfDone(player);
		return;
	}
	if (_closed.load())
	{
		// 서비스는 들어오는 사람이 있는 인스턴스를 닫지 않는다. 왔다면 자리 관리에 구멍이 있는 것 — 어느 방에도 없는 채 남지 않게 끊는다(퇴장 잡이 정리한다).
		LOG_ERROR("RoomMove", "닫힌 Room {} 에 플레이어 {} 가 도착했습니다 — 접속을 끊습니다", _info.roomId, player->GetId());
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
		&& (arrivePortal = _gameMap.FindPortal(move.request.pointId)) != nullptr)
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
		player->GetStat().Revive(_world->reviveHpPercent);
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

	session->Send(PacketSerializer::MAKE_SC_ROOM_CHANGE(player, _info.levelName, ToProtoKind(_info.kind), _info.channel, guard.correctionSeq));

	// 레벨이 바뀌면 클라이언트가 그 레벨을 열고 CS_ENTER_ROOM을 보낼 때까지 기다린다 — 그동안 시야·전투에 넣지 않는다(DG3c).
	if (move.crossLevel)
	{
		LoadingEntry entry;
		entry.player = player;
		entry.reason = move.reason;
		entry.deadlineMs = nowMs + static_cast<long long>(GServerConfig.loadTimeoutSec) * 1000;
		_loading[player->GetId()] = std::move(entry);
		LOG_DEBUG("RoomMove", "Player[{}] 로딩 대기: Room {} 레벨 '{}'", player->GetId(), _info.roomId, _info.levelName);
		return;
	}
	FinishArrive(player, move.reason);
}

void Room::PlayerLoadDone(shared_ptr<Player> player)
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
		Saves().RequestProgressSave(player);
		Saves().RequestQuickSlotSave(player);
		Quest().RequestQuestSave(player);   // CL1 리뷰 S1
		Saves().NotifyClosedIfDone(player);
		return;
	}

	// 로딩하는 동안의 시간은 이동 예산에 넣지 않는다.
	player->moveGuard.budgetCm = 0.f;
	player->moveGuard.lastAccrueMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	FinishArrive(player, reason);
}

void Room::UpdateLoading(long long nowMs)
{
	for (const auto& [id, entry] : _loading)
	{
		if (nowMs < entry.deadlineMs) continue;
		// 끊으면 퇴장 잡이 이 Room으로 와서 목록에서 빼고 정리한다(PlayerLeaveRoom). ForceClose는 여러 번 불러도 한 번만 동작한다.
		if (shared_ptr<GameSession> session = entry.player->GetSession())
		{
			LOG_WARN("RoomMove", "로딩 대기 {}초를 넘겼습니다 (PlayerId {}, Room {}) — 접속을 끊습니다", GServerConfig.loadTimeoutSec, entry.player->GetPlayerUID(), _info.roomId);
			session->ForceClose(L"RoomMove: load timeout");
		}
	}
}

void Room::FinishArrive(const shared_ptr<Player>& player, Player::MoveReason reason)
{
	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr) return;

	if (false == AddObject(player))
	{
		// 어느 방에도 없는 채 접속만 남지 않게 끊는다 — 퇴장 잡이 이 Room에서 정리 신호를 보낸다.
		session->ForceClose(L"RoomMove: AddObject failed");
		return;
	}
	if (_players.emplace(player->GetId(), player).second)
		_playerCount.fetch_add(1);

	session->Send(PacketSerializer::MAKE_SC_ADD_OBJECT_SELF(player));
	if (_portalListBuffer != nullptr)
		session->Send(_portalListBuffer);
	// 부활 이동: 본인에게만 알린다(이 Room의 다른 사람은 아래 SC_ADD_OBJECT로 살아 있는 모습을 처음 본다).
	if (reason == Player::MoveReason::Revive)
		session->Send(PacketSerializer::MAKE_SC_REVIVE(player, player->moveGuard.correctionSeq));
	if (_info.kind == RoomKind::Dungeon)
		session->Send(MakeDungeonStatePacket());

	ViewUpdate result = _gameMap.EnterMap(player->GetId(), player->GetPosition());
	if (!result.entered.empty())
		UpdateView(player, result);

	player->dropView.clear();
	Drops().UpdateDropView(player);
	player->npcView.clear();
	Npcs().UpdateNpcView(player);

	Metrics::RoomMoveDone.fetch_add(1);
	LOG_DEBUG("RoomMove", "Player[{}] 들어옴: Room {} pos=({:.0f},{:.0f},{:.0f}) seq={}", player->GetId(), _info.roomId,
		player->GetPosition().x(), player->GetPosition().y(), player->GetPosition().z(), player->moveGuard.correctionSeq);

	// 대기·이동 중에 미뤄 둔 액티브 칸·퀘스트 진행 저장(값이 DB와 다를 때만 보낸다). 진행 상황은 주기 저장이 이어받는다.
	Saves().RequestQuickSlotSave(player);
	Quest().RequestQuestSave(player);

	// ⑧ 명부의 "지금 있는 Room" 갱신. 던전이면 서비스가 이 사람이 아직 들어올 자격이 있는지도 본다(그 사이 파티 탈퇴 → 내보냄).
	GWorld->PushJob(&WorldService::OnPlayerMoved, player->GetId(), shared_from_this());
}

shared_ptr<SendBuffer> Room::MakeDungeonStatePacket() const
{
	if (!_cleared)
		return PacketSerializer::MAKE_SC_DUNGEON_STATE(Protocol::DUNGEON_STATE_IN_PROGRESS, 0);
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	const long long remainMs = static_cast<long long>(_world->dungeonClearExitSec) * 1000 - (nowMs - _clearedAtMs);
	return PacketSerializer::MAKE_SC_DUNGEON_STATE(Protocol::DUNGEON_STATE_CLEARED, static_cast<int>(max<long long>(0, (remainMs + 999) / 1000)));
}

void Room::OnBossDead()
{
	if (_info.kind != RoomKind::Dungeon || _cleared) return;
	if (--_bossAlive > 0) return;

	// 클리어(D-218): 안에 있는 전원에게 알리고, 서비스가 DungeonClearExitSec 뒤 남은 사람을 마을로 내보낸다. 새로 들어올 수는 없다.
	_cleared = true;
	_clearedAtMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	LOG_INFO("Room", "Room {} 던전 클리어 (안에 {}명)", _info.roomId, _players.size());
	Broadcast(MakeDungeonStatePacket());
	GWorld->PushJob(&WorldService::OnDungeonCleared, _info.roomId);
}

bool Room::IsInRoom(const shared_ptr<Player>& player) const
{
	if (player == nullptr) return false;
	const auto it = _players.find(player->GetId());
	return it != _players.end() && it->second == player;
}

void Room::Broadcast(shared_ptr<SendBuffer> sendBuffer)
{
	for (const auto& p : _players)
	{
		if (auto session = p.second->GetSession())
			session->Send(sendBuffer);
	}
}

void Room::BroadcastAOI(shared_ptr<Character> viewableObj, shared_ptr<SendBuffer> sendBuffer, bool sendToSelf)
{
	// 이 대상의 이동이 묶음에서 기다리고 있으면 먼저 보낸다 — 공격·순간이동·피해 같은 패킷이 그 앞의 이동보다 먼저 닿지 않게(P2, D-307)
	if (!_pendingMoves.empty())
	{
		auto it = _pendingMoves.find(viewableObj->GetId());
		if (it != _pendingMoves.end())
		{
			_pendingMoves.erase(it);
			Metrics::MoveBatchEarly.fetch_add(1);
			SendToViewers(viewableObj, PacketSerializer::MAKE_SC_MOVE_OBJECT(viewableObj));
		}
	}

	if (sendToSelf && viewableObj->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER) {
		shared_ptr<Player> player = static_pointer_cast<Player>(viewableObj);
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(sendBuffer);
	}

	SendToViewers(viewableObj, sendBuffer);
}

void Room::SendToViewers(const shared_ptr<Character>& viewableObj, const shared_ptr<SendBuffer>& sendBuffer)
{
	for (const int& id : viewableObj->_viewList) {
		shared_ptr<Player> target_player = Id2Player(id);
		if (target_player == nullptr) continue;
		if (shared_ptr<Session> session = target_player->GetSession()) {
			session->Send(sendBuffer);
		}
	}
}

void Room::QueueMove(shared_ptr<Character> obj)
{
	if (obj == nullptr) return;
	if (GServerConfig.moveBatchMs <= 0)
	{
		SendToViewers(obj, PacketSerializer::MAKE_SC_MOVE_OBJECT(obj));
		return;
	}
	_pendingMoves[obj->GetId()] = obj;
	if (!_moveBatchPending)
	{
		_moveBatchPending = true;
		ReserveJob(static_cast<DWORD>(GServerConfig.moveBatchMs), &Room::FlushMoveBatch);
	}
}

void Room::FlushMoveBatch()
{
	_moveBatchPending = false;
	if (_pendingMoves.empty()) return;

	// 대상마다 MoveEntry를 한 번 직렬화해 시야 안 수신자별 바이트에 붙인다. 한 패킷은 약 4KB에서 끊는다(양쪽 최대 8KB).
	constexpr size_t MAX_BATCH_BODY = 4000;
	unordered_map<int, string> perReceiver;
	string entry;
	int sentPackets = 0, sentEntries = 0;
	auto sendBody = [&](int receiverId, string& body) {
		if (body.empty()) return;
		if (shared_ptr<Player> receiver = Id2Player(receiverId))
			if (shared_ptr<Session> session = receiver->GetSession())
			{
				session->Send(PacketSerializer::MAKE_SC_MOVE_BATCH_RAW(body));
				++sentPackets;
			}
		body.clear();
	};

	for (auto& [id, weakObj] : _pendingMoves)
	{
		shared_ptr<Character> obj = weakObj.lock();
		if (obj == nullptr || GetGameObject(id) == nullptr) continue;   // 그 사이 방을 떠났거나 사라짐
		if (obj->_viewList.empty()) continue;
		entry.clear();
		PacketSerializer::AppendMoveEntry(obj, entry);
		for (const int receiverId : obj->_viewList)
		{
			if (Id2Player(receiverId) == nullptr) continue;   // 시야 목록에는 몬스터도 있다
			string& body = perReceiver[receiverId];
			if (body.size() + entry.size() > MAX_BATCH_BODY) sendBody(receiverId, body);
			body += entry;
			++sentEntries;
		}
	}
	_pendingMoves.clear();

	for (auto& [receiverId, body] : perReceiver)
		sendBody(receiverId, body);

	Metrics::MoveBatchPackets.fetch_add(sentPackets);
	Metrics::MoveBatchEntries.fetch_add(sentEntries);
}

void Room::PlayerChat(shared_ptr<Player> player, wstring msg)
{
	if (player == nullptr) return;
	if (GetGameObject(player->GetId()) == nullptr) return;   // 이미 방을 나간 플레이어

	// 도배 방지: 간격 안에 다시 보낸 채팅은 버린다.
	if (!player->chatCooldown.IsReady()) return;
	player->chatCooldown.Reset(CHAT_MIN_INTERVAL_MS);

	// 내용은 PacketHandler::SanitizeChat에서 검증됐다. 방 전체(보낸 사람 포함)에 방송한다.
	Broadcast(PacketSerializer::MAKE_SC_CHAT(player->GetId(), player->GetName(), msg));
}

void Room::NpcEnterRoom(shared_ptr<Monster> monster)
{
	if (false == AddObject(monster)) {
		return;
	}

	_monsters.emplace(monster->GetId(), monster);
	Metrics::Monsters.fetch_add(1);

	ViewUpdate result = _gameMap.EnterMap(monster->GetId(), monster->GetPosition());
	if (!result.entered.empty()) {
		UpdateView(monster, result);
	}
}

void Room::SpawnMonster(int spawnIndex, int templateId, int respawnMs)
{
	if (_closed.load()) return;
	const auto& spawns = _gameMap.GetMonsterSpawns();
	if (spawnIndex < 0 || spawnIndex >= static_cast<int>(spawns.size())) return;

	const MonsterSpawnPoint& spawn = spawns[spawnIndex];

	// 구역 이름이 없는 마커의 monsterTemplateId가 MonsterTable에 없으면 스탯 없는 몬스터가 생기므로 스폰하지 않는다(SpawnTable 행은 로더가 확인했다).
	// (방은 플레이어가 늘면 실행 중에도 만들어지므로 서버를 멈추지 않고 ERROR만 남긴다)
	if (DataManager::GetMonsterData(templateId) == nullptr)
	{
		LOG_ERROR("Room", "스폰 마커 {} 의 monsterTemplateId {} 가 MonsterTable에 없어 스폰하지 않습니다", spawnIndex, templateId);
		return;
	}

	shared_ptr<Monster> monster = make_shared<Monster>(templateId);
	monster->SetId(MonsterIdGenerator());
	monster->SetSpawnInfo(spawnIndex, respawnMs);
	// 던전의 우두머리(구역 이름 boss — D-225): 전부 죽으면 클리어(OnBossDead)
	if (_info.kind == RoomKind::Dungeon && spawn.ZoneName == ZONE_BOSS)
	{
		monster->SetBoss(true);
		++_bossAlive;
	}

	Protocol::PositionInfo spawnPos;
	spawnPos.set_x(spawn.Pos.X);
	spawnPos.set_y(spawn.Pos.Y);
	spawnPos.set_z(spawn.Pos.Z);
	spawnPos.set_yaw(spawn.Pos.Yaw);

	// 마커 반경 안의 임의 위치(L3: 여러 번 시도). 걷는 영역 위로 보정되고(바위·나무 자리는 보정이 실패하거나 가장자리로 밀림),
	// 보정 뒤에도 반경 안이며, 안전 구역 밖인 점만 받는다. 끝내 못 찾으면 마커 위치를 보정해 쓴다.
	NavmeshManager* nav = GetNavManager();
	bool found = false;
	if (spawn.SpawnRadius > 0.f && nav != nullptr)
	{
		for (int i = 0; i < 10 && !found; ++i)
		{
			const float angle = Utils::GetRandom<float>(0.f, 6.2831853f);
			const float dist = spawn.SpawnRadius * sqrtf(Utils::GetRandom<float>(0.f, 1.f));

			Protocol::PositionInfo candidate = spawnPos;
			candidate.set_x(spawn.Pos.X + cosf(angle) * dist);
			candidate.set_y(spawn.Pos.Y + sinf(angle) * dist);

			if (!nav->AdjustPositionToNavMesh(candidate)) continue;
			const float dx = candidate.x() - spawn.Pos.X, dy = candidate.y() - spawn.Pos.Y;
			if (dx * dx + dy * dy > spawn.SpawnRadius * spawn.SpawnRadius) continue;
			if (_gameMap.IsInSafeZone(candidate)) continue;

			spawnPos = candidate;
			found = true;
		}
	}
	if (!found && nav != nullptr)
		nav->AdjustPositionToNavMesh(spawnPos);

	monster->SetPosition(spawnPos);
	monster->SetHome(spawnPos);
	NpcEnterRoom(monster);
}

void Room::RemoveMonster(int monsterId)
{
	shared_ptr<Monster> monster = Id2Monster(monsterId);
	if (monster == nullptr) return;

	const int spawnIndex = monster->GetSpawnIndex();
	const int templateId = monster->GetInfo().template_id();
	const int spawnRespawnMs = monster->GetRespawnMs();   // SpawnTable.RespawnSec (0 = MonsterTable 값)

	// 시야에 있던 플레이어들에게 SC_REMOVE_OBJECT가 전달된다.
	ViewUpdate result = _gameMap.LeaveMap(monsterId, monster->_viewList);
	if (!result.leaved.empty()) {
		UpdateView(monster, result);
	}

	RemoveObject(monsterId);
	_monsters.erase(monsterId);
	Metrics::Monsters.fetch_sub(1);

	// SpawnTable.RespawnSec -1 = 다시 나오지 않는다(던전, DG3c)
	if (spawnRespawnMs < 0) return;

	// 사망 시점부터 RespawnSec가 지난 뒤 같은 마커에서 같은 종류로 새로 만든다. (이미 deathRemoveDelay만큼 지났으므로 그만큼 뺀다)
	const MonsterData* data = DataManager::GetMonsterData(templateId);
	const int respawnMs = spawnRespawnMs > 0 ? spawnRespawnMs : (data ? data->respawnMs : 10000);
	const int delayMs = max(0, respawnMs - (data ? data->deathRemoveDelayMs : 3000));
	ReserveJob(static_cast<DWORD>(delayMs), &Room::SpawnMonster, spawnIndex, templateId, spawnRespawnMs);
}

void Room::NPCMove(shared_ptr<Monster> monster)
{
	if (GetGameObject(monster->GetId()) == nullptr)
		return;

	ViewUpdate result = _gameMap.UpdateMap(monster->GetId(), monster->GetPosition(), monster->_viewList);
	if (!result.entered.empty() || !result.leaved.empty()) {
		UpdateView(monster, result);
	}
}

void Room::UpdateView(shared_ptr<Character> subjectChar, const ViewUpdate& result)
{
	int subjectId = subjectChar->GetId();

	bool isSubjectPlayer = (subjectChar->GetType() == Protocol::ObjectType::OBJECT_TYPE_PLAYER);
	bool isSubjectMonster = (subjectChar->GetType() == Protocol::ObjectType::OBJECT_TYPE_MONSTER);

	shared_ptr<Player> subjectPlayer = isSubjectPlayer ? static_pointer_cast<Player>(subjectChar) : nullptr;
	shared_ptr<Monster> subjectMonster = isSubjectMonster ? static_pointer_cast<Monster>(subjectChar) : nullptr;

	shared_ptr<SendBuffer> removeSubjectBuffer = PacketSerializer::MAKE_SC_REMOVE_OBJECT(subjectId);
	shared_ptr<SendBuffer> addSubjectBuffer = PacketSerializer::MAKE_SC_ADD_OBJECT(subjectChar);
	
	// 시야에서 나간 객체 처리
	for (int targetId : result.leaved) {
		if (targetId == subjectId) continue;
		shared_ptr<GameObject> targetObj = GetGameObject(targetId);
		if (!targetObj) continue;

		Protocol::ObjectType targetType = targetObj->GetType();
		bool isTargetPlayer = (targetType == Protocol::ObjectType::OBJECT_TYPE_PLAYER);
		bool isTargetMonster = (targetType == Protocol::ObjectType::OBJECT_TYPE_MONSTER);

		if (isSubjectPlayer || (isSubjectMonster && isTargetPlayer))
		{
			subjectChar->RemoveView(targetId);

			if (isSubjectMonster && isTargetPlayer) {
				subjectMonster->SleepIfNoPlayer();
			}
			else if (isSubjectPlayer) {
				if (shared_ptr<Session> subjectSession = subjectPlayer->GetSession()) {
					subjectSession->Send(PacketSerializer::MAKE_SC_REMOVE_OBJECT(targetId));
				}
			}
		}

		if (isTargetPlayer || isTargetMonster)
		{
			shared_ptr<Character> targetChar = static_pointer_cast<Character>(targetObj);

			if (isTargetPlayer || (isTargetMonster && isSubjectPlayer))
			{
				targetChar->RemoveView(subjectId);

				if (isTargetMonster && isSubjectPlayer) {
					static_pointer_cast<Monster>(targetChar)->SleepIfNoPlayer(); 
				}
				else if (isTargetPlayer) {
					if (shared_ptr<Session> targetSession = static_pointer_cast<Player>(targetChar)->GetSession()) {
						targetSession->Send(removeSubjectBuffer);
					}
				}
			}
		}
	}	
	// 새로 시야에 들어온 객체 처리
	for (int targetId : result.entered) {
		if (targetId == subjectId) continue;
		shared_ptr<GameObject> targetObj = GetGameObject(targetId);
		if (!targetObj) continue;

		Protocol::ObjectType targetType = targetObj->GetType();
		bool isTargetPlayer = (targetType == Protocol::ObjectType::OBJECT_TYPE_PLAYER);
		bool isTargetMonster = (targetType == Protocol::ObjectType::OBJECT_TYPE_MONSTER);

		if (isSubjectPlayer || (isSubjectMonster && isTargetPlayer))
		{
			subjectChar->_viewList.push_back(targetId);

			if (isSubjectMonster && isTargetPlayer) {
				subjectMonster->WakeUpByPlayer(static_pointer_cast<Player>(targetObj));
			}
			else if (isSubjectPlayer) {
				if (shared_ptr<Session> subjectSession = subjectPlayer->GetSession()) {
					subjectSession->Send(PacketSerializer::MAKE_SC_ADD_OBJECT(targetObj));
				}
			}
		}

		if (isTargetPlayer || isTargetMonster)
		{
			shared_ptr<Character> targetChar = static_pointer_cast<Character>(targetObj);

			if (isTargetPlayer || (isTargetMonster && isSubjectPlayer))
			{
				targetChar->_viewList.push_back(subjectId);

				if (isTargetMonster && isSubjectPlayer) {
					static_pointer_cast<Monster>(targetChar)->WakeUpByPlayer(subjectPlayer); 
				}
				else if (isTargetPlayer) {
					if (shared_ptr<Session> targetSession = static_pointer_cast<Player>(targetChar)->GetSession()) {
						targetSession->Send(addSubjectBuffer);
					}
				}
			}
		}
	}
}

shared_ptr<Player> Room::Id2Player(int pId)
{
	auto it = _players.find(pId);
	if (it == _players.end())
		return nullptr;

	return it->second;
}

shared_ptr<Monster> Room::Id2Monster(int mId)
{
	auto it = _monsters.find(mId);
	if (it == _monsters.end())
		return nullptr;

	return it->second;
}

void RoomManager::Add(shared_ptr<Room> room)
{
	RWLock::WriteGuard lock(_lock);
	_rooms.insert({ room->GetRoomId(), room });
}

void RoomManager::Remove(int roomId)
{
	shared_ptr<Room> keep;   // 락 밖에서 놓는다(마지막 참조면 여기서 Room이 소멸한다)
	{
		RWLock::WriteGuard lock(_lock);
		const auto it = _rooms.find(roomId);
		if (it == _rooms.end()) return;
		keep = std::move(it->second);
		_rooms.erase(it);
	}
}
