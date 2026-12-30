#pragma once
#include <unordered_map>
#include <array>
#include <filesystem>

struct DB_PlayerInfo {
	int64_t playerUID;
	int64_t accountUID;
	WCHAR playerName[20];
	int32_t playerType;
};

// 추방 기록(Player_Kick_Log.Reason)에 저장하는 값. 바꾸지 않고 뒤에 더한다 — Tools/Account/ban_account.ps1가 같은 값을 읽는다.
enum class KickLogReason : int32_t
{
	AbnormalMove = 1,   // 이동 의심 점수(MoveWatch)
	PacketFlood = 2,    // 받는 패킷 수 상한(RecvLimiter)
};

// 진행 상황 = Player_Info에 저장하는 값(A2.5). 저장할 필드가 늘면 여기에 추가한다 —
// 골드는 여기에 없다(A3.3, D-152): 아이템 트랜잭션 안에서 증감하고 스냅숏으로 덮어쓰지 않는다.
// 비교(operator==)로 "바뀌었는가"를 판단하므로 값을 바꾸는 코드마다 표시를 넣을 필요가 없다.
// 함께 고칠 곳: Player::MakeProgressSnapshot, DbQueries::UpdatePlayerProgress, DatabaseWorker::SavePlayerProgress.
struct DB_PlayerProgress {
	int32_t level = 0;
	int64_t exp = 0;
	int32_t hp = 0;

	bool operator==(const DB_PlayerProgress&) const = default;
};

// 액티브 칸(숫자키 1~5) 수와 칸별 아이템 종류(ItemTable ID, 빈 칸 0). 인덱스 = 칸 번호 - 1 (A3.6, D-154)
constexpr int QUICK_SLOT_COUNT = 5;
using QuickSlotArray = std::array<int32_t, QUICK_SLOT_COUNT>;

// 진행 저장(DatabaseWorker::SavePlayerProgress)의 결과
enum class ProgressSaveResult
{
	Saved,
	Behind,   // DB의 레벨·경험치가 더 커서 쓰지 않았다
	Failed,   // 실행 오류
};

// Player_Item.Location (Docs/Server/ItemsTrade.md "`Player_Item` 테이블")
constexpr int ITEM_LOC_INVENTORY = 1;
constexpr int ITEM_LOC_EQUIPPED = 2;
constexpr int ITEM_LOC_AUCTION = 3;   // 경매 보관(에스크로, A4.3)
constexpr int ITEM_LOC_MAIL = 4;      // 수령함(A4.3)

// Player_Item 한 행 = 아이템 한 개(스택이면 한 묶음) (A3.3, D-153)
struct DB_ItemRow {
	int64_t itemDbId = 0;
	int32_t itemId = 0;
	int32_t count = 0;
	int32_t location = 0;    // ITEM_LOC_*
	int32_t equipSlot = 0;   // 장착 중이면 Protocol::EquipPart(1~7), 아니면 0
	int32_t bagSlot = -1;    // 인벤토리 칸 번호(0부터), 인벤토리가 아니면 -1 (A6.1)
};

// 아이템·골드의 소유가 바뀌는 DB 작업 하나 = 한 트랜잭션(A3.3, D-153·D-165).
// Room 잡이 검증하고 계획을 채워 DatabaseWorker::ExecItemOp로 보내면, 결과와 함께 RoomItems::OnItemOpDone으로 그대로 돌아온다.
// 모든 UPDATE는 기대 상태를 WHERE에 적고, 바뀐 행 수가 계획과 다르면 롤백한다(메모리 검증이 놓친 경우의 두 번째 방어선).
enum class ItemOpKind
{
	Give,       // 개발 지급: 덜 찬 스택 채우기 + 새 행 + 골드 증액 (조립식 쿼리)
	Equip,      // 장착·해제: 옛 장비·자동 해제 방패를 내리고 새 장비를 올린다 (고정 쿼리)
	LoginFix,   // 로그인 때 맞지 않은 장착 행을 인벤토리로 내린다
	Move,       // 인벤토리 칸 옮기기·맞바꾸기 (고정 쿼리, A6.1)
	Pickup,     // 바닥 드랍 줍기: Give와 같은 계획(fills·newCounts·goldDelta)을 쓴다 (고정 쿼리, A3.5)
	Discard,    // 버리기: 인벤토리 행 DELETE, 성공 뒤 바닥 드랍 생성 (고정 쿼리, A3.5)
	Use,        // 소비 아이템 사용: 수량 1 감소(1개였으면 DELETE), 성공 뒤 효과 적용 (고정 쿼리, A3.6)
	Trade,      // 1:1 거래 확정: 양쪽 아이템 이동 + 골드 증감 + Trade_Log 1행 (고정 쿼리, A4.2). playerUID = 요청한 쪽(A)
	ShopBuy,    // 상점 구매: Pickup과 같은 계획·쿼리(fills·newCounts)에 goldDelta = -총액 (L4, D-202)
	ShopSell,   // 상점 판매: 행 DELETE(전량) 또는 수량 감소(일부) + 골드 증액 (고정 쿼리, L4)
	// 경매장(A4.3). 앞의 셋은 Room → AuctionService → DB → AuctionService → Room으로 돌고(RoomItems::StartItemOp), 수령은 서비스를 거치지 않는다
	AuctionRegister,   // 등록: 아이템을 경매 보관(Location 3)으로 + Auction_Listing 1행. 스택 일부면 원래 행 수량 감소 + 새 행
	AuctionBuy,        // 즉시 구매: 등록 State 1 → 2 + 골드 차감 + 아이템을 구매자 수령함(Location 4)으로 + Player_Mail 2행(구매품·판매 대금)
	AuctionCancel,     // 취소: 등록 State 1 → 4 + 아이템을 판매자 수령함으로 + Player_Mail 1행
	MailClaim,         // 수령: 아이템이면 Location 4 → 1(빈 칸), 골드면 증액(상한 안) + Player_Mail 행 삭제
	// 퀘스트(Q1, D-259·D-261). 아이템·골드가 함께 바뀌는 완료와 같은 칸(itemOp)을 쓰도록 수락도 아이템 작업으로 한다 — 둘이 겹치지 않고(BUSY),
	// 결과를 기다리는 동안 Room 이동·접속 정리가 기다리며, 결과 불명이면 접속을 끊어 다음 로그인 때 DB 값을 읽는다.
	QuestAccept,       // 수락: Player_Quest 1행 INSERT(이미 있으면 롤백) (고정 쿼리)
	QuestComplete,     // 완료: State 1 → 2 + 수집품 회수 + 보상 아이템(fills·newCounts) + 보상 골드(goldDelta) (조립식 쿼리)
};

struct DB_ItemOp {
	ItemOpKind kind = ItemOpKind::Give;
	int64_t playerUID = 0;
	long long requestUs = 0;      // 요청을 받은 시각(지표: 요청 → 적용)
	bool forceFail = false;       // 시험용([Debug] DbItemFailEvery): 트랜잭션을 끝에서 일부러 롤백한다

