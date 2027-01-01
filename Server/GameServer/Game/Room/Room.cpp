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
#include "Game/Room/RoomTransfer.h"
#include "Network/Session.h"
#include "Network/NetStats.h"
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

Room::Room(shared_ptr<Timer> timer, HANDLE iocpHandle, RoomInfo info) : _info(std::move(info)), _timer(timer), _jobQueue(make_shared<JobQueue>(iocpHandle)),
	_combatPart(make_unique<RoomCombat>(*this)), _dropsPart(make_unique<RoomDrops>(*this)), _growthPart(make_unique<RoomGrowth>(*this)),
	_npcsPart(make_unique<RoomNpcs>(*this)), _savesPart(make_unique<RoomSaves>(*this)),
	_auctionPart(make_unique<RoomAuction>(*this)), _itemsPart(make_unique<RoomItems>(*this)), _questPart(make_unique<RoomQuest>(*this)), _shopPart(make_unique<RoomShop>(*this)), _tradePart(make_unique<RoomTrade>(*this)), _transferPart(make_unique<RoomTransfer>(*this))
{
	_alive.fetch_add(1);
}
Room::~Room()
{
	_alive.fetch_sub(1);
	LOG_DEBUG("Room", "Room {} 소멸", _info.roomId);
}

void Room::Close()
{
	if (_closed.load()) return;

	// 닫기 전에 비어 있어야 한다(WorldService가 안에 있는 사람·들어오는 사람이 0일 때만 닫는다). 남아 있으면 그 접속을 끊는다
	// — 퇴장 잡은 닫힌 방에서도 평소대로 돌아 저장·정리 신호까지 간다.
	if (!_players.empty() || GetTransfer().LoadingCount() > 0)
	{
		LOG_ERROR("Room", "Room {}: 플레이어 {}명(로딩 대기 {}명)이 남은 채 닫습니다 — 접속을 끊습니다", _info.roomId, _players.size(), GetTransfer().LoadingCount());
		for (const auto& [id, player] : _players)
			if (shared_ptr<Session> session = player->GetSession())
				session->ForceClose(L"Room: closed with players inside");
		GetTransfer().ForceCloseLoading();
	}

	_closed.store(true);

	// 몬스터·드랍·장판·NPC를 버린다. 보고 있는 사람이 없으므로 SC_REMOVE_OBJECT는 보내지 않는다. 전역 지표는 여기서 맞춘다.
	const size_t monsterCount = _monsters.size(), dropCount = GetDrops().Count();
	Metrics::Monsters.fetch_sub(static_cast<int>(monsterCount));
	Metrics::Drops.fetch_sub(static_cast<int>(dropCount));
	for (auto it = _objects.begin(); it != _objects.end();)
	{
		if (_monsters.count(it->first)) it = _objects.erase(it);
		else ++it;
	}
	for (const auto& [monsterId, monster] : _monsters)
		MonsterIds().Release(monsterId);
	_monsters.clear();
	GetDrops().Clear();
	GetCombat().Clear();
	GetNpcs().Clear();

	// 잡 큐의 보낼 세션 목록을 모두 내보낸다(Server/AGENTS.md "송신과 연결") — 방금 이 방을 떠난 세션이 목록에 남아 있을 수 있다.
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
		if (_gameMap.InArea(_gameMap.GetPlayerStarts()[i].Area)) GetTransfer().AddStartIndex(i);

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
	GetNpcs().SpawnTownNpcs();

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
			const PortalRoute route = GetTransfer().ResolvePortalTarget(portal, unusedPos, unusedArea);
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
		if (_info.kind == RoomKind::Dungeon && GetTransfer().BossAlive() == 0)
			LOG_ERROR("Room", "Room {}: 던전 레벨 '{}' 에 우두머리 스폰(구역 '{}')이 없어 클리어할 수 없습니다", _info.roomId, _info.levelName, ZONE_BOSS);
		LOG_INFO("Room", "Room {} 포털: 마커 {}개 중 쓸 수 있는 것 {}개, 시작 지점 {}곳", _info.roomId, _gameMap.GetPortalTriggers().size(), usable.size(), GetTransfer().StartCount());
	}

	long long currentTick = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	Update(currentTick);
	return true;   // 맵을 읽지 못했어도 여기까지 왔으면(allowBroken) 방은 돌고 있다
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
		const vector<int>& viewList = viewer->GetViewList();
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
	_lastTickMs = currentTick;
	// 예정 간격(100ms)보다 얼마나 늦게 틱이 돌았는지 기록한다. 첫 틱(InitRoom에서 직접 호출)은 제외한다.
	if (elapsedTime != currentTick)
	{
		const long long lateUs = max<long long>(0, (currentTick - elapsedTime - 100) * 1000);
		_lastTickLateMs = lateUs / 1000;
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
	GetCombat().UpdateZones();
	// 투사체는 ProjectileTick(33ms)이 따로 돈다(FP1 D-288)
	GetCombat().UpdateAims(currentTick);
	const long long bodyUs = chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now() - bodyStart).count();
	Metrics::TickBody.Add(bodyUs);
	Metrics::TickBodyByKind[static_cast<int>(_info.kind)].Add(bodyUs);

	// 몬스터까지 움직인 뒤에 보내야 이번 틱의 몬스터 위치가 다음 틱까지 밀리지 않는다.
	SendTickMoves(bodyUs);

	// 1초(10틱)마다 플레이어별 시야 인원을 표본으로 남긴다(지표용, 틱 본문 시간에는 넣지 않음).
	if (++_tickCount % 10 == 0)
	{
		if (GServerConfig.viewAudit) AuditViews();
		GetGrowth().UpdateRegen(currentTick);
		GetSaves().UpdateSaves(currentTick);
		GetTrade().UpdateTrades(currentTick);
		if (GetTransfer().LoadingCount() > 0) GetTransfer().UpdateLoading(currentTick);

		const int nodes = _gameMap.GetAoi().NodeCount(), depth = _gameMap.GetAoi().MaxDepth();
		int prev = Metrics::AoiNodes.load();
		while (nodes > prev && !Metrics::AoiNodes.compare_exchange_weak(prev, nodes)) {}
		prev = Metrics::AoiDepth.load();
		while (depth > prev && !Metrics::AoiDepth.compare_exchange_weak(prev, depth)) {}

		for (const auto& [id, player] : _players)
		{
			long long viewPlayers = 0;
			for (int viewId : player->GetViewList())
				if (_players.count(viewId)) ++viewPlayers;
			Metrics::ViewPlayers.Add(viewPlayers);
			Metrics::ViewObjects.Add(static_cast<long long>(player->GetViewList().size()));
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
		GetSaves().NotifyClosedIfDone(player);
		return;
	}

	GetTransfer().PlaceNewPlayer(player);
	if (false == AddObject(player)) {
		// 같은 id가 이미 방에 있다(세션 id는 유일해 일어나지 않아야 한다). 어느 방에도 없는 채 접속만 남지 않게 끊는다 — 퇴장 잡이 정리 신호를 보낸다.
		enterSession->ForceClose(L"Room: AddObject failed");
		return;
	}

	if (_players.emplace(player->GetId(), player).second)
		_playerCount.fetch_add(1);
	player->roomMove = {};

	// 이동 검증 상태: 예산 0에서 시작해 시간이 지나면 모인다.
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	player->moveGuard = {};
	player->ResetMoveBudget(nowMs);
	// 조준 상태도 새로 시작한다(seq는 클라이언트 값이라 그대로 둔다).
	player->CancelSkillAim();
	player->deadAtMs = 0;
	player->portalCooldown.Reset(0);

	// 주기 저장 시각(A2.5): 입장 시각 + 간격에 id로 흩어 같은 틱에 몰리지 않게 한다.
	const long long saveIntervalMs = static_cast<long long>(GServerConfig.playerSaveIntervalSec) * 1000;
	player->nextProgressSaveMs = nowMs + saveIntervalMs + (player->GetId() % GServerConfig.playerSaveIntervalSec) * 1000LL;
	player->leaveRetry = {};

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
		GetSaves().RequestQuickSlotSave(player);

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
			GetItems().StartItemOp(player, fix);
		}
	}

	// 맵 등록 및 시야 동기화
	ViewUpdate result = _gameMap.EnterMap(player->GetId(), player->GetPosition());
	if (!result.entered.empty()) {
		UpdateView(player, result);
	}

	// 주변 바닥 드랍(A3.4)
	player->dropView.clear();
	GetDrops().UpdateDropView(player);

	// 주변 마을 NPC(L4)
	player->npcView.clear();
	GetNpcs().UpdateNpcView(player);
}

