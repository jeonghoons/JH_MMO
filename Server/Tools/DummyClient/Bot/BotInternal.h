#pragma once
// 봇 엔진 내부 공용 헤더(CC4b, D-319) — 옛 BotEngine.cpp 한 파일을 역할별로 나누면서, 파일 사이에 쓰이는 봇 상태·전역·함수 선언을 모았다.
// 바깥(main·Stats·Viewer)은 Bot/BotEngine.h만 쓴다. 여기 이름은 모두 namespace BotDetail.
// 파일: Bot/BotEngine.cpp(설정·시작/종료·스냅숏 API) · Bot/BotWorker.cpp(워커 루프·행동) · Bot/BotMovement.cpp(이동·포털 도우미)
//       Bot/BotHuntSpot.cpp(모험가 봇의 사냥터) · Bot/BotTownTrip.cpp(마을 방문: 퀘스트·상점) · Bot/BotItemActs.cpp(아이템 요청·응답 시간, 물약, 상점 정리) · Bot/BotParty.cpp(파티 묶음)
//       Network/BotConnection.cpp(접속·송수신·패킷 틀) · Packet/BotPacketHandler.cpp(서버 패킷 반영)
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00   // WSAPoll 상수(POLLRDNORM 등) 사용
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "Bot/BotEngine.h"
#include "Data/BotNav.h"
#include "Data/BotData.h"
#include "Data/BotPaths.h"
#include "Protocol.pb.h"
#include <nlohmann/json.hpp>