	// Give — Inventory::PlanAdd의 결과
	int32_t itemId = 0;                       // Give: 지급하는 종류(0 = 골드만) / Equip: 새 장비의 종류(0 = 해제)
	struct Fill { int64_t itemDbId; int32_t expectCount; int32_t add; };
	std::vector<Fill> fills;                  // 덜 찬 스택에 더하기 (expectCount = 지금 메모리의 수량)
	std::vector<int32_t> newCounts;           // 새 행의 수량 (행마다)
	std::vector<int32_t> newSlots;            // 새 행이 들어갈 인벤토리 칸 (newCounts와 같은 순서)
	int64_t goldDelta = 0;                    // 골드 증감(0 = 없음)
	int64_t goldMax = 0;                      // 증액 뒤 상한(EconomyTable.GoldMax)

	// Equip
	int32_t equipPart = 0;                    // Protocol::EquipPart
	int64_t newDbId = 0;                      // 올릴 행(0 = 해제만)
	int64_t oldDbId = 0;                      // 그 슬롯에 있던 행(0 = 비어 있었음)
	int64_t offhandDbId = 0;                  // 함께 내리는 방패(0 = 없음)
	int32_t newSlot = -1;                     // 올릴 행이 지금 있는 인벤토리 칸(기대 상태)
	int32_t oldSlot = -1;                     // 옛 장비가 내려갈 칸
	int32_t offhandSlot = -1;                 // 방패가 내려갈 칸

	// LoginFix
	std::vector<int64_t> demoteDbIds;         // Location 2 → 1
	std::vector<int32_t> demoteSlots;         // 내려갈 칸 (demoteDbIds와 같은 순서)

	// Move
	int64_t moveDbId = 0;                     // 옮길 행
	int32_t moveFrom = -1;                    // 지금 칸(기대 상태)
	int32_t moveTo = -1;                      // 대상 칸
	int64_t moveOtherDbId = 0;                // 대상 칸에 있던 행(맞바꿈, 0 = 빈 칸)

	// Pickup — 배치 계획은 Give의 필드(itemId·fills·newCounts·newSlots·goldDelta·goldMax)에 담는다
	int32_t dropId = 0;                       // 줍는 드랍의 오브젝트 id (결과가 오면 이 id로 다시 찾는다)

	// Discard — 버리는 종류는 itemId에 담는다
	int64_t discardDbId = 0;                  // 지울 행
	int32_t discardSlot = -1;                 // 그 행이 지금 있는 칸(기대 상태)
	int32_t discardCount = 0;                 // 그 행의 수량(기대 상태, 바닥 드랍의 수량이 된다)
	float discardX = 0.f, discardY = 0.f, discardZ = 0.f;   // 요청 때의 위치(결과가 왔을 때 방에 없으면 여기에 떨어뜨린다)

	// Trade — RoomTrade::TryExecuteTrade가 채운다. 방의 거래 상태는 tradeId로 다시 찾는다
	struct TradeMove
	{
		int fromSide = 0;          // 0 = A(요청한 쪽)가 내놓음, 1 = B가 내놓음
		int64_t itemDbId = 0;
		int32_t itemId = 0;
		int32_t count = 0;         // 넘기는 수량
		int32_t expectCount = 0;   // 그 행의 지금 수량(기대 상태). count와 같으면 행을 통째로 넘긴다(OwnerId 변경)
		int32_t toSlot = -1;       // 받는 쪽 인벤토리 칸
	};
	int32_t tradeId = 0;
	int64_t tradeOtherUID = 0;                // B의 PlayerId
	std::vector<TradeMove> tradeMoves;        // A가 내놓은 것 먼저, 그다음 B가 내놓은 것
	int64_t tradeGoldA = 0, tradeGoldB = 0;   // 각자 내놓은 골드

	// Use — 쓰는 종류는 itemId에 담는다
	int64_t useDbId = 0;                      // 1개를 쓸 행
	int32_t useExpectCount = 0;               // 그 행의 지금 수량(기대 상태)

	// ShopSell — 파는 종류는 itemId, 받는 골드는 goldDelta·goldMax에 담는다. ShopBuy는 Pickup과 같은 필드(goldDelta는 음수)
	int64_t sellDbId = 0;                     // 팔 행
	int32_t sellExpectCount = 0;              // 그 행의 지금 수량(기대 상태)
	int32_t sellCount = 0;                    // 파는 수량(1 ~ sellExpectCount, 같으면 행을 지운다)

	// 경매장(A4.3). AuctionRegister — 올리는 종류는 itemId에 담는다
	int64_t auctionDbId = 0;                  // 올릴 행
	int32_t auctionExpectCount = 0;           // 그 행의 지금 수량(기대 상태)
	int32_t auctionCount = 0;                 // 올리는 수량(1 ~ auctionExpectCount, 같으면 행을 통째로 경매 보관으로 옮긴다)
	int32_t auctionSlot = -1;                 // 그 행이 지금 있는 칸(기대 상태)
	int64_t auctionUnitPrice = 0;             // 1개당 가격(D-281). AuctionBuy에서는 서비스가 목록의 값을 적는다(로그·알림용)
	int32_t auctionDurationSec = 0;           // 등록 기간(EconomyTable.AuctionDurationSec)
	// AuctionBuy·AuctionCancel
	int64_t listingId = 0;                    // 대상 등록
	int32_t auctionBuyCount = 0;              // AuctionBuy: 사는 수량(1 ~ 남은 수량, D-281). 서비스가 예약하고, 결과가 오면 예약을 돌려준다
	int64_t auctionGold = 0;                  // AuctionBuy: 요청 때의 보유 골드(서비스가 수량 × 단가와 비교한다 — 서비스는 Player를 만지지 않는다)
	int64_t auctionSellerUID = 0;             // AuctionBuy: 서비스가 목록에서 적는다(판매자 — 판매 알림을 붙일 자리)
	// MailClaim — 골드 상한은 goldMax에 담는다
	int64_t mailId = 0;
	int32_t claimSlot = -1;                   // 아이템이면 들어갈 인벤토리 칸(-1 = 빈 칸 없음 — 아이템 우편이면 DB가 INVENTORY_FULL로 거부)
	// AuctionBuy: 서비스가 목록에서 적는다 — 팔린 물건의 종류(판매자에게 보내는 수령함 알림용, D-262). itemId는 DB 바인딩에 쓰므로 따로 둔다.
	// 팔린 수량은 auctionBuyCount
	int32_t auctionItemId = 0;

	// 퀘스트(Q1). QuestAccept는 questId만 쓴다.
	// QuestComplete — 보상 아이템은 Give의 필드(itemId·fills·newCounts·newSlots)에, 보상 골드는 goldDelta·goldMax에 담는다.
	//   보상 배치 계획은 "회수를 적용한 뒤의 인벤토리"로 세운 것이다(쿼리도 회수 → 추가 순서 — 회수로 빈 칸을 보상이 다시 쓸 수 있다).
	struct QuestTake { int64_t itemDbId; int32_t expectCount; int32_t take; };   // take = expectCount면 행을 지운다
	int32_t questId = 0;
	int32_t questProgress = 0;                // 완료 때 함께 적는 처치 수(진행 저장이 늦었어도 완료 행에 최종 값이 남는다). 수집형은 0
	int32_t questTakeItemId = 0;              // 회수하는 종류(수집형의 TargetId, 처치형은 0)
	std::vector<QuestTake> questTakes;        // 회수 계획(수량이 적은 스택부터)
	int32_t newLevel = 0;                     // 보상 경험치를 더한 레벨(0 = 경험치를 쓰지 않음 — 보상이 없거나 최대 레벨)
	int64_t newExp = 0;                       // 보상 경험치를 더한 경험치
};

