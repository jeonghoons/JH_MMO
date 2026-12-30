#pragma once
#include "pch.h"
#include "Job/JobQueue.h"
#include "Network/ServerService.h"
#include "Job/Timer.h"
#include "Game/World/GameMap.h"
#include "Game/Object/MoveWatch.h"
#include "Data/ServerData.h"
#include "Game/Room/MonsterIdPool.h"
#include <deque>

// Room은 자기 정체(RoomInfo: id·종류·채널·구역·레벨 이름)를 갖고, 레벨 수치는 그 레벨의 WorldTable 행에서 읽는다(DG3a, D-215).
// Room별 정원은 없다 — 채널 인원은 WorldService가 센다.
// 오브젝트 id 범위(SV6). 패킷은 int32 그대로. 플레이어 id = 세션 번호(1 ~ Listener::SESSION_ID_LAST, 끝에서 1로)
constexpr int MONSTER_ID_BEGIN = 500000000;    // 몬스터 id(전역 MonsterIdPool — 끝에서 처음으로, 쓰는 중인 id는 건너뜀)
constexpr int MONSTER_ID_LAST = 899999999;
constexpr int NPC_ID_BEGIN = 900000000;        // 마을 NPC 오브젝트 id 시작(방을 만들 때 마커 순서대로, L4)
constexpr int DROP_ID_BEGIN = 1000000000;      // 드랍 오브젝트 id 시작(방마다 따로 증가, int32 끝에 닿으면 처음으로)
static_assert(Listener::SESSION_ID_LAST < MONSTER_ID_BEGIN && MONSTER_ID_LAST < NPC_ID_BEGIN && NPC_ID_BEGIN < DROP_ID_BEGIN, "오브젝트 id 범위가 겹칩니다");
constexpr int MAX_CHAT_LEN = 100;               // 채팅 한 줄 최대 글자 수(UTF-16 문자 기준)
constexpr size_t AUCTION_KEYWORD_MAX = 20;       // 경매 검색어 최대 글자 수(UTF-16 문자 기준, D-281)
constexpr long long CHAT_MIN_INTERVAL_MS = 500;  // 같은 플레이어의 채팅 최소 간격(도배 방지)

class Session;
class SendBuffer;
class GameObject;
class Character;
class Player;
// Player::RoomMoveState.reason (Player.h가 이 헤더를 include하므로 여기 둔다).
// Follow = 파티장의 던전 입장에 함께 감, Eject = 서버가 마을로 내보냄(던전 안 파티 탈퇴·클리어 뒤 시간 종료) — 둘은 죽은 채로도 간다(DG3c).
enum class PlayerMoveReason { None, Portal, Revive, Follow, Eject };

// Room 이동의 목적지 요청(출발 Room → WorldService::RequestMove, DG3c).
struct MoveRequest
{
	enum class Kind
	{
		ChannelArea,   // 내 채널의 구역 Room(area = town / field): 문 포털·부활·내보냄
		LevelPortal,   // 다른 레벨로 가는 포털(levelName·pointId): 던전 입구·던전 출구
		Instance       // 이미 정해진 던전 인스턴스(instanceId): 파티장을 따라 들어감
	};
	Kind kind = Kind::ChannelArea;
	string area;
	string levelName;
	int pointId = 0;       // 도착 레벨의 포털 마커(그 앞에 선다). 0 = 도착 Room의 시작 지점
	int instanceId = 0;
};