namespace BotDetail
{
using namespace std;
using Clock = chrono::steady_clock;
using BotEngine::NowUs;

// 스레드별 RTT 샘플 버퍼. 워커가 push, 리포터가 swap으로 가져간다.
struct SampleBuffer
{
	mutex m;
	vector<uint32_t> pingUs;
	vector<uint32_t> loginUs;
	vector<uint32_t> itemUs[BotCounters::ITEM_ACTS];   // 아이템 요청 → 결과(종류별)
	vector<uint32_t> enterUs;   // 첫 연결 시작 → 내 SC_ADD_OBJECT(방 입장 끝), 재시도 포함(A5.4b)
};

// 스레드별 시각화 스냅숏. 워커가 주기적으로 덮어쓰고, 화면이 GetSnapshot으로 읽는다.
struct SnapshotBuffer
{
	mutex m;
	vector<BotView> bots;
	vector<MonsterView> monsters;
};

// ---------------------------------------------------------------- 공유 상태 (정의는 Bot/BotEngine.cpp)
extern atomic<bool> GRunning;
extern vector<BotProfile> GBotProfiles;
extern bool GAuctionNpcKnown;
extern float GAuctionNpcX, GAuctionNpcY;
extern mutex GTradeIdsLock;
extern unordered_set<int> GTradeObjectIds;
extern const char* const PROFILE_NAMES[static_cast<int>(BotProfile::Count)];
extern atomic<bool> GShuttingDown;
extern atomic<int> GAllowed;
extern long long GStartUs;
extern vector<thread> GWorkers;
extern vector<unique_ptr<SampleBuffer>> GSamples;
extern vector<unique_ptr<SnapshotBuffer>> GSnapshots;
extern unique_ptr<atomic<int>[]> GBotObjectIds;
extern unique_ptr<atomic<int>[]> GBotHuntSpots;   // 봇 번호 → 지금 사냥터(GMonsterSpawns 인덱스, -1 = 없음). 파티원이 묶음 첫 봇의 사냥터를 따라간다
extern vector<int> GProfileOrdinals;                                           // 봇 번호 → 같은 프로필 안에서 몇 번째인지
extern vector<int> GProfileMembers[static_cast<int>(BotProfile::Count)];       // 프로필 → 봇 번호들(번호순)
// 맵 로직 JSON의 NPC 마커 위치(시야에 들어오기 전에 걸어갈 곳)
struct NpcSpot { bool known = false; float x = 0.f, y = 0.f; };
extern NpcSpot GShopSpot, GQuestSpot;

// 모험가 봇의 마을 방문 단계. None이면 방문 중이 아님
enum class TripStage : int { None = 0, Quest, Shop };


// ---------------------------------------------------------------- 봇
struct Bot
{
	int index = 0;
	SOCKET sock = INVALID_SOCKET;
	BotState state = BotState::Idle;
	long long connectStartUs = 0;
	long long firstConnectUs = 0;   // 처음 연결을 시작한 시각(재시도해도 유지) — 접속 시간 표본(A5.4b)
	long long loginSentUs = 0;
	long long nextMoveUs = 0;
	long long nextPingUs = 0;
	long long nextEquipUs = 0;
	BotProfile profile = BotProfile::Move;   // 이 봇의 행동(A5.2, D-298)
	// 인벤토리(A3.3): item_db_id -> 행. SC_INVENTORY·SC_INVENTORY_UPDATE로 채운다(A5.2부터 수량·칸·골드도)
	struct Item { int itemId = 0; int equip = 0; long long count = 0; int slot = -1; };
	unordered_map<long long, Item> items;
	long long gold = 0;
	bool inventoryKnown = false;
	int maxSlots = 30;         // SC_INVENTORY.max_slots(서버 EconomyTable.InventorySlots)
	int gearGiveIndex = 0;        // --give-gear: 다음에 요청할 지급 목록 위치
	long long nextGiveUs = 0;
	long long nextSlotMoveUs = 0;
	long long nextShopUs = 0;
	int shopNpcId = 0;            // 시야 안의 상점 NPC(OBJECT_TYPE_NPC) id. 없으면 0 (--shop-interval)
	long long nextPortalUs = 0;
	vector<array<float, 3>> portals;   // SC_PORTAL_LIST: (x, y, id) (--portal-interval)
	bool shopBuyNext = true;      // 다음 상점 요청이 구매인지(구매·판매를 번갈아 보낸다)
	bool aimBowGiveSent = false;  // --aim: 활이 없어 지급을 요청했는지
	int objectId = -1;
	float x = 0, y = 0, z = 0;
	vector<uint8_t> rbuf;   // 수신 누적 버퍼
	size_t rpos = 0;
	vector<uint8_t> pending; // 아직 못 보낸 송신 바이트
	unordered_map<int, pair<float, float>> monsters; // 시야 안의 몬스터 id -> (x, y)
	unordered_set<int> deadMonsters;   // SC_DEAD를 받았고 아직 제거되지 않은 몬스터(사냥 봇은 죽은 몬스터를 노리지 않는다, A5.2)
	long long nextAttackUs = 0;
	int castCount = 0;
	// --aim (MC4.2d-1): 슬롯 1을 쓰기 전에 조준을 켜고 잠시 느리게 움직인 뒤 쏜다
	bool aiming = false;
	bool aimBowSent = false;    // 시작할 때 활(6102)을 한 번 장착했는지
	uint32_t aimSeq = 0;
	uint32_t attackSeq = 0;   // CS_ATTACK.seq (CP1)
	int moveFailures = 0;   // 서버가 내 이동을 거부(보정)한 횟수. hunt 봇이 막혔는지 판단한다
	int spawnTarget = -1;   // hunt 봇이 찾아가는 몬스터 스폰(GMonsterSpawns 인덱스). 처음엔 가장 가까운 곳
	int blockedCount = 0;   // 지금 목표로 가다가 막힌 횟수. 많이 막히면 다른 스폰으로 바꾼다
	long long loginDueUs = 0;   // 가입 후 로그인을 보낼 시각(archer)
	bool spawnKnown = false;    // 입장 후 내 SC_ADD_OBJECT로 실제 시작 위치를 받았는지(로그인 응답의 위치는 0)
	float moveSpeed = 0.f;      // 서버 스탯 move_speed. 서버가 이 속도로 이동을 검증한다
	long long lastMoveSentUs = 0;
	uint32_t correctionSeq = 0; // 서버가 보낸 마지막 보정 순번. CS_MOVE에 실어 보낸다
	long long windowBytes = 0;  // 이번 리포트 구간에 받은 바이트(봇 1명당 최대 수신량 지표)
	// 무작위 이동: 목표 지점을 정해 몇 초씩 그쪽으로 걷는다(매번 방향을 바꾸면 클라이언트에서 제자리 미끄러짐으로 보인다)
	bool hasGoal = false;
	float goalX = 0, goalY = 0;
	float heading = 0.f;        // turn 프로필: 현재 진행 방향(라디안)
	long long nextTurnUs = 0;
	long long goalUntilUs = 0;
	int windowEpoch = -1;
	// 사망·부활(A2.4): 내 SC_DEAD를 받으면 행동을 멈추고, 서버가 알려 준 대기 시간이 지나면 CS_REVIVE를 보낸다
	bool dead = false;
	long long reviveAtUs = 0;
	// Room 이동(DG3b): SC_ROOM_CHANGE로 아는 Room 종류. roomKind 0 = 아직 모름(로그인 직후). inField는 사냥터 Room일 때 true
	int roomKind = 0;
	bool inField = false;
	// 던전(DG3c, --dungeon): 지금 있는 레벨 이름(로그인 응답 → SC_ROOM_CHANGE), 다음 입구 요청 시각, 출구 요청 시각(0 = 안 나감)
	string levelName;
	long long nextDungeonEnterUs = 0;
	long long dungeonExitAtUs = 0;
	long long nextHuntPortalUs = 0;   // 사냥 봇이 마을 포털 요청을 다시 보낼 시각(응답이 없으면 1초 뒤)
	// 파티(DG2, --party-size): 마지막 SC_PARTY_STATE의 파티장·구성원(오브젝트 id). 파티가 없으면 partyLeaderId 0
	int partyLeaderId = 0;
	unordered_set<int> partyMembers;
	long long nextPartyInviteUs = 0;
	long long nextPartyLeaveUs = 0;
	int partyInviteCursor = 0;        // 묶음 안에서 다음에 초대해 볼 자리
	// 길찾기(A5.1, BotNav): 지금 따라가는 길의 꺾이는 점들과 그 길을 찾은 목표. 보정·Room 이동·부활·순간이동이면 버린다
	vector<array<float, 3>> path;
	size_t pathIdx = 0;
	// --town-wander: 처음 배치된 곳(0 = 아직 모름, 1 = 마을, 2 = 사냥터). 마을 출신만 마을을 걷고, 사냥터 출신은 마을에서 부활해도 포털로 돌아간다
	int home = 0;
	bool pathValid = false;
	float pathGoalX = 0, pathGoalY = 0;