void Room::PlayerLeaveRoom(shared_ptr<Player> player)
{
	LOG_DEBUG("Room", "Player[{}] Leave", player->GetId());

	int playerId = player->GetId();

	// 입장 잡보다 퇴장 잡이 먼저 실행됐거나(입장 잡은 세션 끊김을 보고 취소됨) 중복 퇴장이면 정리할 것이 없다.
	if (false == IsInRoom(player)) {
		// Room 이동으로 이미 다른 Room에 넘어갔다면(퇴장 잡이 옛 Room 큐에 들어온 경우) 그 Room이 정리한다 — 이 플레이어의 필드는 소유 Room 잡에서만 만진다(DG3b).
		// 정리는 그 Room 스레드 한 곳에서 일어난다.
		const shared_ptr<Room> owner = player->GetCurrentRoom();
		if (owner != nullptr && owner.get() != this)
		{
			LOG_DEBUG("Room", "Player[{}] Leave: Room {} 로 넘어감 → 퇴장 잡 전달", playerId, owner->GetRoomId());
			owner->PushJob(&Room::PlayerLeaveRoom, player);
			return;
		}
		// 로딩 대기 중에 끊겼다(DG3c): 목록에서 빼고, 떠난 Room이 하지 않은 마지막 저장을 여기서 요청한다.
		if (GetTransfer().RemoveLoading(player))
		{
			LOG_DEBUG("Room", "Player[{}] Leave: 로딩 대기 중 끊김", playerId);
			Metrics::RoomMoveCanceled.fetch_add(1);
			GetSaves().RequestProgressSave(player);
			GetSaves().RequestQuickSlotSave(player);
			GetQuest().RequestQuestSave(player);
			GetSaves().NotifyClosedIfDone(player);
			return;
		}
		// 이 Room으로 옮겨 오는 중인데 들어오기 잡보다 먼저 왔다(소유 Room을 바꾼 뒤 그 잡을 넣기 전에 끊김). 여기서 정리 신호를 보내면
		// 다음 로그인이 저장 전의 값을 읽으므로, 마지막 저장과 정리 신호는 곧 올 들어오기 잡(PlayerArriveRoom)에 맡긴다.
		if (player->roomMove.transfer)
		{
			LOG_DEBUG("Room", "Player[{}] Leave: 들어오기 전에 끊김 → 들어오기 잡이 정리", playerId);
			return;
		}
		LOG_DEBUG("Room", "Player[{}] Leave: 방에 없음(입장 취소·중복 퇴장)", playerId);
		GetSaves().NotifyClosedIfDone(player);
		return;
	}

	// 대기·이동 표시 중에 끊겼으면 이동을 취소한다(서비스의 응답은 "방에 없음"을 보고 버려진다).
	if (player->roomMove.Active())
	{
		Metrics::RoomMoveCanceled.fetch_add(1);
		player->roomMove = {};
	}
	player->ejectPending = false;

	ViewUpdate result = _gameMap.LeaveMap(playerId, player->GetViewList());
	if (!result.leaved.empty()) {
		UpdateView(player, result);
	}


	if (false == RemoveObject(playerId)) {
		LOG_ERROR("Room", "LeaveRoom: 방에 없는 플레이어 id {}", playerId);
	}

	if (_players.erase(playerId) > 0)
		_playerCount.fetch_sub(1);

	// 거래 중이었다면 취소한다(A4.1). 확정 중(DB 결과 대기)이면 그대로 두고 결과 처리가 남은 쪽에만 반영한다.
	GetTrade().CancelTradeOf(player, Protocol::TRADE_RESULT_DISCONNECTED);

	// 드랍 시야는 목록만 비운다(나가는 클라이언트에는 보낼 것이 없다).
	player->dropView.clear();
	player->npcView.clear();

	// 조준 중이었다면 상태만 지운다(SC_REMOVE_OBJECT로 다른 사람의 표시는 사라진다).
	player->CancelSkillAim();

	// 나갈 때의 진행 상황을 저장한다(A2.5). 진행 중인 저장이 있으면 OnProgressSaved가 이어서 최신 값으로 저장한다.
	GetSaves().RequestProgressSave(player);
	// 액티브 칸도 저장에 실패해 남은 것이 있으면 다시 보낸다(A3.6).
	GetSaves().RequestQuickSlotSave(player);
	// 퀘스트 처치 진행도 이동 중이라 미뤘거나 저장에 실패해 남은 것이 있으면 보낸다(Q1).
	GetQuest().RequestQuestSave(player);

	// 보낸 DB 작업이 없으면 바로, 있으면 결과가 올 때(OnItemOpDone·OnProgressSaved·OnQuickSlotsSaved·OnQuestSaved) 접속 목록에서 빼게 한다.
	GetSaves().NotifyClosedIfDone(player);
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

void Room::PlayerMove(shared_ptr<Player> player, Protocol::PositionInfo position, uint32_t correctionSeq, long long playerMs)
{
	++_movesSinceTick;   // 받은 이동 작업 수(버리는 것 포함 — 큐를 차지한 작업 수를 본다, A5.4a)
	if (false == IsInRoom(player))
		return;
	// Room 이동 표시 중의 요청은 버린다(DG3b). 도착하면 SC_ROOM_CHANGE의 위치·보정 순번으로 다시 맞춰진다.
	if (player->roomMove.transfer)
		return;

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || session->IsKicking()) return;   // 끊기를 기다리는 중 — 큐에 남은 이동을 더 받지 않는다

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
	const Protocol::PositionInfo currentPos = player->GetPosition();

	// 이동을 거부하고 본인에게 서버 위치를 보낸다. 클라이언트는 그 위치로 돌아가고 이후 이동에 새 순번을 싣는다.
	auto reject = [&](MoveOffense kind, float distCm, float allowedCm) {
		++guard.correctionSeq;
		session->Send(PacketSerializer::MAKE_SC_MOVE_OBJECT(player, guard.correctionSeq));
		ReportMoveOffense(player, kind, position, distCm, allowedCm);
	};

	// 2) 숫자가 아닌 값
	if (!std::isfinite(position.x()) || !std::isfinite(position.y()) || !std::isfinite(position.z()) || !std::isfinite(position.yaw()) ||
		!std::isfinite(position.v_x()) || !std::isfinite(position.v_y()) || !std::isfinite(position.v_z()))
	{
		Metrics::MoveRejectInvalid.fetch_add(1);
		reject(MoveOffense::Invalid, 0.f, 0.f);
		return;
	}

	// 3) 속도: 보낸 시각의 간격 × 이동 속도 × 허용 배율만큼 예산이 모이고(상한 = BudgetMs 분량), 이동 거리만큼 쓴다.
	//    막혔다가 몰려 와도 보낸 간격으로 재므로 통과한다(ServerMaxLateMs까지). 여유(ServerMoveSlackMs 분량)로 더 간 거리는 빚으로 남아 이후 시간으로 갚는다.
	//    스킬 조준 중이면 속도 상한에 AimMoveSpeedMul이 곱해진다(MC4.2d-1).
	player->AccrueMoveBudget(playerMs, *rule);
	const float maxSpeed = player->GetMoveSpeedLimit(*rule);

	const float dx = position.x() - currentPos.x(), dy = position.y() - currentPos.y();
	const float dist = sqrtf(dx * dx + dy * dy);
	// 이동 잠금 중에는 여유를 주지 않는다. 잠금 시작 때 남긴 예산(ServerMoveLockSlackMs 분량)이 전부다.
	if (!player->CanAffordMove(dist, playerMs, *rule))
	{
		const bool locked = player->IsMoveLocked(playerMs);
		(locked ? Metrics::MoveRejectLock : Metrics::MoveRejectSpeed).fetch_add(1);
		reject(locked ? MoveOffense::Lock : MoveOffense::Speed, dist, player->GetMoveAllowance(playerMs, *rule));
		return;
	}

	// 4) 지형: 마지막으로 통과한 바닥에서 목표까지 내비메시 위로 막힘 없이 갈 수 있어야 한다(경계 밖 ServerNavToleranceCm까지 허용).
	//    현재 위치에서 바닥을 다시 찾으면, 허용치로 벽 안에 들어간 다음 이동이 벽 건너편 바닥에서 출발해 얇은 벽을 두 번에 나눠 통과한다.
	if (dist > 0.f)
	{
		if (!_gameMap.CanMove(currentPos, position, rule->navToleranceCm, &guard.navFloor))
		{
			Metrics::MoveRejectNav.fetch_add(1);
			reject(MoveOffense::Terrain, dist, player->GetMoveAllowance(playerMs, *rule));
			return;
		}
		const float floorZ = guard.navFloor.pos.z();

		// 5) 높이(SV8, D-377): 서기 높이(바닥 + ServerStandUpCm)에서 ServerHeightToleranceCm 넘게 어긋난 z는 조용히 서기 높이로 바로잡는다.
		//    보정은 보내지 않는다 — 실제 지면과 내비메시가 크게 다른 곳에서 정직한 클라이언트가 끌림을 반복하지 않게. 서버 판정은 x·y만 본다.
		//    차이는 double로 재고 지표에 넣기 전에 자른다(유한한 float라도 long long을 넘을 수 있다).
		const double diff = std::fabs(static_cast<double>(position.z()) - (floorZ + rule->standUpCm));
		NetStats::UpdateMax(Metrics::MoveHeightDiffMaxCm, static_cast<long long>(std::min(diff, 1e9)));
		const float resolvedZ = rule->ResolveMoveZ(position.z(), floorZ);
		if (resolvedZ != position.z())
		{
			Metrics::MoveHeightFixed.fetch_add(1);
			LOG_DEBUG("Move", "높이 바로잡음 player={} z {:.0f} -> {:.0f} (바닥 {:.0f}, 차이 {:.0f})", player->GetId(), position.z(), resolvedZ, floorZ, position.z() - resolvedZ);
			position.set_z(resolvedZ);
		}
	}
	else
	{
		// 제자리(방향·상태만 바뀜): 지형 검사를 하지 않으므로 높이도 받지 않고 서버가 아는 높이를 그대로 쓴다.
		// 받으면 제자리 패킷마다 허용치만큼 높이가 쌓여 바닥에서 멀어진다(Codex sv8-r1 지적).
		position.set_z(currentPos.z());
	}

	player->SpendMoveBudget(dist);
	Metrics::MoveAccepted.fetch_add(1);

	// 다른 클라이언트의 외삽에 쓰이는 속도는 허용 속도로 자른다.
	const float speed2D = sqrtf(position.v_x() * position.v_x() + position.v_y() * position.v_y());
	if (speed2D > maxSpeed)
	{
		const float s = maxSpeed / speed2D;
		position.set_v_x(position.v_x() * s);
		position.set_v_y(position.v_y() * s);
	}
	position.set_v_z(std::clamp(position.v_z(), -maxSpeed, maxSpeed));

	player->SetPosition(position);
	if (player->IsMoveLocked(playerMs)) player->castOrigin = position;   // 시전 직전에 멈춘 자리를 뒤늦게 알려 온 것

	QueueMove(static_pointer_cast<Character>(player));   // 다른 사람에게는 이동 묶음으로(P2, D-307)

	ViewUpdate result = _gameMap.UpdateMap(player->GetId(), player->GetPosition(), player->GetViewList());

	if (!result.entered.empty() || !result.leaved.empty()) {
		UpdateView(player, result);
	}

	GetDrops().UpdateDropView(player);
	GetNpcs().UpdateNpcView(player);

	GetTrade().CheckRangeAfterMove(player);
}