// 서비스의 답(WorldService::RequestMove → 출발 Room의 OnMoveResolved).
struct MoveGrant
{
	shared_ptr<class Room> dest;                                   // nullptr = 갈 수 없음
	Protocol::MoveResult result = Protocol::MOVE_RESULT_NONE;      // 거부 사유(NONE이면 알리지 않고 취소)
	int instanceId = 0;                                            // 0이 아니면 그 인스턴스에 자리를 잡아 두었다 — 가지 못하면 OnMoveAborted로 돌려준다
	vector<int> followers;                                         // 파티장의 던전 입장: 함께 갈 같은 Room 파티원(세션 id)
};
class Monster;
class DropItem;
class TownNpc;
// Room의 부품(CC8, D-329). 헤더는 미리 컴파일 헤더(pch)에 넣지 않으려고 Room.h에서 include하지 않는다 — 쓰는 cpp가 include한다.
class RoomCombat;
class RoomDrops;
class RoomGrowth;
class RoomNpcs;
class RoomSaves;
class RoomAuction;
class RoomItems;
class RoomQuest;
class RoomShop;
class RoomTrade;
class RoomTransfer;

struct SkillData;

// Room의 종류(Docs/Server/World.md "Room 구성"). 마을·사냥터는 채널마다 하나씩, 던전은 인스턴스마다 하나.
enum class RoomKind { Town, Field, Dungeon };

// 구역 이름(맵 마커의 area, DG3b — Docs/Server/World.md "구역과 맵 마커"). 같은 레벨을 마을 Room과 사냥터 Room이 나눠 쓴다.
inline const char* const AREA_TOWN = "town";
inline const char* const AREA_FIELD = "field";
inline const char* const AREA_DUNGEON = "dungeon";   // 던전 인스턴스 Room의 구역 이름(DG3c). 던전 레벨의 마커는 이 이름이거나 비어 있다
inline const char* const ZONE_BOSS = "boss";         // 던전 레벨에서 우두머리 스폰의 구역 이름(SpawnTable.Zone) — 전부 잡으면 클리어

// 포털의 도착지 종류(RoomTransfer::ResolvePortalTarget)
enum class PortalRoute
{
	None,        // 도착지가 없다(짝 마커 없음)
	SameRoom,    // 이 Room 안의 다른 자리(순간이동)
	OtherRoom,   // 같은 레벨의 다른 구역 = 같은 채널의 다른 Room(Room 이동)
	OtherLevel   // 다른 레벨(던전 입구·던전 출구 — WorldTable에 있는 레벨만 받는다. 정거장은 거부, DG3c)
};

// Room의 정체. 만들 때 정하고 바뀌지 않는다(어느 스레드에서 읽어도 된다).
struct RoomInfo
{
	int roomId = 0;                 // 서버 안에서 유일(WorldService가 순번으로 준다)
	RoomKind kind = RoomKind::Town;
	int channel = 0;                // 1부터
	string area;                    // 구역 이름(town/field/dungeon). 비어 있으면 레벨 전체(구역 마커가 없는 레벨 — 채널당 Room 하나)
	string levelName;               // 맵 리소스 파일 이름 = WorldTable.MapName
};

class Room : public enable_shared_from_this<Room>
{
public:
	Room(shared_ptr<Timer> timer, HANDLE iocpHandle, RoomInfo info);

	~Room();

	// 맵을 읽고 몬스터·NPC·포털을 놓은 뒤 Update를 시작한다. 반환값 = 방이 시작됐는가(false면 아무것도 시작하지 않았으므로 버리면 된다).
	// allowBroken = true면 맵 리소스를 읽지 못해도 끝까지 진행하고 true(서버 시작 때의 첫 Room — 오류는 로그로 남기고 서버는 뜬다, 기존 동작).
	// false면 읽지 못했을 때 바로 false로 돌아간다(실행 중에 만드는 채널). WorldTable 행이 없으면 어느 쪽이든 false.
	// Room이 아직 어디에도 등록되지 않은 때에 만드는 스레드에서 직접 부른다(잡 큐 밖에서 Room 상태를 만지는 유일한 예외).
	bool InitRoom(bool allowBroken);

	const RoomInfo& GetInfo() const { return _info; }
	int GetRoomId() const { return _info.roomId; }
	// 이 Room 레벨의 WorldTable 행. InitRoom에서 정하고 바뀌지 않는다(InitRoom이 성공했으면 nullptr이 아니다).
	const WorldData* GetWorldData() const { return _world; }