	// ---- A5.2
	// 로그인 재시도(D-300): 실패·응답 없음·연결 실패면 retryAtUs에 다시 접속한다(0 = 예약 없음)
	int retryCount = 0;
	long long retryAtUs = 0;
	bool loginFailed = false;      // SC_LOGIN 실패를 받았다 — 다음 루프에서 닫고 재시도를 예약한다(수신 처리 중에 소켓을 닫지 않으려고)
	// 공격·이동 잠금(D-299): 내 SC_PLAYER_ATTACK(받아들여진 시전)의 스킬로 서버와 같은 시간을 계산한다
	float attackSpeed = 1.f;
	long long moveLockUntilUs = 0;   // 이 시각까지 이동을 보내지 않는다(공격 요청 직후 임시 잠금 → 응답으로 확정)
	bool lockProvisional = false;    // 아직 응답 전의 임시 잠금
	long long slotReadyUs[3] = { 0, 0, 0 };   // 슬롯별 쿨타임이 끝나는 시각
	// 잠수(Idle): 이 시각까지만 걷는다(짧은 산책), 다음 산책 시각
	long long idleWalkUntilUs = 0, nextIdleWalkUs = 0;
	long long nextChatUs = 0;
	// 줍기(Loot): 시야 안 드랍(id → x, y, 종류), 주울 수 없다고 판정된 드랍, 응답을 기다리는 아이템 요청
	unordered_map<int, array<float, 3>> drops;
	unordered_set<int> skipDrops;
	// 드랍을 주울 수 있게 되는 시각: 내가 잡은 몬스터 자리에 막 생긴 드랍 = 바로(내 소유), 그 밖 = 소유 시간(DropOwnerSec)이 지난 뒤.
	// 실제 클라이언트처럼 남의 드랍을 소유 시간 안에 줍지 않는다(NOT_OWNER 거부를 만들지 않게, A5.2)
	unordered_map<int, long long> dropFreeAtUs;
	int lastTargetId = 0;                      // 마지막으로 공격한 몬스터
	struct Kill { float x = 0, y = 0; long long us = 0; };
	vector<Kill> recentKills;                  // 내가 노리던 몬스터가 죽은 자리(최근 4개)
	unordered_map<int, long long> dropNeedsExpUs;   // 내 처치 자리에 생긴 드랍 → 그 처치 시각. 경험치가 왔으면 내 것, 아니면 남이 잡은 것이다(모험가)
	long long lastExpUs = 0;
	int pickupTarget = 0;
	bool itemOpPending = false;
	BotItemAct itemAct = BotItemAct::None;   // 응답을 기다리는 아이템 요청의 종류
	long long nextPickupUs = 0;     // 다음 줍기 요청 시각(서버 ItemMinIntervalMs 100보다 넉넉히)
	long long itemOpSentUs = 0, nextDropItemUs = 0;
	// 거래(Trade): 시야 안 플레이어(id → x, y), 진행 중인 거래 상태
	unordered_map<int, pair<float, float>> players;
	bool tradeActive = false;
	int tradeTargetId = 0;          // 다가가는 중인 상대(요청 전)
	long long tradeStartUs = 0, nextTradeUs = 0;
	bool tradeOfferSent = false, tradeLockSent = false, tradeConfirmSent = false;
	int tradeRetries = 0;
	// 경매(Auction): 경매 NPC 오브젝트 id·위치, 응답을 기다리는 요청, 최근 검색 결과(남의 등록)·내 등록·수령함
	int auctionNpcId = 0;
	float auctionNpcX = 0.f, auctionNpcY = 0.f;
	bool auctionPending = false;
	int auctionPendingKind = -1;
	long long auctionSentUs = 0, nextAuctionUs = 0, nextAuctionSearchUs = 0;
	struct Listing { long long id = 0; long long count = 0; long long unitPrice = 0; };
	vector<Listing> otherListings;
	vector<long long> myListings, mails;
	bool myKnown = false;