void Room::ReportMoveOffense(const shared_ptr<Player>& player, MoveOffense kind, const Protocol::PositionInfo& to, float distCm, float allowedCm)
{
	MoveWatch::Rule rule;
	rule.scores = { GServerConfig.moveScoreSpeed, GServerConfig.moveScoreLock, GServerConfig.moveScoreTerrain, GServerConfig.moveScoreInvalid };   // MoveOffense 순서
	rule.decayPerSec = GServerConfig.moveScoreDecayPerSec;
	rule.suspectScore = GServerConfig.moveSuspectScore;
	rule.kickScore = GServerConfig.moveKickScore;
	rule.logsPerSec = 5;

	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	// 지금까지 다음 틱이 돌지 못했으면 그만큼도 밀린 것으로 본다.
	const long long tickLateMs = max(_lastTickLateMs, nowMs - _lastTickMs - 100);
	const bool countScore = tickLateMs <= GServerConfig.moveScoreMaxTickLateMs;
	const MoveWatch::Report report = player->moveWatch.Add(kind, nowMs, countScore, rule);

	const Protocol::PositionInfo& from = player->GetPosition();
	if (report.writeLog)
		LOG_INFO("MoveWatch", "이동 거부 account={} player={} room={} kind={} ({:.0f},{:.0f},{:.0f}) -> ({:.0f},{:.0f},{:.0f}) dist={:.0f} allowed={:.0f} score={:.0f}{} skipped={}",
			player->GetAccountUID(), player->GetPlayerUID(), _info.roomId, MoveOffenseName(kind), from.x(), from.y(), from.z(), to.x(), to.y(), to.z(),
			distCm, allowedCm, player->moveWatch.Score(), countScore ? "" : "(틱이 밀려 올리지 않음)", report.skippedLogs);
	if (report.becameSuspect)
	{
		Metrics::MoveSuspects.fetch_add(1);
		LOG_WARN("MoveWatch", "의심: account={} player={} score={:.0f} ({})", player->GetAccountUID(), player->GetPlayerUID(), player->moveWatch.Score(), player->moveWatch.Summary());
	}
	if (report.reachedKick)
	{
		LOG_WARN("MoveWatch", "추방 기준에 닿음: account={} player={} score={:.0f} ({}){}", player->GetAccountUID(), player->GetPlayerUID(), player->moveWatch.Score(), player->moveWatch.Summary(),
			GServerConfig.moveKick ? "" : " — MoveKick=false라 기록만");
		if (GServerConfig.moveKick)
			KickPlayer(player, Protocol::KICK_REASON_ABNORMAL_MOVE, KickLogReason::AbnormalMove, player->moveWatch.Summary());
	}
}

