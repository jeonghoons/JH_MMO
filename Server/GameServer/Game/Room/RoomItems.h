#pragma once
#include "pch.h"

#include "Game/Item/Inventory.h"

class Room;
class Player;

// 아이템 작업 결과 하나를 반영하는 동안의 공통 값(CC8 — 옛 RoomItems::ApplyItemOpResult의 지역 변수와 람다 둘).
// RoomItems::ApplyItemOpResult가 만들어 종류별 반영 함수(각 부품의 Apply*Result)에 넘긴다. 그 호출 안에서만 산다.
// op·result는 ApplyItemOpResult의 인자를 가리키는 참조다 — ctx를 저장하거나 람다에 담아 예약하지 않는다(그 호출이 끝나면 댕글링).
struct ItemOpContext
{
	shared_ptr<Player> player;
	const DB_ItemOp& op;
	const DB_ItemOpResult& result;
	bool inRoom = false;                  // 플레이어가 아직 이 방에 있다(없으면 메모리·패킷 반영을 건너뜀)
	shared_ptr<GameSession> session;      // inRoom일 때만
	long long totalUs = 0;                // 요청 → 결과 시간(지표)
	vector<ItemInstance> changed;         // 바뀐 행(SC_INVENTORY_UPDATE로 보낼 목록)

	// 행 하나의 장착 부위·칸을 바꾸고 changed에 넣는다. slot = 인벤토리 칸(장착하면 -1)
	void SetEquipPart(int64_t dbId, int equipPart, int slot);
	// 들어온 아이템·골드(지급·줍기의 계획 fills·newCounts·goldDelta)를 메모리에 반영하고 본인에게 알린다
	void ApplyAdded();
};

// 아이템 작업(A3.3, D-153): 요청 공통 검사·DB 작업 시작·결과 반영(종류별 분배), 장착·지급·칸 옮기기·줍기·버리기·사용·액티브 칸 요청.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomItems
{
public:
	explicit RoomItems(Room& room) : _room(room) {}

	// 장착 요청(MC3.2·A3.3)을 검증한다. itemDbId = 내 인벤토리의 행(0 = 해제). 통과하면 DB 트랜잭션을 보내고(StartItemOp),
	// 성공 결과가 돌아온 뒤(OnItemOpDone) 메모리에 반영해 SC_CHANGE_EQUIP을 AOI 전체(본인 포함)에 보낸다.
	// 거부·DB 실패는 SC_CHANGE_EQUIP_RESULT를 본인에게만.
	void PlayerChangeEquip(shared_ptr<Player> player, Protocol::EquipPart part, int64_t itemDbId);
	// 개발 지급 명령(A3.3, [Debug] DevCommands). itemId 0 = 골드. 다른 아이템 작업과 같은 경로를 탄다.
	// exp > 0이면 아이템 대신 경험치만 준다(A2.3b — DB 작업 없이 ApplyExpGain, 진행 상황 저장이 DB에 남긴다).
	void PlayerDevGive(shared_ptr<Player> player, int itemId, int64_t count, int64_t exp);
	// 인벤토리 칸 옮기기(A6.1): 대상 칸이 비어 있으면 옮기고, 다른 아이템이 있으면 맞바꾼다. 칸 위치도 DB가 권위라 itemOp 경로를 탄다.
	void PlayerMoveItem(shared_ptr<Player> player, int64_t itemDbId, int toSlot);
	// 줍기(A3.5): 드랍 존재 → 줍는 중 아님 → 거리 → 소유권 → 빈 칸·골드 상한을 검증하고, 드랍에 줍는 중 표시를 한 뒤 DB로 보낸다.
	// 성공하면 드랍 제거(SC_REMOVE_OBJECT) + SC_INVENTORY_UPDATE. 줍는 중인 드랍에 온 다른 요청은 BUSY라 경쟁해도 한 명만 얻는다.
	void PlayerPickupItem(shared_ptr<Player> player, int dropId);
	// 버리기(A3.5, D-155): 인벤토리 위치의 행을 DB에서 지운 뒤, 그 자리 근처에 소유권 없는 드랍을 만든다(스택 통째).
	void PlayerDropItem(shared_ptr<Player> player, int64_t itemDbId);
	// 소비 아이템 사용(A3.6, D-154). itemDbId가 0이면 itemId 종류 중 수량이 적은 스택부터 고른다(액티브 칸).
	// 검증(보유 → 사용 효과 → 레벨 → 생존 → HP 최대 → 재사용 시간 → 요청 간격·진행 중인 작업) 뒤 DB에서 1개를 줄이고,
	// 성공하면 효과를 적용해 SC_USE_ITEM(AOI, 본인 포함) + SC_INVENTORY_UPDATE를 보낸다.
	void PlayerUseItem(shared_ptr<Player> player, int64_t itemDbId, int itemId);
	// 액티브 칸 배치(A3.6). slot 1~5, itemId 0 = 비우기. 메모리에 먼저 반영해 SC_INVENTORY_UPDATE(quick_slots)로 알리고 저장을 요청한다.
	void PlayerSetQuickSlot(shared_ptr<Player> player, int slot, int itemId);
	// 아이템 작업의 DB 결과(A3.3, D-153). 성공이고 플레이어가 아직 방에 있으면 메모리·패킷에 반영한다.
	// 방을 나갔으면 반영을 건너뛴다(DB에는 이미 들어갔고 다음 로그인 때 읽는다). 끝에서 NotifyClosedIfDone을 부른다.
	void OnItemOpDone(shared_ptr<Player> player, DB_ItemOp op, DB_ItemOpResult result);
	// 아이템 요청의 공통 검사: 방 안 → 더미 봇 아님 → 요청 간격 → 진행 중인 작업 없음. 통과하면 ITEM_RESULT_SUCCESS.
	Protocol::ItemResult CheckItemRequest(const shared_ptr<Player>& player);
	// itemOp를 켜고 DB 작업을 보낸다. 결과는 OnItemOpDone으로 돌아온다.
	// 경매 등록·구매·취소는 DB로 바로 가지 않고 경매 서비스(AuctionService::BeginOp)를 거친다 — 서비스가 거부해도 OnItemOpDone으로 돌아온다.
	void StartItemOp(const shared_ptr<Player>& player, DB_ItemOp op);

private:
	Room& _room;
	// Give·Pickup·Discard·Equip·Use·Move·LoginFix 결과 반영(RoomItems::ApplyItemOpResult가 부른다)
	void ApplyGiveResult(ItemOpContext& ctx);
	void ApplyPickupResult(ItemOpContext& ctx);
	void ApplyDiscardResult(ItemOpContext& ctx);
	void ApplyEquipResult(ItemOpContext& ctx);
	void ApplyUseResult(ItemOpContext& ctx);
	void ApplyMoveResult(ItemOpContext& ctx);
	void ApplyLoginFixResult(ItemOpContext& ctx);
	// OnItemOpDone의 본문(결과를 메모리·패킷에 반영)
	void ApplyItemOpResult(shared_ptr<Player> player, DB_ItemOp op, DB_ItemOpResult result);
};