	// ---- 부품(CC8, D-329): Room이 하나씩 가진 기능 단위. 모두 이 Room의 잡 스레드에서만 부른다 ----
	// 부품을 추가할 때 고칠 곳: 전방 선언 · 이 접근자 · unique_ptr 멤버 · friend · Part<T> 특수화(클래스 아래 — 빠지면 링크 오류) · Room 생성자 · (목록을 가지면) Close
	RoomCombat& GetCombat() { return *_combatPart; }
	RoomDrops& GetDrops() { return *_dropsPart; }
	RoomGrowth& GetGrowth() { return *_growthPart; }
	RoomNpcs& GetNpcs() { return *_npcsPart; }
	RoomSaves& GetSaves() { return *_savesPart; }
	RoomAuction& GetAuction() { return *_auctionPart; }
	RoomItems& GetItems() { return *_itemsPart; }
	RoomQuest& GetQuest() { return *_questPart; }
	RoomShop& GetShop() { return *_shopPart; }
	RoomTrade& GetTrade() { return *_tradePart; }
	RoomTransfer& GetTransfer() { return *_transferPart; }
	// 타입으로 부품을 고른다(PushJob·ReserveJob용). Part<Room>()은 자기 자신. 특수화는 클래스 아래.
	template<typename T> T& Part();

	// T = Room 또는 Room의 부품(RoomCombat 등, CC8 D-329). 부품 작업도 이 Room의 잡 큐에서 돈다.
	// 부품의 owner는 Room의 참조 카운트를 함께 쓰는 별칭 shared_ptr이라(Part 참고) 작업이 Room을 살려 두는 방식이 Room 함수와 같다.
	template<typename T, typename... Arguments>
	void PushJob(void(T::* memFunc)(Arguments...), Arguments... args)
	{
		shared_ptr<T> owner;
		if constexpr (std::is_same_v<T, Room>) owner = shared_from_this();
		else owner = shared_ptr<T>(shared_from_this(), &Part<T>());
		_jobQueue->Push(std::move(owner), memFunc, std::forward<Arguments>(args)...);
	}

	// 예약 작업은 Room을 약한 참조로 잡는다(DG3c, 감사 F8) — 예약만으로는 Room이 살아남지 않는다.
	// 닫힌 방(Close)은 새 예약을 받지 않고, 닫히기 전에 예약된 작업도 실행 때 닫힘을 보고 아무것도 하지 않는다.
	// 그래서 스킬 판정·지연 피해·몬스터 스폰/제거·드랍 소멸·Update 재예약이 모두 여기서 멈춘다. T는 PushJob과 같다.
	template<typename T, typename... Arguments>
	void ReserveJob(DWORD ectime, void(T::* memFunc)(Arguments...), Arguments... args)
	{
		if (_closed.load()) return;
		shared_ptr<Job> job = make_shared<Job>([weakRoom = weak_from_this(), memFunc, args...]() mutable {
			shared_ptr<Room> room = weakRoom.lock();
			if (room == nullptr || room->_closed.load()) return;
			(room->Part<T>().*memFunc)(args...);
		});
		_timer->Reserve(ectime, _jobQueue, std::move(job));
	}
	// 닫힘과 상관없이 반드시 실행되는 예약(Room을 강하게 잡는다). 버려지면 안 되는 작업에만 쓴다:
	// Room 이동의 인계 지연([Debug] MoveHandoffDelayMs — 버려지면 플레이어가 어느 방에도 없는 채 남는다), 퇴장 저장 재시도(RoomSaves::ScheduleLeaveRetry).
	template<typename T, typename... Arguments>
	void ReserveJobAlways(DWORD ectime, void(T::* memFunc)(Arguments...), Arguments... args)
	{
		shared_ptr<T> owner;
		if constexpr (std::is_same_v<T, Room>) owner = shared_from_this();
		else owner = shared_ptr<T>(shared_from_this(), &Part<T>());
		_timer->Reserve(ectime, _jobQueue, std::move(owner), memFunc, std::forward<Arguments>(args)...);
	}
	void Update(long long elapsedTime);