struct DB_ItemOpResult {
	bool success = false;
	bool unknown = false;            // 실패인데 롤백이 확인되지 않았다(실행 오류·읽기 오류·결과 행 없음). DB에 반영됐을 수도 있다
	bool committed = false;          // 성공 상태 행을 읽어 커밋을 확인했다. unknown과 함께 참이면 커밋됐지만 나머지 결과(새 행 번호·잔액)를 다 읽지 못한 것이다
	std::vector<int64_t> newDbIds;   // Give: newCounts 순서대로 발급된 ItemDbId
	int64_t gold = -1;               // 골드를 바꿨으면 바뀐 뒤 잔액, 아니면 -1
	int64_t gold2 = -1;              // Trade: 상대(B)의 바뀐 뒤 잔액, 골드가 오가지 않았으면 -1
	// 경매장(A4.3)
	int32_t auctionResult = 0;       // 실패 사유(Protocol::AuctionResult, 0 = 없음): 서비스가 거부했거나(DB에 가지 않음) DB가 사유를 알려 줌(수령)
	int64_t listingId = 0;           // AuctionRegister: 새 등록의 ListingId
	int64_t auctionRemain = 0;       // AuctionBuy: 성공이면 DB의 남은 수량, NOT_ENOUGH_COUNT면 서비스가 본 남은 수량(예약 제외) — SC_AUCTION_RESULT.remain (D-281)
	int64_t claimDbId = 0;           // MailClaim: 받은 아이템 행(골드 우편이면 0)
	int32_t claimItemId = 0;
	int32_t claimCount = 0;
	std::vector<int64_t> expiredIds; // 만료 묶음: 실제로 만료 처리된 ListingId
};

// 판매 중인 경매 등록 한 건(Auction_Listing State 1). 서버 시작 때와 판매자 목록을 다시 맞출 때 읽는다 (A4.3)
struct DB_AuctionListing {
	int64_t listingId = 0;
	int64_t sellerUID = 0;
	int32_t itemId = 0;
	int32_t count = 0;               // 남은 수량
	int64_t unitPrice = 0;           // 1개당 가격 (D-281)
	int32_t remainSec = 0;           // 만료까지 남은 초(지났으면 0 이하). DB 시계 기준 — 받은 쪽이 서버 시계로 바꾼다
};

// 수령함 한 건(Player_Mail + 아이템이면 그 Player_Item 행의 종류·수량) (A4.3)
struct DB_MailRow {
	int64_t mailId = 0;
	int32_t kind = 0;                // 1 판매 대금 · 2 구매품 · 3 만료 반환 · 4 취소 반환
	int64_t gold = 0;
	int32_t itemId = 0;              // 아이템 우편이 아니면 0
	int32_t count = 0;
	int64_t listingId = 0;
};

// Player_Quest 한 행 = 받은 퀘스트 하나 (Q1). 행이 없으면 받지 않은 퀘스트다
struct DB_QuestRow {
	int32_t questId = 0;
	int32_t state = 0;       // 1 진행 중 · 2 완료 (= Protocol::QuestState)
	int32_t progress = 0;    // 처치형의 처치 수. 수집형은 0
};

// 저장할 퀘스트 진행(진행 중인 처치형 가운데 DB 값보다 커진 것): (QuestId, Progress) (Q1)
using QuestProgressList = std::vector<std::pair<int32_t, int32_t>>;

struct DB_PlayerData {
	int64_t playerUID;
	int32_t level;
	int64_t exp;
	int32_t hp;
	int64_t gold;
	int32_t neverSaved;   // 1 = 진행 상황을 저장한 적이 없다(Player_Info.UpdatedAt NULL) — 가입 직후, A2.5 전에 만든 캐릭터
	QuickSlotArray quickSlots{};   // Player_QuickSlot (빈 칸 0). 검증은 Player::InitFromDb가 한다 (A3.6)
	
	// Player_Item 행 중 인벤토리(Location 1)·장착(Location 2). ItemDbId 순. 검증은 Player::InitFromDb가 한다.
	std::vector<struct DB_ItemRow> items;

	int32_t hasMail = 0;   // 1 = 수령함(Player_Mail)에 받을 것이 있다 — 처음 입장 때 SC_MAIL_NOTICE(NONE)로 알린다 (D-262)
	// Player_Quest 행 전부(진행 중 + 완료). QuestId 순. 검증은 Player::InitFromDb가 한다 (Q1)
	std::vector<struct DB_QuestRow> quests;
};

enum class HitShape
{
	Sector,     // 부채꼴 (근거리 즉시 타격)
	Line,       // 직선 (원거리 관통/즉시 타격)
	Projectile, // 투사체 (직선 + 단일 대상 + 비행 시간 지연 타격)
	Zone,       // 지면 장판 (지정 지점에 원형 영역을 만들고 지속 시간 동안 주기적으로 피해)
	Pierce,     // 느린 관통 투사체 (조준 방향으로 ProjSpeed로 Range까지 날아가며 폭 안의 대상을 지나갈 때 한 번씩 피해, 벽에서 멈춤 — SK2, D-278)
	Circle,     // 경고 원(몬스터 패턴): 지점마다 반지름 Radius를 TelegraphMs 뒤 한 번 판정. 지점이 여러 개여도 한 사람은 한 번 (보스 전투, D-338)
	Dash        // 경고 돌진(몬스터 패턴): yaw 방향 Range(벽 앞까지)·폭 Width 직사각형을 TelegraphMs 뒤 한 번 판정하고 끝점으로 옮긴다. DurationMs = 이동 시간
};

enum class SkillTargeting
{
	NonTargeted, // 방향/지점을 지정한다
	Targeted      // 대상(액터)을 지정한다
};

// 스킬이 종속되는 무기 타입 (SkillTable.WeaponType, ItemTable.WeaponType). 플레이어는 장착 무기가 정하고(비면 Unarmed),
// 몬스터 스킬은 Monster로 두되 MonsterTable.SkillId로 찾는다. (Docs/Design/DataTables.md "MonsterTable")
enum class WeaponType
{
	None,      // ItemTable: 무기가 아닌 아이템
	Unarmed,
	Sword,
	Bow,
	TwoHandSword, // 양손검(WT1, D-240): 방패 불가, 등 메기 BackSocket_TwoHand
	Monster
};

// 장비 슬롯. 번호 = itemId 첫째 자리 = Protocol::EquipPart (MC3.2)
enum class ItemSlot
{
	None = 0,     // 장착할 수 없는 아이템(소비 아이템). itemId 첫째 자리는 8 (A3.2)
	Head = 1,
	Top = 2,
	Bottom = 3,
	Gloves = 4,
	Boots = 5,
	Weapon = 6,
	Offhand = 7   // 보조손(방패). 한손검 전용 (MC4.2f)
};