void Room::KickPlayer(const shared_ptr<Player>& player, Protocol::KickReason reason, KickLogReason logReason, const string& detail)
{
	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr || false == session->IsConnected() || false == session->BeginKick()) return;

	Metrics::MoveKicks.fetch_add(1);
	player->SaveKickLog(logReason, detail);
	GetTrade().CancelTradeOf(player, Protocol::TRADE_RESULT_DISCONNECTED);   // 끊기 전에 큐에 남은 거래 확정이 실행되지 않게

	Protocol::SC_KICK_PACKET kick;
	kick.set_reason(reason);
	session->Send(PacketSerializer::MakeSendBuffer(kick, Protocol::SC_KICK));
	// 바로 끊으면 아직 보내지 않은 알림이 버려진다. 클라이언트는 알림을 받으면 스스로 연결을 닫는다.
	constexpr long long KICK_WAIT_MS = 1000, FIRST_CHECK_MS = 200;
	const long long deadlineMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count() + KICK_WAIT_MS;
	ReserveJobAlways(static_cast<DWORD>(FIRST_CHECK_MS), &Room::FinishKick, session, deadlineMs);
}

void Room::FinishKick(shared_ptr<GameSession> session, long long deadlineMs)
{
	if (false == session->IsConnected()) return;
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	if (session->HasPendingSend() && nowMs < deadlineMs)
	{
		ReserveJobAlways(50, &Room::FinishKick, session, deadlineMs);
		return;
	}
	session->ForceClose(L"Kick: abnormal move");
}