	// 방을 닫는다(DG3c — WorldService가 목록에서 뺀 뒤 넣는 Room 잡). 플레이어가 없을 때만 부른다.
	// 닫힘 표시 → 몬스터·드랍·장판·NPC 정리(지표 감소) → 잡 큐의 보낼 세션 목록 내보내기 → RoomManager에서 제거.
	// 닫힌 뒤에도 PushJob으로 오는 작업(늦게 도착한 퇴장·DB 결과)은 평소대로 돈다.
	void Close();
	// 살아 있는 Room 객체 수([metrics] roomsAlive — 닫은 Room이 실제로 풀렸는지 본다)
	static int AliveCount() { return _alive.load(); }
	// 송신 묶기의 깨우기용 작업(P1b). 하는 일은 지표 기록뿐이고, 이 작업이 끝난 뒤 잡 큐가 때가 된 세션을 보낸다.
	// dueUs = 깨우기로 예약한 시각(Metrics::NowUs 기준) — 실제 실행이 얼마나 늦었는지 잰다.
	void OnSendWake(long long dueUs);
	// 공용
	bool AddObject(shared_ptr<GameObject> object);
	bool RemoveObject(int objectId);
	shared_ptr<GameObject> GetGameObject(int objectId) const
	{
		auto it = _objects.find(objectId);
		if (it == _objects.end()) {
			return nullptr;
		}
		return it->second;
	}
	void UpdateView(shared_ptr<Character> subjectChar, const ViewUpdate& result);

	// Player
	void PlayerEnterRoom(shared_ptr<Player> player);	
	void PlayerLeaveRoom(shared_ptr<Player> player);
	// 클라이언트가 예측한 위치를 검증한다(서버 권위 이동, S1). 통과하면 저장·방송, 아니면 본인에게 보정 위치를 보낸다.
	// playerMs = 클라이언트가 보낸 시각(플레이어 시각, GameSession::StampPlayerTime)
	void PlayerMove(shared_ptr<Player> player, Protocol::PositionInfo position, uint32_t correctionSeq, long long playerMs);
	// 추방한다: 이후 패킷을 버리고, 사유를 알리고(SC_KICK), DB에 남긴 뒤 끊는다. 저장·거래 취소는 끊긴 뒤의 퇴장 경로가 한다.
	void KickPlayer(const shared_ptr<Player>& player, Protocol::KickReason reason, KickLogReason logReason, const string& detail);
	void Broadcast(shared_ptr<SendBuffer> sendBuffer);
	// 그 대상에 관한 패킷을 시야 안 플레이어에게 바로 보낸다. 대상의 묶음 대기 이동이 있으면 먼저 보낸다(순서 유지, P2 D-307).
	void BroadcastAOI(shared_ptr<class Character> viewableObj, shared_ptr<SendBuffer> sendBuffer, bool sendToSelf = false);
	// 다른 사람에게 보일 일반 이동(P2, D-307): MoveBatchMs마다 FlushMoveBatch가 수신자별 SC_MOVE_BATCH로 보낸다(대상마다 마지막 위치만).
	// MoveBatchMs 0이면 바로 SC_MOVE_OBJECT를 방송한다. 본인 보정은 여기로 보내지 않는다.
	void QueueMove(shared_ptr<class Character> obj);

	void PlayerChat(shared_ptr<Player> player, wstring msg);
	// 파티 번호가 바뀌었다(DG2 — WorldService가 알림). 이 방이 그 플레이어의 소유 Room이 아니면(Room 이동 중) 소유 Room으로 넘긴다.
	void SetPlayerParty(shared_ptr<Player> player, int partyId, uint32_t seq);
	void PlayerPing(shared_ptr<Player> player, long long clientTime);