// 장비 티어. 번호 = itemId 둘째 자리.
enum class ItemTier
{
	None = 0,     // 티어 없음(소비 아이템)
	Cloth = 1,
	Leather = 2,
	Plate = 3,
	Ornate = 4    // 근위(03등급, IT3)
};

enum class ItemGrade
{
	Common,
	Uncommon,
	Rare,
	Epic     // 03등급 (IT3)
};

// 소비 아이템의 사용 효과 (ItemTable.UseEffect, UE EItemUseEffect와 이름이 같아야 한다)
enum class ItemUseEffect
{
	None,
	HealHp,  // UseValue만큼 HP 회복
	HealMp   // UseValue만큼 MP 회복 (IT3)
};

// ItemTable 중 서버가 읽는 열. 외형(메시·아이콘)은 클라이언트 전용이라 읽지 않는다. 이름은 경매 검색용으로만 읽는다(D-281).
struct ItemData
{
	std::wstring searchName; // DisplayName을 경매 검색용으로 맞춘 것(DataManager::NormalizeSearchText — 공백 제거·영문 소문자)
	int itemId;            // 슬롯(1자리) + 티어(1자리) + 일련번호(2자리). 예: 6101 = 천 한손검, 8001 = HP 물약(슬롯 None = 8, 티어 None = 0)
	ItemSlot slot;
	ItemGrade grade;
	ItemTier tier;
	WeaponType weaponType; // 무기만 Sword/Bow, 나머지는 None
	int bonusAttackDamage; // 무기만
	int bonusMaxHp;        // 방어구·방패만 (무기는 0)
	int bonusMaxMp;        // 투구만 (IT3, 나머지는 0)
	bool starter;          // 가입 시 기본 장비 (슬롯당 최대 1개, MC3.3)
	int requiredLevel;     // 장착(소비 아이템은 사용)에 필요한 레벨 (D-156)
	int maxStack;          // 한 칸에 겹치는 최대 수량. 장비는 1
	ItemUseEffect useEffect; // 장비는 None
	int useValue;          // HealHp·HealMp: 회복량
	int useCooldownMs;     // 같은 아이템 종류의 재사용 시간
	int sellPrice;         // 상점에 팔 때 1개당 받는 골드. 0 = 팔 수 없음 (L4, D-201)
};

// ShopTable 한 행 = 상점 하나가 파는 품목 하나 (L4, D-201). 서버 전용 — 구매가는 SC_SHOP_OPEN으로 알린다.
struct ShopData
{
	int id;
	int shopId;
	int itemId;
	int buyPrice;    // 1개 값. 그 아이템의 sellPrice 이상(사서 되팔아 골드가 늘지 않게)
};

// NpcTable 한 행 = NPC 종류 하나 (L4, D-202). Npc 마커의 npcTemplateId = ObjectInfo.template_id. 서버·UE. UE는 Mesh·IdleAnim·DisplayName만 읽는다.
constexpr int NPC_EQUIP_SLOTS = 7;   // Protocol::EquipPart 1~7 = ItemSlot 1~7
struct NpcData
{
	int templateId;
	std::string displayName;   // UTF-8
	int shopId;                // 0 = 상점 없음
	int auction;               // 1 = 경매 관리인(등록·취소·수령은 이 NPC 근처에서만 — A4.3, D-234). 상점과 겸하지 않는다
	int body;                  // Protocol::PlayerType (1 MALE, 2 FEMALE)
	int equip[NPC_EQUIP_SLOTS]; // 슬롯 순서(Head·Top·Bottom·Gloves·Boots·Weapon·Offhand)의 itemId, 0 = 없음
	bool hasQuest;             // QuestTable의 어느 행이 이 NPC를 가리킨다(로더가 QuestTable을 읽으며 켠다) = 퀘스트 NPC. 상점·경매와 겸하지 않는다 (Q1)
};

// QuestTable 한 행 = 퀘스트 하나 (Q1, D-259·D-261 — Docs/Design/DataTables.md "QuestTable"). 서버·UE 공용 CSV이고 이름·설명은 클라이언트 전용이라 읽지 않는다.
// 한 번만 할 수 있고 순서가 없다. RecommendLevel은 안내용이라 서버는 범위만 검사한다(수락을 막지 않는다).
enum class QuestKind
{
	Kill,      // targetId = MonsterTable ID를 count마리 처치(처치 인정 — RoomQuest::CreditKill)
	Collect    // targetId = ItemTable ID를 count개 제출(완료할 때 인벤토리에서 회수)
};

struct QuestData
{
	int questId;         // 1 이상
	int npcId;           // 주고 완료를 받는 NPC(NpcTable ID). 상점·경매 NPC가 아니어야 한다
	QuestKind kind;
	int targetId;
	int count;           // 1 이상. Collect는 인벤토리에 담을 수 있는 수(MaxStack × InventorySlots) 이하
	int recommendLevel;  // 1 ~ 최대 레벨
	int rewardExp;       // 0 이상
	int rewardGold;      // 0 ~ EconomyTable.GoldMax
	int rewardItemId;    // 0 = 아이템 보상 없음
	int rewardItemCount; // rewardItemId가 있으면 1 ~ 그 아이템의 MaxStack, 없으면 0
};

// DropTable 한 행 = 몬스터 한 종류가 떨어뜨릴 수 있는 것 하나. 처치 때 그 몬스터의 모든 행을 각각 독립으로 굴린다 (D-157). 서버 전용.
struct DropData
{
	int id;
	int monsterId;
	int itemId;      // 0 = 골드
	int dropRate;    // 만분율 (10000 = 100%)
	int minCount;    // 아이템 수량 또는 골드 금액 범위
	int maxCount;
};

// 드랍 롤 결과 하나. itemId 0 = 골드(count = 금액)
struct DropResult
{
	int itemId;
	int count;
};