	// ---- 모험가(Solo·Party·Dungeon)·Shop
	int level = 1;
	int hp = 0, maxHp = 0, mp = 0, maxMp = 0;      // 서버가 알려 준 값(물약을 쓸지 정함)
	unordered_map<int, long long> potionReadyUs;   // 물약 종류 → 다시 쓸 수 있는 시각
	struct QuestState { int state = 0; int progress = 0; };
	unordered_map<int, QuestState> quests;         // 받은 퀘스트(진행 중·완료)
	int questNpcId = 0;
	int pendingQuestId = 0;                        // 응답을 기다리는 퀘스트 요청
	TripStage trip = TripStage::None;
	size_t tripQuestCursor = 0;                    // 이번 방문에서 다음에 볼 퀘스트
	int tripSells = 0;                             // 이번 방문에서 판 횟수
	long long nextTripUs = 0, tripStartUs = 0, tripReadyUs = 0;   // 다음 정기 방문 / 이번 방문 시작 / 이 시각 전에는 다시 가지 않음
	long long nextTripActUs = 0;                   // 다음 요청까지 사람처럼 쉬는 시각
	int huntSpot = -1;                             // 사냥터(GMonsterSpawns 인덱스)
	bool atHuntSpot = false;
	long long huntSpotUntilUs = 0, lastHuntTargetUs = 0;
	long long nextDeskUs = 0;                      // Shop
};


inline bool IsAdventurer(const Bot& b) { return b.profile == BotProfile::Solo || b.profile == BotProfile::Party || b.profile == BotProfile::Dungeon; }
inline bool IsHunter(const Bot& b) { return b.profile == BotProfile::Hunt || b.profile == BotProfile::Loot || IsAdventurer(b); }
inline bool PicksUpDrops(const Bot& b) { return b.profile == BotProfile::Loot || IsAdventurer(b); }
inline bool ChatsOften(const Bot& b) { return b.profile == BotProfile::Chat || b.profile == BotProfile::Town; }
// 마을에서 하는 일(거래·경매·마을 채팅·상점)
inline bool IsTownProfile(const Bot& b)
{
	return b.profile == BotProfile::Trade || b.profile == BotProfile::Auction || b.profile == BotProfile::Town || b.profile == BotProfile::Shop;
}
inline bool InDungeonRoom(const Bot& b) { return b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON); }
inline bool GoesDungeon(const Bot& b) { return GConfig.dungeon || b.profile == BotProfile::Dungeon; }
inline bool OnTownTrip(const Bot& b) { return b.trip != TripStage::None; }
inline bool UsesHuntSpot(const Bot& b) { return b.profile == BotProfile::Solo || b.profile == BotProfile::Party; }
// 모험가 봇이 할 곳으로 가는 중인가(마을 방문·사냥터로 이동·던전 입구로 이동). 이동하는 동안에는 싸우거나 줍지 않는다
inline bool IsTraveling(const Bot& b)
{
	if (!IsAdventurer(b)) return false;
	if (OnTownTrip(b)) return true;
	if (UsesHuntSpot(b)) return !b.atHuntSpot;
	return !InDungeonRoom(b) || (b.dungeonExitAtUs != 0 && NowUs() >= b.dungeonExitAtUs);
}
inline bool MovesFreely(const Bot& b) { return b.profile != BotProfile::Idle && b.profile != BotProfile::Auction; }

// ---------------------------------------------------------------- Room 이동·던전 포털 상수
inline constexpr float PORTAL_STOP_CM = 150.f;   // 사냥 봇이 포털 앞에서 멈추는 거리(포털 반경 300cm 안쪽)
inline constexpr float PORTAL_SEND_CM = 200.f;   // 이 거리 안에 들어오면 CS_PORTAL을 보낸다
inline constexpr int DUNGEON_ENTRANCE_PORTAL = 100;
inline constexpr int DUNGEON_EXIT_PORTAL = 900;
inline constexpr float NPC_STOP_CM = 200.f;      // NPC 앞에서 멈추는 거리(이용 거리 EconomyTable.ShopRangeCm 안쪽)
inline constexpr float NPC_USE_CM = 350.f;       // 이 거리 안이면 NPC에 요청한다