void Room::PlayerPing(shared_ptr<Player> player, long long clientTime)
{
	if (shared_ptr<Session> session = player->GetSession())
		session->Send(PacketSerializer::MAKE_SC_PONG(clientTime));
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
	for (const int& id : viewableObj->GetViewList()) {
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
	_pendingMoves[obj->GetId()] = obj;
}

void Room::SendTickMoves(long long bodyUs)
{
	if (_pendingMoves.empty()) return;

	const long long startUs = JobQueue::NowUs();
	const long long moveCount = static_cast<long long>(_pendingMoves.size());
	FlushMoveBatch();
	const long long builtUs = JobQueue::NowUs();
	_jobQueue->SendDueNow();
	const long long sentUs = JobQueue::NowUs();

	if (_players.empty()) return;
	Metrics::TickMoveBuild.Add(builtUs - startUs);
	Metrics::TickMoveHandoff.Add(sentUs - builtUs);
	Metrics::TickTotal.Add(bodyUs + sentUs - startUs);
	Metrics::TickMovesSent.Add(moveCount);
}

void Room::FlushMoveBatch()
{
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
		if (obj->GetViewList().empty()) continue;
		entry.clear();
		PacketSerializer::AppendMoveEntry(obj, entry);
		for (const int receiverId : obj->GetViewList())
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
	if (false == IsInRoom(player)) return;   // 이미 방을 나간 플레이어

	// 도배 방지: 간격 안에 다시 보낸 채팅은 버린다.
	if (!player->chatCooldown.IsReady()) return;
	player->chatCooldown.Reset(CHAT_MIN_INTERVAL_MS);

	// 내용은 PacketHandler::SanitizeChat에서 검증됐다. 방 전체(보낸 사람 포함)에 방송한다.
	Broadcast(PacketSerializer::MAKE_SC_CHAT(player->GetId(), player->GetName(), msg));
}

void Room::NpcEnterRoom(shared_ptr<Monster> monster)
{
	if (false == AddObject(monster)) {
		MonsterIds().Release(monster->GetId());   // 월드에 넣지 못한 몬스터의 id를 돌려준다(SV6)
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

	const int monsterId = MonsterIds().Acquire();
	if (monsterId == 0)
	{
		LOG_ERROR("Room", "몬스터 id가 모두 쓰는 중이라 스폰하지 않습니다(마커 {})", spawnIndex);
		return;
	}
	shared_ptr<Monster> monster = make_shared<Monster>(templateId);
	monster->SetId(monsterId);
	monster->SetSpawnInfo(spawnIndex, respawnMs);
	// 던전의 우두머리(구역 이름 boss — D-225): 전부 죽으면 클리어(OnBossDead)
	if (_info.kind == RoomKind::Dungeon && spawn.ZoneName == ZONE_BOSS)
	{
		monster->SetBoss(true);
		GetTransfer().OnBossSpawned();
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
	ViewUpdate result = _gameMap.LeaveMap(monsterId, monster->GetViewList());
	if (!result.leaved.empty()) {
		UpdateView(monster, result);
	}

	RemoveObject(monsterId);
	_monsters.erase(monsterId);
	MonsterIds().Release(monsterId);
	Metrics::Monsters.fetch_sub(1);

	// SpawnTable.RespawnSec -1 = 다시 나오지 않는다(던전, DG3c)
	if (spawnRespawnMs < 0) return;

	// 사망 시점부터 RespawnSec가 지난 뒤 같은 마커에서 같은 종류로 새로 만든다. (이미 deathRemoveDelay만큼 지났으므로 그만큼 뺀다)
	const MonsterData* data = DataManager::GetMonsterData(templateId);
	const int respawnMs = spawnRespawnMs > 0 ? spawnRespawnMs : (data ? data->respawnMs : 10000);
	const int delayMs = max(0, respawnMs - (data ? data->deathRemoveDelayMs : 3000));
	ReserveJob(static_cast<DWORD>(delayMs), &Room::SpawnMonster, spawnIndex, templateId, spawnRespawnMs);
}

void Room::NpcMove(shared_ptr<Monster> monster)
{
	if (GetGameObject(monster->GetId()) == nullptr)
		return;

	ViewUpdate result = _gameMap.UpdateMap(monster->GetId(), monster->GetPosition(), monster->GetViewList());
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
			subjectChar->GetViewList().push_back(targetId);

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
				targetChar->GetViewList().push_back(subjectId);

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