// EconomyTable(행 1001 하나): 인벤토리·드랍·거래·경매 수치. 서버 전용 (Docs/Design/DataTables.md "EconomyTable")
struct EconomyData
{
	int inventorySlots;          // 인벤토리 칸 수(장착품 제외)
	int itemMinIntervalMs;       // 같은 플레이어의 아이템 요청 최소 간격
	int goldMax;                 // 보유 골드 상한
	int dropOwnerSec;            // 막타 소유 시간
	int dropLifeSec;             // 드랍이 사라지기까지 (dropOwnerSec 이상)
	int dropScatterCm;           // 사망 지점에서 흩뿌리는 반경
	int pickupRangeCm;           // 줍기 거리
	int maxDropsPerRoom;         // 방 하나의 드랍 상한
	int tradeRangeCm;            // 거래 요청·유지 거리
	int tradeRequestTimeoutSec;  // 요청 응답 대기
	int tradeTimeoutSec;         // 수락부터 완료까지
	int tradeMaxItems;           // 한 사람이 올리는 아이템 수
	int auctionDurationSec;      // 등록 기간
	int auctionMaxListings;      // 1인 등록 수
	int auctionMinPrice;         // 1개당 가격 하한 (D-281)
	int auctionMaxPrice;         // 1개당 가격 상한. 총액(단가 × 수량)은 GoldMax 이하
	int auctionMailPageSize;     // 수령함을 한 번에 읽는 수
	int auctionExpireCheckSec;   // 만료 검사 주기
	int auctionPageRows;         // 클라이언트 한 쪽 줄 수 (D-281)
	int auctionFetchRows;        // 검색 응답 한 번의 줄 수(AuctionPageRows의 배수)
	int auctionSearchIntervalMs; // 검색·새로고침 간격
	int auctionActionIntervalMs; // 정렬 변경·다음 묶음·내 목록·구매·등록·취소·수령 간격
	int shopRangeCm;             // 상점 NPC 이용 거리 (L4)
	int partyMaxMembers;         // 파티 정원 (DG2, D-217)
	int partyInviteTimeoutSec;   // 파티 초대 응답 대기
	int partyInviteIntervalMs;   // 한 사람이 초대를 보내는 최소 간격
	int combatHoldMs;            // 마지막으로 때리거나 맞은 뒤 이 시간 동안 전투 중 (D-255)
	int hpRegenIntervalSec;      // HP: 전투 밖에서만 이 주기(초)마다
	int hpRegenPercent;          // HP 회복량 = 최대치 × 이 값 %
	int mpRegenPercentCombat;    // MP: 초당 최대치의 이 % (전투 중)
	int mpRegenPercentIdle;      // MP: 초당 최대치의 이 % (전투 밖)
};

// EconomyTable의 유일한 행
constexpr int ECONOMY_ID = 1001;

// AccountTable(행 1001 하나): 계정 입력 규칙·로그인 실패 잠금 (SV1, D-372). 서버·UE 공용(UE DT_AccountTable)
struct AccountData
{
	int idMinLen;        // ID 글자 수(영문·숫자·밑줄)
	int idMaxLen;        // 캐릭터 이름 = ID라 이름 버퍼(WCHAR[20]) 안이어야 한다(19 이하)
	int pwMinLen;        // 비밀번호 글자 수(출력 가능 ASCII)
	int pwMaxLen;        // DB 바인딩 버퍼(WCHAR[50]) 안(49 이하)
	int loginFailLimit;  // 틀린 비밀번호 연속 이 횟수면 잠근다
	int loginLockSec;    // 잠금 시간(초)
};

constexpr int ACCOUNT_ID = 1001;

struct SkillData
{
	int skillId;
	WeaponType weaponType; // 이 스킬을 쓰는 무기 타입 (무기 종속)
	int slot;             // 0 = 기본 공격, 1~5 = 스킬 슬롯
	SkillTargeting targeting;
	float castRange;       // Targeted: 대상까지 최대 거리, Zone: 지점까지 최대 거리
	HitShape hitShape;
	int hitDelayMs;     // 발사 선딜레이 (손에서 이펙트가 떠나는 시간)
	int cooldownMs;     // 스킬 쿨타임(시전 순간부터). 기본 공격은 0
	int animMs;         // 행동 시간 = 애니메이션 1회. 이 동안 다음 시전 불가. 기본 공격은 AttackSpeed로 나눈다
	int moveLockMs;     // 이동 잠금: 시전부터 휘두르기가 끝날 때까지(몽타주 Swing End 노티파이) 플레이어 이동을 받지 않는다. 0 = 잠그지 않음. 기본 공격은 AttackSpeed로 나눈다 (D-199)
	float radius;       // 부채꼴 반경
	float angle;        // 부채꼴 각도
	float range;        // 투사체/직선 사거리
	float width;        // 투사체/직선 폭
	int baseDamage;
	float projSpeed;    // 투사체 이동 속도 (units/sec)
	float projStartFwdCm; // 관통 투사체 출발점 = 시전자 중심 + 앞으로 이만큼(클라이언트 화살과 같은 값, FP1 D-288)
	int durationMs;      // Zone: 장판 지속 시간, Dash: 돌진 이동 시간(클라이언트 연출, 행동 잠금에 더함)
	int tickMs;          // Zone: 한 대상에게 피해를 주는 최소 간격
	float aimMoveSpeedMul; // 스킬 조준 중 이동 속도 배율 (0 < 값 <= 1, MC4.2d-1)
	int aimMaxMs;          // 스킬 조준 최대 유지 시간. 0 = 조준할 수 없는 스킬 (기본 공격은 항상 0)
	int mpCost;            // 시전에 드는 MP(플레이어만 — 몬스터는 MP가 없어 무시). 0 이상 (A2.3b, D-253)
	int attackScale;       // 공격력 반영(정수 %, 0~1000): 피해 = baseDamage + 시전자 공격력 × attackScale / 100 (D-112·D-253)
	int maxTargets;        // Pierce: 이만큼 맞히면 투사체가 멈춘다. 0 = 제한 없음(관통) (몬스터 AI 유형, D-334)
	int telegraphMs;       // 몬스터 경고 시간(Circle·Dash만 > 0): 시전 순간 경고를 보내고 이만큼 뒤 판정. HitDelayMs는 몽타주 안의 타격 시각(보스 전투, D-336)
};

// 스킬이 닿는 거리(시전자 중심 기준, 대상 몸 반경은 빼고): Targeted = CastRange, Pierce·Line·Projectile = Range, 그 밖 = Radius.
// 몬스터가 "공격할 수 있는 거리"를 정할 때 쓴다 (D-334)
inline float GetSkillReachCm(const SkillData& skill)
{
	if (skill.targeting == SkillTargeting::Targeted) return skill.castRange;
	if (skill.hitShape == HitShape::Pierce || skill.hitShape == HitShape::Line || skill.hitShape == HitShape::Projectile || skill.hitShape == HitShape::Dash) return skill.range;
	return skill.radius;
}

// 피해 공식(D-112·D-253): 스킬 BaseDamage + 시전자 공격력 × AttackScale ÷ 100 (정수, 플레이어·몬스터 공통, 시전 순간 확정)
inline int ComputeSkillDamage(const SkillData& skill, int attackDamage)
{
	return skill.baseDamage + static_cast<int>(static_cast<long long>(attackDamage) * skill.attackScale / 100);
}

// 캐릭터 기본 스탯 묶음. 플레이어는 PlayerStatTable(레벨별, 체형 공용), 몬스터는 MonsterTable(종류별)에서 읽는다.
// 피해 = 스킬 BaseDamage + 시전자 attackDamage × 스킬 AttackScale ÷ 100 (시전 순간 확정 — ComputeSkillDamage). 플레이어는 여기에 장비 보너스가 더해진다(MC3.2).
struct StatData
{
	int maxHp;
	int attackDamage;
	float attackSpeed;  // 기본 공격 애니메이션 재생 배율 (행동 시간·판정 시점 ÷ attackSpeed)
	float moveSpeed;
	int maxMp = 0;      // 플레이어만(PlayerStatTable.MaxMp, A2.3b). 몬스터는 MP가 없어 0
	int expToNext = 0;  // 플레이어만(PlayerStatTable.ExpToNext): 이 레벨에서 다음 레벨까지 경험치. 최대 레벨 행은 0
};