	// Npc
	void NpcEnterRoom(shared_ptr<Monster> monster);
	// 스폰 마커 반경 안의 임의 위치에 몬스터 한 마리를 만든다. templateId·respawnMs는 SpawnTable 행(구역 이름이 없는 마커는 마커 값·0). respawnMs 0 = MonsterTable 값
	void SpawnMonster(int spawnIndex, int templateId, int respawnMs);
	void RemoveMonster(int monsterId);   // 사망한 몬스터를 월드에서 제거하고 리스폰을 예약한다.
	void NpcMove(shared_ptr<Monster> monster);
	// 모든 방이 함께 쓰는 몬스터 id 발급기(SV6). 받은 id는 몬스터를 월드에서 지울 때 Release
	static MonsterIdPool& MonsterIds()
	{
		static MonsterIdPool pool(MONSTER_ID_BEGIN, MONSTER_ID_LAST);
		return pool;
	}


	NavmeshManager* GetNavManager() { return _gameMap.GetNavManager(); }
	const GameMap& GetGameMap() const { return _gameMap; }
	shared_ptr<Player> Id2Player(int pId);
	shared_ptr<Monster> Id2Monster(int mId);
	// 이 Room의 몬스터 전부(무리 호출이 같은 스폰 지점의 몬스터를 찾는다 — 몬스터끼리는 시야 목록에 없음, D-334)
	const unordered_map<int, shared_ptr<Monster>>& GetMonsters() const { return _monsters; }

	// 방 안의 플레이어 수(지표 리포터 스레드가 읽는다). 정원 판단에는 쓰지 않는다.
	int NumPlayers() const { return _playerCount.load(); }

private:

	// 이동 묶음(P2, D-307): 오브젝트 id → 대상. 대기 중인 것이 있을 때만 FlushMoveBatch를 예약한다
	unordered_map<int, weak_ptr<class Character>> _pendingMoves;
	bool _moveBatchPending = false;
	void FlushMoveBatch();
	void SendToViewers(const shared_ptr<class Character>& viewableObj, const shared_ptr<SendBuffer>& sendBuffer);



	// ---- 아이템 작업 공통(A3.3) ----
	// 이 플레이어 객체가 지금 이 방에 있는가(같은 id를 다른 플레이어가 다시 쓸 수 있으므로 포인터로 비교).
	bool IsInRoom(const shared_ptr<Player>& player) const;




	RoomInfo _info;
	atomic<bool> _closed = false;   // Close()가 켠다. Room 잡이 쓰고 예약하는 쪽(다른 스레드 포함)은 읽기만
	inline static atomic<int> _alive = 0;
	const WorldData* _world = nullptr;
	atomic<int> _playerCount = 0;   // = _players.size(). 입장·퇴장 때 맞춘다
	int _tickCount = 0;  // Update 횟수. 1초(10틱)마다 시야 인원 지표·시야 감사를 하는 데 쓴다
	long long _lastTickMs = 0;        // 직전 틱을 시작한 시각
	long long _lastTickLateMs = 0;    // 직전 틱이 예정보다 늦은 정도
	int _movesSinceTick = 0;  // 직전 틱 이후 받은 이동 패킷 수(지표 Metrics::TickMoves, A5.4a)

	// 거부한 이동을 의심 점수에 반영하고 기록한다(MoveWatch). 추방 기준에 닿으면 추방한다.
	void ReportMoveOffense(const shared_ptr<Player>& player, MoveOffense kind, const Protocol::PositionInfo& to, float distCm, float allowedCm);
	// 추방 알림이 나갈 때까지(최대 deadlineMs) 기다렸다가 끊는다.
	void FinishKick(shared_ptr<GameSession> session, long long deadlineMs);