#pragma pack(push, 1)
struct Header { uint16_t size; uint16_t id; };
#pragma pack(pop)


// ---------------------------------------------------------------- 이동·포털 도우미 (Bot/BotMovement.cpp)
// 패킷의 client_time_ms — 봇 시계(us)를 ms로. 서버는 두 패킷의 차이만 쓴다
inline uint64_t ClientTimeMs(long long nowUs) { return static_cast<uint64_t>(nowUs / 1000); }
float MaxStep(const Bot& b, long long now);
void SendMove(Bot& b, long long now, float nx, float ny, float yaw, Protocol::MoveState state);
void StepToward(Bot& b, float tx, float ty, float stride, float& nx, float& ny, float& yaw);
bool ClampGoalToPath(Bot& b);
const vector<pair<float, float>>& HuntSpawns(const Bot& b);
bool IsTownDoorPortal(float id);
const array<float, 3>* NearestTownPortal(const Bot& b);
const array<float, 3>* HuntTownPortal(const Bot& b);
bool InTownRoom(const Bot& b);
bool WandersTown(const Bot& b);
bool IsFieldDoorPortal(float id);
const array<float, 3>* TownBoundPortal(const Bot& b);
const array<float, 3>* DoorPortalGoal(const Bot& b);
const array<float, 3>* FindPortal(const Bot& b, int id);
bool IsNear(const Bot& b, float x, float y, float rangeCm);
// 모험가·Shop 봇이 지금 걸어갈 곳(사냥터·던전 입구·NPC)과 멈출 거리. 없으면 false
bool TravelGoal(const Bot& b, float& x, float& y, float& stopCm);

// ---------------------------------------------------------------- 사냥터 (Bot/BotHuntSpot.cpp)
void UpdateHuntSpot(Bot& b, long long now);
void LeaveHuntSpot(Bot& b);
// 싸울 수 있는 가장 가까운 몬스터. 사냥터가 있는 봇은 그 둘레의 몬스터만 본다. 없으면 0
int NearestTarget(const Bot& b, float& x, float& y);

// ---------------------------------------------------------------- 마을 방문 (Bot/BotTownTrip.cpp)
void UpdateTownTrip(Bot& b, long long now);

// ---------------------------------------------------------------- 아이템 요청 (Bot/BotItemActs.cpp)
void SendItemAct(Bot& b, long long now, BotItemAct act, uint16_t packetId, const google::protobuf::Message& msg);
void EndItemAct(Bot& b, SampleBuffer& samples, bool ok);
void ExpireItemAct(Bot& b, long long now);
void SendBuy(Bot& b, long long now, int itemId, int count);
void SendSell(Bot& b, long long now, long long itemDbId, long long count);
void UsePotionIfNeeded(Bot& b, long long now);
void UseShopDesk(Bot& b, long long now);
int BagRows(const Bot& b);
long long CountInBag(const Bot& b, int itemId);

// ---------------------------------------------------------------- 파티 묶음 (Bot/BotParty.cpp)
int PartySizeOf(const Bot& b);              // 1 이하면 파티를 맺지 않는다
int PartyMateIndex(const Bot& b, int seat);  // 묶음 안 seat번째 봇의 번호. 없으면 -1
bool IsMyShareOfDrop(const Bot& b, int dropId);   // 파티가 함께 가진 드랍을 한 사람씩 나눠 맡는다

// ---------------------------------------------------------------- 접속·송수신 (Network/BotConnection.cpp)
void CloseBot(Bot& b, bool unexpected);
void ScheduleRetry(Bot& b);
bool FlushPending(Bot& b);
void SendPacket(Bot& b, uint16_t id, const google::protobuf::Message& msg);
void StartConnect(Bot& b);
void OnConnected(Bot& b);
bool ProcessRecvBuffer(Bot& b, SampleBuffer& samples);

// ---------------------------------------------------------------- 서버 패킷 반영 (Packet/BotPacketHandler.cpp)
void HandlePacket(Bot& b, SampleBuffer& samples, uint16_t id, const uint8_t* payload, int len);

// ---------------------------------------------------------------- 워커 (Bot/BotWorker.cpp)
void PublishSnapshot(const vector<Bot>& bots, SnapshotBuffer& out);
void WorkerMain(int workerIndex, int workerCount);
}