// 플레이어가 처음 갖는 레벨. 최대 레벨은 PlayerStatTable의 마지막 행(DataManager::GetPlayerMaxLevel, 지금 30 — D-251).
constexpr int PLAYER_START_LEVEL = 1;

// 전투 판정·자연 회복 수치(COMBAT_HOLD_MS 등)는 EconomyTable 열에서 읽는다(D-255, DataManager::GetEconomy)
// 회복량 = 최대치 × 비율 ÷ 100을 반올림, 최소 1
inline int RegenAmount(int maxValue, int percent) { return std::max(1, static_cast<int>((static_cast<long long>(maxValue) * percent + 50) / 100)); }

struct MonsterData
{
	int templateId;           // MonsterTable.Name(1001~) = 스폰 마커의 monsterTemplateId = ObjectInfo.template_id
	int skillId;              // 기본 공격 스킬 (SkillTable, WeaponType = Monster)
	StatData stat;            // 몬스터 고정 스탯(공격력 포함)
	int respawnMs;            // 사망 후 리스폰까지의 시간
	int deathRemoveDelayMs;   // 사망 연출을 위해 시체를 남겨 두는 시간
	int hitStunMs;            // 피격 후 행동(공격)이 막히는 시간. 피격 모션 길이에 맞춘다
	int wanderRadiusCm;       // 대기 중 배회: 홈(스폰된 자리)에서 이 반경 안 임의 지점
	int aggroRangeCm;         // 인식 범위(몬스터 기준): 이 안의 플레이어를 먼저 공격한다. 0 = 비선공(맞아야 추격) (L3, D-193)
	int leashRangeCm;         // 추격 제한(홈 기준): 홈에서 이만큼 멀어지면 추격을 끊고 돌아간다
	int returnMode;           // 복귀 방식: 0 = 걸어서 복귀(피해 받음, HP 유지) / 1 = 복귀 중 피해 무시 + 홈 도착 시 HP 전량 회복
	float scale;              // 크기 배율(클라이언트 표시용 — 서버는 범위만 검사한다) (MN1, D-198)
	int bodyRadiusCm;         // 몸 반경: 이 몬스터를 맞히는 판정(부채꼴 반경·직선 폭·장판 반경·대상 지정 사거리)에 더한다. 기준 캡슐 반경 42cm × scale
	int level;                // 표시 레벨(이름표용 — 서버 판정에는 쓰지 않는다, A2.3b). 1 이상
	int exp;                  // 처치 경험치(막타 + 시야 안 파티원이 나눈다 — RoomGrowth::GrantKillExp). 0 이상
	int callRadiusCm;         // 무리 호출 반경: 맞거나 대상을 잡을 때 같은 스폰 지점의 이 반경 안 몬스터를 부른다. 0 = 부르지 않음 (D-334)
	int keepRangeCm;          // 원거리형: 대상이 이보다 가까우면 물러난다. 0 = 근접형. 기본 공격 사거리보다 작아야 한다 (D-334)
};

// MonsterSkillTable.Aim — 패턴 스킬이 노리는 곳 (D-336)
enum class MonsterSkillAim
{
	Target,   // 대상 발밑·대상 방향
	Self,     // 시전자 중심
	Spread    // 시야 안 대상 가능 플레이어 최대 targetCount명의 발밑(모자라면 대상 주변 지점)
};

// MonsterSkillTable(서버. UE는 서버 없는 패턴 미리보기에만): 몬스터가 기본 공격 말고 언제 어떤 스킬을 쓰나 (D-336, Docs/Design/DataTables.md "MonsterSkillTable")
struct MonsterSkillData
{
	int id;
	int monsterId;
	int phase;            // 0 = 모든 단계, 1부터 = 그 단계에서만
	int skillId;          // SkillTable(WeaponType Monster, Slot 1)
	int weight;           // 쓸 수 있는 행 중 고를 비율(> 0)
	float minRangeCm;     // 대상까지 수평 거리(몸 반경 제외)가 이 범위 안일 때만
	float maxRangeCm;
	int cooldownMs;       // 이 행의 쿨타임(시전 순간부터)
	MonsterSkillAim aim;
	int targetCount;      // Spread: 노리는 사람 수. Target·Self는 1
	int repeat;           // 같은 스킬을 다시 조준해 반복하는 횟수(1 = 한 번)
	int repeatGapMs;      // 반복 사이 간격
};

// MonsterPhaseTable.Trigger — 단계에 들어가는 조건 (D-336)
enum class MonsterPhaseTrigger
{
	Start,        // 1단계(처음·리셋)
	HpBelowPct    // HP가 TriggerValue% 아래로 처음 내려갈 때 한 번
};

// MonsterPhaseTable(서버 + UE — UE는 NoticeText만): 보스 단계 (보스 전투, D-338, Docs/Design/DataTables.md "MonsterPhaseTable"). 행이 없는 몬스터는 계속 1단계
struct MonsterPhaseData
{
	int id;               // 행 번호(SC_BOSS_PHASE.phase_row_id — 클라이언트가 문구를 찾는다)
	int monsterId;
	int phase;            // 1부터 빠짐없이
	MonsterPhaseTrigger trigger;
	int triggerValue;     // HpBelowPct: 1~99, 단계가 오를수록 작다
	int enterSkillId;     // 단계에 들어가는 순간 쓰는 패턴 스킬. 0 = 없음
};

// 몬스터 복귀 방식(MonsterTable.ReturnMode)
constexpr int MONSTER_RETURN_WALK = 0;
constexpr int MONSTER_RETURN_EVADE = 1;

// SpawnTable(서버 전용): 구역(맵 로직 JSON 스폰 마커의 zoneName)마다 놓을 몬스터. 한 구역에 여러 행이면 스폰 지점마다 행별 수만큼 섞어 놓는다 (L3, D-194)
struct SpawnData
{
	int id;
	std::string mapName;      // WorldTable.MapName
	std::string zone;         // 스폰 마커의 zoneName
	int monsterTemplateId;    // MonsterTable ID
	int countPerSpawn;        // 스폰 지점 하나에 놓는 수
	int respawnMs;            // 사망 후 리스폰까지. 0 = MonsterTable.RespawnSec 을 쓴다, -1 = 다시 나오지 않는다(RespawnSec -1 — 던전, DG3c)
};