	// [Debug] 부하·검증 시험용
	void AuditViews();                                         // ViewAudit: 시야 목록을 실제 거리와 비교

	unordered_map<int, shared_ptr<GameObject>> _objects;
	unordered_map<int, shared_ptr<Player>> _players;
	unordered_map<int, shared_ptr<Monster>> _monsters;
	// 입장한 플레이어에게 보내는 포털 목록(SC_PORTAL_LIST, L5). InitRoom에서 한 번 만들고 바꾸지 않는다. 쓸 포털이 없으면 nullptr
	shared_ptr<SendBuffer> _portalListBuffer;



	GameMap				_gameMap;

	shared_ptr<JobQueue> _jobQueue;

	shared_ptr<Timer>		_timer;

	// 부품(CC8, D-329). 생성자에서 만들고 Room과 함께 사라진다. 부품은 Room의 목록을 직접 읽으므로 friend로 둔다(한 객체 안, 같은 잡 스레드)
	unique_ptr<RoomCombat> _combatPart;
	unique_ptr<RoomDrops> _dropsPart;
	unique_ptr<RoomGrowth> _growthPart;
	unique_ptr<RoomNpcs> _npcsPart;
	unique_ptr<RoomSaves> _savesPart;
	unique_ptr<RoomAuction> _auctionPart;
	unique_ptr<RoomItems> _itemsPart;
	unique_ptr<RoomQuest> _questPart;
	unique_ptr<RoomShop> _shopPart;
	unique_ptr<RoomTrade> _tradePart;
	unique_ptr<RoomTransfer> _transferPart;
	friend class RoomCombat;
	friend class RoomDrops;
	friend class RoomGrowth;
	friend class RoomNpcs;
	friend class RoomSaves;
	friend class RoomAuction;
	friend class RoomItems;
	friend class RoomQuest;
	friend class RoomShop;
	friend class RoomTrade;
	friend class RoomTransfer;
};

template<> inline Room& Room::Part<Room>() { return *this; }
template<> inline RoomCombat& Room::Part<RoomCombat>() { return GetCombat(); }
template<> inline RoomDrops& Room::Part<RoomDrops>() { return GetDrops(); }
template<> inline RoomGrowth& Room::Part<RoomGrowth>() { return GetGrowth(); }
template<> inline RoomNpcs& Room::Part<RoomNpcs>() { return GetNpcs(); }
template<> inline RoomSaves& Room::Part<RoomSaves>() { return GetSaves(); }
template<> inline RoomAuction& Room::Part<RoomAuction>() { return GetAuction(); }
template<> inline RoomItems& Room::Part<RoomItems>() { return GetItems(); }
template<> inline RoomQuest& Room::Part<RoomQuest>() { return GetQuest(); }
template<> inline RoomShop& Room::Part<RoomShop>() { return GetShop(); }
template<> inline RoomTrade& Room::Part<RoomTrade>() { return GetTrade(); }
template<> inline RoomTransfer& Room::Part<RoomTransfer>() { return GetTransfer(); }

// roomId → Room 보관소. 배정·생성 판단은 WorldService가 한다(DG3a). 지표 리포터 스레드가 순회한다.
// Remove는 Room::Close만 부른다 — 그 Room 잡 큐의 보낼 세션 목록을 먼저 내보낸 뒤여야 한다(Server/AGENTS.md "송신과 연결", DG3c).
class RoomManager
{
public:
	void Add(shared_ptr<Room> room);
	void Remove(int roomId);

	// 모든 Room에 대해 fn(room)을 부른다(읽기 락 안). fn 안에서 Room의 잡 큐 상태를 건드리지 않는다.
	template<typename Fn>
	void ForEach(Fn&& fn)
	{
		RWLock::ReadGuard lock(_lock);
		for (const auto& [id, room] : _rooms)
			fn(room);
	}

private:
	RWLock				_lock;
	unordered_map<int, shared_ptr<Room>> _rooms;
};