// MovementTable 중 서버가 쓰는 열. 이동 속도 자체는 스탯(PlayerStatTable·MonsterTable의 MoveSpeed)을 쓰고, 여기는 검증 허용치만 둔다.
struct MovementData
{
	int id;
	float speedTolerance;      // 허용 속도 배율 (MoveSpeed × 배율까지 인정)
	int moveBudgetMs;          // 이동 거리 예산을 최대 몇 ms 분량까지 모아 둘지 (지연으로 몰려 온 패킷 흡수)
	int moveSlackMs;           // 예산을 이 시간만큼의 이동 거리(이동 속도 스탯 기준)까지 넘겨 써도 받는다. 넘겨 쓴 거리는 빚으로 남아 이후 시간으로 갚는다
	int maxLateMs;             // 막혔다가 늦게 온 이동을 최대 이만큼까지 보낸 시각대로 인정한다 (PlayerClock)
	int maxEarlyMs;            // 클라이언트 시각이 도착보다 앞서도 되는 만큼 — 도착 간격의 흔들림 (PlayerClock)
	float navToleranceCm;      // 목표가 내비메시 경계 밖으로 이만큼(수평)까지는 허용. 직선이 막혀도 목표가 이 안이고 돌아가는 길이 직선과 비슷하면 받는다(NavmeshManager::CanMove). 벽 건너편은 돌아가는 길이 길어 거부된다
	int weaponSwapLockMs;      // 무기 슬롯이 바뀌면(착용·해제) 이 시간 동안 공용 행동 잠금 (MC3.2)
	int equipMinIntervalMs;    // 같은 캐릭터의 장착 요청 최소 간격 (MC3.2)
	int aimMinIntervalMs;      // 같은 캐릭터의 스킬 조준 켜기 요청 최소 간격 — 끄기는 제한하지 않는다 (MC4.2d-1)
	int moveLockSlackMs;       // 이동 잠금(SkillTable.MoveLockMs) 동안 인정하는 이동 거리 합계(이동 속도 스탯으로 이 시간만큼 가는 거리). 시전 순간 서버가 아는 위치는 마지막 이동 패킷(최대 전송 간격만큼 전)이라 그 차이를 받아 준다 (D-199)
	float standUpCm;           // 서기 높이: 플레이어 z(캡슐 중심) = 내비메시 바닥 + 이 값(BP_Player 캡슐 반높이). 더미 배치도 이 값을 쓴다 (SV8)
	float heightToleranceCm;   // 이동 z가 서기 높이에서 이만큼 넘게 어긋나면 서버가 서기 높이로 바로잡는다(보정은 보내지 않음, SV8)

	// 통과한 이동의 저장 z(SV8): 클라이언트 z가 서기 높이(floorZ + standUpCm) ± heightToleranceCm 안이면 그대로, 밖이면 서기 높이.
	// 안을 그대로 두는 까닭: 서버 내비메시는 높이를 성기게 찍어(지형과 최대 약 20cm) 바닥으로 덮어쓰면 다른 사람 화면에서 뜨거나 묻힌다.
	float ResolveMoveZ(float clientZ, float floorZ) const
	{
		const float standZ = floorZ + standUpCm;
		return std::fabs(clientZ - standZ) > heightToleranceCm ? standZ : clientZ;
	}
};

// MovementTable에서 플레이어 기본값을 담은 행 (클라이언트 UJMDataManager도 같은 행을 쓴다)
constexpr int PLAYER_MOVEMENT_ID = 1001;

// WorldTable: 맵별 시야(AOI) 수치와 부활 규칙. 권위는 서버(클라이언트는 개발 표시 ShowView에만 시야 R·H를 읽는다, ED2).
struct WorldData
{
	int id;
	std::string mapName;   // 맵 파일 이름(GameMap::LoadMapData 인자)과 같아야 한다
	int cellSizeCm;        // AOI 큰 셀 한 변 길이(셀마다 쿼드트리)
	int quadSplitCount;    // 쿼드트리 노드가 이 수를 넘으면 4분할
	int quadMinSizeCm;     // 이 크기보다 작은 노드로는 나누지 않는다
	int viewRadiusCm;      // 목표 시야 반경 R: 이 거리 안의 캐릭터는 반드시 보여야 한다
	int viewHysteresisCm;  // 히스테리시스 H: 나갈 때는 R+H를 넘어야 사라진다(경계 깜빡임 방지)
	int reviveDelaySec;    // 플레이어가 죽은 뒤 이 시간이 지나야 부활 요청(CS_REVIVE)을 받는다 (A2.4)
	int reviveHpPercent;   // 부활 HP = 최대 HP × 이 값 / 100 (최소 1)
	int channelCapacity;   // 채널 하나의 정원(그 채널의 모든 Room 인원 합). 로그인 때 인원이 이 값 미만인 가장 낮은 채널에 배정하고, 모두 찼으면 새 채널을 만든다(WorldService, D-215). Room별 정원은 없다
	int portalCooldownMs;  // 포털을 쓴 뒤 다시 쓸 수 있을 때까지의 시간 (L5, D-203)
	bool isDungeon;        // LevelKind 열이 dungeon — 인스턴스로만 여는 레벨(DG3c, D-225). world = 채널마다 Room을 두는 레벨. 던전 행의 ChannelCapacity는 쓰지 않는다
	int dungeonClearExitSec; // 던전: 우두머리를 잡은 뒤 이 시간이 지나면 안에 있는 사람을 마을로 내보낸다(D-218). world 행은 0
	int aiDecisionMs;      // 몬스터 AI 판단 주기(대상·스킬 고르기). 추격 제한은 이와 따로 방 틱마다 본다 (D-335)
	int aggroSwitchPct;    // 어그로 교체 기준: 다른 플레이어의 누적 피해가 지금 대상의 이 % 이상이면 바꾼다 (D-335)
};

class DataManager
{
public:
	// Common/DataTable/PlayerStatTable.csv, SkillTable.csv, MonsterTable.csv, MonsterPhaseTable.csv, MonsterSkillTable.csv, ItemTable.csv, MovementTable.csv, WorldTable.csv, EconomyTable.csv, DropTable.csv, SpawnTable.csv, ShopTable.csv, NpcTable.csv, QuestTable.csv, AccountTable.csv 를 읽는다. 실패하면 false (서버 시작을 중단해야 한다).
	static bool Init();

	// 몬스터 한 종류의 DropTable 행들. 드랍이 없는 몬스터는 빈 목록
	static const std::vector<DropData>& GetDrops(int monsterId)
	{
		static const std::vector<DropData> kEmpty;
		auto it = _dropTable.find(monsterId);
		return it != _dropTable.end() ? it->second : kEmpty;
	}

	// 처치 1회의 드랍 롤: 그 몬스터의 모든 행을 각각 독립으로 굴려 나온 것을 out에 더한다 (D-157).
	static void RollDrops(int monsterId, std::vector<DropResult>& out);

	// 시험용(--roll-drops <kills>): 몬스터마다 kills번 굴린 드랍 빈도를 기대값과 함께 로그에 남긴다.
	static void LogDropRollTest(int kills);

	// Init이 성공한 뒤에만 부른다.
	static const EconomyData& GetEconomy() { return _economy; }
	static const AccountData& GetAccount() { return _account; }

	// 가입 시 지급하는 기본 장비(ItemTable.Starter = 1), 슬롯 순서
	static const std::vector<const ItemData*>& GetStarterItems() { return _starterItems; }

	// ItemTable 전체(읽기 전용). 더미 봇 외형 고르기(A5.1, D-294)처럼 조건으로 후보를 모을 때 쓴다
	static const std::unordered_map<int, ItemData>& GetItemTable() { return _itemTable; }

	static const ItemData* GetItemData(int itemId)
	{
		auto it = _itemTable.find(itemId);
		if (it != _itemTable.end()) return &it->second;
		return nullptr;
	}

	// 경매 검색용 글자 맞추기(D-281): 공백(스페이스·탭 등)을 지우고 영문 대문자를 소문자로. 아이템 이름과 검색어에 같이 쓴다
	static std::wstring NormalizeSearchText(const std::wstring& text);
	// 이름(searchName)에 정리된 검색어가 들어 있는 아이템 id들(오름차순). 빈 검색어면 빈 목록 — 부르는 쪽이 "전체"로 따로 다룬다
	static std::vector<int> FindItemsByName(const std::wstring& normalizedKeyword);

	static const SkillData* GetSkillData(int skillId)
	{
		auto it = _skillTable.find(skillId);
		if (it != _skillTable.end()) return &it->second;
		return nullptr;
	}

	// 무기 타입의 슬롯에 해당하는 플레이어 스킬. 없으면 nullptr (몬스터 스킬은 MonsterData.skillId로 찾는다)
	static const SkillData* GetSkillBySlot(WeaponType weaponType, int slot)
	{
		auto it = _skillBySlot.find(static_cast<int>(weaponType) * 100 + slot);
		if (it == _skillBySlot.end()) return nullptr;
		return GetSkillData(it->second);
	}

	// 몬스터의 단계 행(MonsterPhaseTable, 단계 순 — [0]이 1단계). 없으면 빈 목록(계속 1단계)
	static const std::vector<MonsterPhaseData>& GetMonsterPhases(int monsterId)
	{
		static const std::vector<MonsterPhaseData> kEmpty;
		auto it = _monsterPhaseTable.find(monsterId);
		return it != _monsterPhaseTable.end() ? it->second : kEmpty;
	}

	// 몬스터의 패턴 스킬 행(MonsterSkillTable, 행 번호 순). 없으면 빈 목록
	static const std::vector<MonsterSkillData>& GetMonsterSkills(int monsterId)
	{
		static const std::vector<MonsterSkillData> kEmpty;
		auto it = _monsterSkillTable.find(monsterId);
		return it != _monsterSkillTable.end() ? it->second : kEmpty;
	}

	static const MonsterData* GetMonsterData(int templateId)
	{
		auto it = _monsterTable.find(templateId);
		if (it != _monsterTable.end()) return &it->second;
		return nullptr;
	}

	// 맵의 한 구역에 놓을 몬스터 행들. 행이 없는 구역은 빈 목록
	static const std::vector<SpawnData>& GetSpawns(const std::string& mapName, const std::string& zone)
	{
		static const std::vector<SpawnData> kEmpty;
		auto it = _spawnTable.find(mapName + "/" + zone);
		return it != _spawnTable.end() ? it->second : kEmpty;
	}

	// 상점 하나의 품목(ShopTable 행 순서). 없는 상점은 빈 목록 (L4)
	static const std::vector<ShopData>& GetShopItems(int shopId)
	{
		static const std::vector<ShopData> kEmpty;
		auto it = _shopTable.find(shopId);
		return it != _shopTable.end() ? it->second : kEmpty;
	}

	static const ShopData* FindShopItem(int shopId, int itemId)
	{
		for (const ShopData& row : GetShopItems(shopId))
			if (row.itemId == itemId) return &row;
		return nullptr;
	}

	static const NpcData* GetNpcData(int templateId)
	{
		auto it = _npcTable.find(templateId);
		if (it != _npcTable.end()) return &it->second;
		return nullptr;
	}

	static const QuestData* GetQuestData(int questId)
	{
		auto it = _questTable.find(questId);
		if (it != _questTable.end()) return &it->second;
		return nullptr;
	}

	static const MovementData* GetMovementData(int id)
	{
		auto it = _movementTable.find(id);
		if (it != _movementTable.end()) return &it->second;
		return nullptr;
	}

	// 플레이어 기본 스탯(체형 공용). 없는 레벨이면 nullptr
	static const StatData* GetPlayerStatData(int level)
	{
		auto it = _playerStatTable.find(level);
		if (it != _playerStatTable.end()) return &it->second;
		return nullptr;
	}
	// 최대 레벨 = PlayerStatTable의 마지막 레벨(1부터 빠짐없이 이어짐을 로더가 확인했다). 이 레벨에서는 경험치를 쌓지 않는다 (A2.3b)
	static int GetPlayerMaxLevel() { return _playerMaxLevel; }

	static const WorldData* GetWorldData(const std::string& mapName)
	{
		auto it = _worldTable.find(mapName);
		if (it != _worldTable.end()) return &it->second;
		return nullptr;
	}

private:
	// Init이 아래 순서대로 부르는 표별 로더(dir = Common/DataTable). 실패하면 오류 로그를 남기고 false.
	// 뒤 표의 검증이 앞 표를 참조하므로 순서를 바꾸지 않는다(의존은 ServerData.cpp의 각 함수 위 주석).
	static bool LoadPlayerStatTable(const std::filesystem::path& dir);
	static bool LoadSkillTable(const std::filesystem::path& dir);
	static bool LoadMonsterTable(const std::filesystem::path& dir);
	static bool LoadMonsterPhaseTable(const std::filesystem::path& dir);
	static bool LoadMonsterSkillTable(const std::filesystem::path& dir);
	static bool LoadItemTable(const std::filesystem::path& dir);
	static bool LoadMovementTable(const std::filesystem::path& dir);
	static bool LoadWorldTable(const std::filesystem::path& dir);
	static bool LoadEconomyTable(const std::filesystem::path& dir);
	static bool LoadDropTable(const std::filesystem::path& dir);
	static bool LoadSpawnTable(const std::filesystem::path& dir);
	static bool ValidateItemSellPrices(const std::filesystem::path& dir);
	static bool LoadShopTable(const std::filesystem::path& dir);
	static bool LoadNpcTable(const std::filesystem::path& dir);
	static bool LoadQuestTable(const std::filesystem::path& dir);
	static bool LoadAccountTable(const std::filesystem::path& dir);

	static inline std::unordered_map<int, SkillData> _skillTable;
	static inline std::unordered_map<int, StatData> _playerStatTable; // key = Level
	static inline int _playerMaxLevel = PLAYER_START_LEVEL;
	static inline std::unordered_map<int, MonsterData> _monsterTable;
	static inline std::unordered_map<int, std::vector<MonsterSkillData>> _monsterSkillTable; // key = monsterId
	static inline std::unordered_map<int, std::vector<MonsterPhaseData>> _monsterPhaseTable; // key = monsterId, 단계 순
	static inline std::unordered_map<int, MovementData> _movementTable;
	static inline std::unordered_map<std::string, WorldData> _worldTable; // key = mapName
	static inline std::unordered_map<int, ItemData> _itemTable;
	static inline std::vector<const ItemData*> _starterItems;
	static inline std::unordered_map<int, std::vector<DropData>> _dropTable; // key = monsterId
	static inline std::unordered_map<std::string, std::vector<SpawnData>> _spawnTable; // key = mapName + "/" + zone
	static inline std::unordered_map<int, std::vector<ShopData>> _shopTable; // key = shopId
	static inline std::unordered_map<int, NpcData> _npcTable; // key = templateId
	static inline std::unordered_map<int, QuestData> _questTable; // key = questId
	static inline EconomyData _economy{};
	static inline AccountData _account{};
	static inline std::unordered_map<int, int> _skillBySlot; // key = (int)WeaponType*100 + slot -> skillId (플레이어 무기 타입만)
};