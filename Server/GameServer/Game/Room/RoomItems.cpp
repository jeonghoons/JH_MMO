#include "pch.h"
#include "Game/Room/RoomItems.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomCombat.h"
#include "Game/Room/RoomDrops.h"
#include "Game/Room/RoomGrowth.h"
#include "Game/Room/RoomNpcs.h"
#include "Game/Room/RoomSaves.h"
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
#include "Game/Room/RoomAuction.h"
#include "Game/Room/RoomQuest.h"
#include "Game/Room/RoomShop.h"
#include "Game/Room/RoomTrade.h"
#include "Game/Room/RoomTransfer.h"

void RoomItems::PlayerChangeEquip(shared_ptr<Player> player, Protocol::EquipPart part, int64_t itemDbId)
{
	if (player == nullptr) return;

	int itemId = 0;   // 요청한 행의 종류(찾은 뒤에 채운다)
	auto reject = [&](Protocol::EquipResult result) {
		LOG_DEBUG("Equip", "거부 player={} part={} dbId={} item={} result={}", player->GetId(), static_cast<int>(part), itemDbId, itemId, Protocol::EquipResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_CHANGE_EQUIP_RESULT(result, part, itemId, itemDbId));
	};

	if (false == _room.IsInRoom(player)) { reject(Protocol::EQUIP_RESULT_NOT_IN_ROOM); return; }
	// 더미 봇은 전원이 DB 한 행을 써서 item_db_id 기준 장착을 할 수 없다(D-161).
	if (player->isDummy || player->GetPlayerUID() == 0) { reject(Protocol::EQUIP_RESULT_NOT_ALLOWED); return; }

	// 검증 순서: 형식(슬롯·보유·아이템 슬롯) → 상태(사망·시전·레벨) → 빈도 → 진행 중인 작업 → 빈 칸.
	// 빈도 제한은 통과한 요청만 시간을 갱신한다.
	if (part < Protocol::EQUIP_PART_HEAD || part > Protocol::EQUIP_PART_OFFHAND) { reject(Protocol::EQUIP_RESULT_WRONG_SLOT); return; }

	const ItemInstance* newItem = nullptr;
	const ItemData* item = nullptr;
	bool alreadyEquipped = false;   // 요청한 행이 이미 그 슬롯에 있다(바뀌는 것이 없음)
	if (itemDbId != 0)
	{
		newItem = player->inventory.Find(itemDbId);
		if (newItem == nullptr) { reject(Protocol::EQUIP_RESULT_NOT_OWNED); return; }   // 없는 행, 다른 사람의 행
		itemId = newItem->itemId;
		item = DataManager::GetItemData(itemId);   // 로그인 때 ItemTable에 있는 것만 올렸다
		if (item == nullptr) { reject(Protocol::EQUIP_RESULT_NO_ITEM); return; }
		if (static_cast<int>(item->slot) != static_cast<int>(part)) { reject(Protocol::EQUIP_RESULT_WRONG_SLOT); return; }
		alreadyEquipped = newItem->equipPart == static_cast<int>(part);
		if (!alreadyEquipped && newItem->equipPart != 0) { reject(Protocol::EQUIP_RESULT_NOT_OWNED); return; }   // 인벤토리 위치의 행만 장착한다
		if (_room.GetTrade().IsItemInTrade(player, itemDbId)) { reject(Protocol::EQUIP_RESULT_IN_TRADE); return; }   // 거래에 올린 행 (A4.1)
	}
	// 보조손(방패)은 한손검을 든 상태에서만 착용한다 (MC4.2f, DECISIONS 2026-11-09). 해제는 언제나 허용.
	if (part == Protocol::EQUIP_PART_OFFHAND && itemDbId != 0 && player->GetWeaponType() != WeaponType::Sword) { reject(Protocol::EQUIP_RESULT_NEED_SWORD); return; }
	if (player->GetStat().IsDead()) { reject(Protocol::EQUIP_RESULT_DEAD); return; }
	if (player->IsCasting()) { reject(Protocol::EQUIP_RESULT_ACTING); return; }
	if (item != nullptr && item->requiredLevel > player->GetInfo().level()) { reject(Protocol::EQUIP_RESULT_LEVEL_TOO_LOW); return; }

	const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);   // 서버 시작 때 존재를 확인했다
	if (!player->equipCooldown.IsReady()) { reject(Protocol::EQUIP_RESULT_TOO_FREQUENT); return; }
	player->equipCooldown.Reset(rule->equipMinIntervalMs);

	// 바뀌는 것이 없으면(이미 장착한 행, 빈 슬롯 해제) 조용히 끝낸다 (잠금·방송·DB 없음)
	const int64_t oldDbId = player->inventory.GetEquippedDbId(part);
	if (alreadyEquipped || (itemDbId == 0 && oldDbId == 0)) return;

	if (player->itemOp.inFlight || player->roomMove.Active()) { Metrics::ItemOpBusy.fetch_add(1); reject(Protocol::EQUIP_RESULT_BUSY); return; }
	if (!GDbWorker->AcceptsNewRequest()) { reject(Protocol::EQUIP_RESULT_TRY_LATER); return; }

	// 무기가 한손검이 아니게 되면(활·맨손 포함) 보조손(방패)을 함께 내린다 (MC4.2f)
	int64_t offhandDbId = 0;
	if (part == Protocol::EQUIP_PART_WEAPON)
	{
		const WeaponType newWeaponType = item ? item->weaponType : WeaponType::Unarmed;
		if (newWeaponType != WeaponType::Sword)
			offhandDbId = player->inventory.GetEquippedDbId(Protocol::EQUIP_PART_OFFHAND);
	}

	// 인벤토리 칸(A6.1): 내려오는 행(옛 장비·방패)이 들어갈 칸을 정한다. 올라가는 행이 비우는 칸을 먼저 쓰고(옛 장비와 자리 맞바꿈),
	// 모자라면 앞의 빈 칸을 쓴다. 그래서 같은 슬롯 교체는 가득 차 있어도 되고, 칸이 더 필요한 요청만 빈 칸이 없으면 거부한다.
	vector<int> landing;
	if (newItem != nullptr) landing.push_back(newItem->slot);
	const int needSlots = (oldDbId != 0 ? 1 : 0) + (offhandDbId != 0 ? 1 : 0);
	if (static_cast<int>(landing.size()) < needSlots)
	{
		const vector<int> freeSlots = player->inventory.FreeSlots(DataManager::GetEconomy().inventorySlots, needSlots - static_cast<int>(landing.size()));
		landing.insert(landing.end(), freeSlots.begin(), freeSlots.end());
	}
	if (static_cast<int>(landing.size()) < needSlots) { reject(Protocol::EQUIP_RESULT_INVENTORY_FULL); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::Equip;
	op.itemId = itemId;
	op.equipPart = static_cast<int32_t>(part);
	op.newDbId = itemDbId;
	op.oldDbId = oldDbId;
	op.offhandDbId = offhandDbId;
	op.newSlot = newItem != nullptr ? newItem->slot : -1;
	size_t next = 0;
	if (oldDbId != 0) op.oldSlot = landing[next++];
	if (offhandDbId != 0) op.offhandSlot = landing[next++];
	StartItemOp(player, op);
}

void RoomItems::PlayerDevGive(shared_ptr<Player> player, int itemId, int64_t count, int64_t exp)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "지급 거부 player={} item={} count={} exp={} result={}", player->GetId(), itemId, count, exp, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_DEV_GIVE, result));
	};

	if (false == GServerConfig.devCommands) { reject(Protocol::ITEM_RESULT_NOT_ALLOWED); return; }
	const Protocol::ItemResult check = CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	const EconomyData& economy = DataManager::GetEconomy();

	// 경험치 지급(A2.3b, D-254): 아이템 작업이 아니라 메모리에 바로 더하고, DB에는 진행 상황 저장(주기·퇴장)이 남긴다.
	// 음수는 받지 않는다(레벨을 내리는 경로는 없다 — 시험 계정을 되돌릴 때는 DB를 직접 고친다).
	if (exp != 0)
	{
		constexpr int64_t DEV_EXP_MAX = 1'000'000'000;
		if (exp < 0 || exp > DEV_EXP_MAX) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		player->itemOp.interval.Reset(economy.itemMinIntervalMs);
		_room.GetGrowth().ApplyExpGain(player, exp);
		return;
	}
	DB_ItemOp op;
	op.kind = ItemOpKind::Give;
	if (itemId == 0)
	{
		// 골드: 상한을 넘기는 지급은 거부한다. 실제 증액은 DB에서 조건부로 하고 잔액을 돌려받는다(D-152).
		if (count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		if (count > static_cast<int64_t>(economy.goldMax) - player->GetGold()) { reject(Protocol::ITEM_RESULT_GOLD_FULL); return; }
		op.goldDelta = count;
		op.goldMax = economy.goldMax;
	}
	else
	{
		const ItemData* item = DataManager::GetItemData(itemId);
		if (item == nullptr || count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		// 인벤토리 전체보다 많은 수량은 계획을 세우기 전에 거부한다(큰 값의 계산 넘침 방어).
		if (count > static_cast<int64_t>(item->maxStack) * economy.inventorySlots) { reject(Protocol::ITEM_RESULT_INVENTORY_FULL); return; }
		// 덜 찬 스택부터 채우고 남으면 새 칸. 전부 들어갈 자리가 없으면 통째로 거부한다(D-155).
		if (false == player->inventory.PlanAdd(itemId, count, item->maxStack, economy.inventorySlots, op.fills, op.newCounts, op.newSlots)) { reject(Protocol::ITEM_RESULT_INVENTORY_FULL); return; }
		op.itemId = itemId;
	}

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	StartItemOp(player, op);
}

void RoomItems::PlayerMoveItem(shared_ptr<Player> player, int64_t itemDbId, int toSlot)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "칸 옮기기 거부 player={} dbId={} to={} result={}", player->GetId(), itemDbId, toSlot, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_MOVE_ITEM, result));
	};

	const Protocol::ItemResult check = CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	const EconomyData& economy = DataManager::GetEconomy();
	// 인벤토리 위치의 내 행만 옮긴다(장착 중인 행은 장착 해제로 내린다).
	const ItemInstance* item = player->inventory.Find(itemDbId);
	if (item == nullptr || item->equipPart != 0) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
	// 대상은 0 ~ 칸 수 - 1. 메모리에 올리지 않은 DB 행이 차지한 칸으로는 옮기지 못한다.
	if (toSlot < 0 || toSlot >= economy.inventorySlots || player->inventory.IsSlotReserved(toSlot)) { reject(Protocol::ITEM_RESULT_BAD_SLOT); return; }
	if (item->slot == toSlot) return;   // 바뀌는 것이 없다

	const ItemInstance* other = player->inventory.FindBySlot(toSlot);

	DB_ItemOp op;
	op.kind = ItemOpKind::Move;
	op.moveDbId = itemDbId;
	op.moveFrom = item->slot;
	op.moveTo = toSlot;
	op.moveOtherDbId = other != nullptr ? other->dbId : 0;

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	StartItemOp(player, op);
}

void RoomItems::PlayerPickupItem(shared_ptr<Player> player, int dropId)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "줍기 거부 player={} drop={} result={}", player->GetId(), dropId, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_PICKUP_ITEM, result));
	};

	// 검증 순서: 방 안 → 더미 봇 아님 → 생존 → 요청 간격 → 진행 중인 작업 → 드랍 존재 → 줍는 중 아님 → 거리 → 소유권 → 칸·골드 상한
	if (false == _room.IsInRoom(player)) { reject(Protocol::ITEM_RESULT_NOT_IN_ROOM); return; }
	if (player->isDummy || player->GetPlayerUID() == 0) { reject(Protocol::ITEM_RESULT_NOT_ALLOWED); return; }
	if (player->GetStat().IsDead()) { reject(Protocol::ITEM_RESULT_DEAD); return; }
	const Protocol::ItemResult check = CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	const shared_ptr<DropItem> drop = _room.GetDrops().GetDrop(dropId);
	if (drop == nullptr) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }   // 없는 id, 이미 주웠거나 사라짐
	// 다른 사람의 줍기가 DB에 가 있다. 그쪽이 실패하면 다시 주울 수 있다.
	if (drop->picking) { reject(Protocol::ITEM_RESULT_BUSY); return; }

	const EconomyData& economy = DataManager::GetEconomy();
	const Protocol::PositionInfo& myPos = player->GetPosition();
	const Protocol::PositionInfo& dropPos = drop->GetPosition();
	const float dx = dropPos.x() - myPos.x(), dy = dropPos.y() - myPos.y();
	const float range = static_cast<float>(economy.pickupRangeCm);
	if (dx * dx + dy * dy > range * range) { reject(Protocol::ITEM_RESULT_TOO_FAR); return; }

	// 소유권: 만료는 타이머가 아니라 지금 시각과 비교한다(예약은 취소할 수 없다).
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	if (!drop->CanPickup(player->GetPlayerUID(), player->partyId, nowMs)) { reject(Protocol::ITEM_RESULT_NOT_OWNER); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::Pickup;
	op.dropId = dropId;
	const int64_t count = drop->GetCount();
	if (drop->IsGold())
	{
		if (count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		if (count > static_cast<int64_t>(economy.goldMax) - player->GetGold()) { reject(Protocol::ITEM_RESULT_GOLD_FULL); return; }
		op.goldDelta = count;
		op.goldMax = economy.goldMax;
	}
	else
	{
		const ItemData* item = DataManager::GetItemData(drop->GetItemId());
		if (item == nullptr || count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		// 덜 찬 스택부터 채우고 남으면 새 칸. 전부 들어갈 자리가 없으면 통째로 거부한다(D-155). 수량 상한도 PlanAdd가 본다.
		if (false == player->inventory.PlanAdd(drop->GetItemId(), count, item->maxStack, economy.inventorySlots, op.fills, op.newCounts, op.newSlots)) { reject(Protocol::ITEM_RESULT_INVENTORY_FULL); return; }
		op.itemId = drop->GetItemId();
	}

	// 줍는 중 표시: DB 결과가 올 때까지 다른 줍기(BUSY)·소멸·상한 제거가 이 드랍을 건드리지 않는다.
	drop->picking = true;
	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	StartItemOp(player, op);
}

void RoomItems::PlayerDropItem(shared_ptr<Player> player, int64_t itemDbId)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "버리기 거부 player={} dbId={} result={}", player->GetId(), itemDbId, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_DROP_ITEM, result));
	};

	if (false == _room.IsInRoom(player)) { reject(Protocol::ITEM_RESULT_NOT_IN_ROOM); return; }
	if (player->isDummy || player->GetPlayerUID() == 0) { reject(Protocol::ITEM_RESULT_NOT_ALLOWED); return; }
	if (player->GetStat().IsDead()) { reject(Protocol::ITEM_RESULT_DEAD); return; }
	const Protocol::ItemResult check = CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	// 인벤토리 위치의 내 행만 버린다(장착 중인 것은 먼저 해제해야 한다). 스택은 통째로 버린다(D-155).
	const ItemInstance* item = player->inventory.Find(itemDbId);
	if (item == nullptr || item->equipPart != 0) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
	// 거래에 올린 행은 거래가 끝날 때까지 버릴 수 없다(일부만 올렸어도).
	if (_room.GetTrade().IsItemInTrade(player, itemDbId)) { reject(Protocol::ITEM_RESULT_IN_TRADE); return; }

	const Protocol::PositionInfo& pos = player->GetPosition();
	DB_ItemOp op;
	op.kind = ItemOpKind::Discard;
	op.itemId = item->itemId;
	op.discardDbId = itemDbId;
	op.discardSlot = item->slot;
	op.discardCount = item->count;
	op.discardX = pos.x();
	op.discardY = pos.y();
	op.discardZ = pos.z();

	player->itemOp.interval.Reset(DataManager::GetEconomy().itemMinIntervalMs);
	StartItemOp(player, op);
}

void RoomItems::PlayerUseItem(shared_ptr<Player> player, int64_t itemDbId, int itemId)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "사용 거부 player={} dbId={} item={} result={}", player->GetId(), itemDbId, itemId, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_USE_ITEM, result));
	};

	if (false == _room.IsInRoom(player)) { reject(Protocol::ITEM_RESULT_NOT_IN_ROOM); return; }
	if (player->isDummy || player->GetPlayerUID() == 0) { reject(Protocol::ITEM_RESULT_NOT_ALLOWED); return; }

	// 쓸 행: 지정한 행(인벤토리 위치의 내 것) 또는 그 종류 중 수량이 가장 적은 스택(같으면 ItemDbId가 작은 것 — 덜 찬 스택부터 비운다).
	const ItemInstance* target = nullptr;
	if (itemDbId != 0)
	{
		target = player->inventory.Find(itemDbId);
		if (target != nullptr && target->equipPart != 0) target = nullptr;
		// 거래에 올린 행은 쓸 수 없다.
		if (target != nullptr && _room.GetTrade().IsItemInTrade(player, itemDbId)) { reject(Protocol::ITEM_RESULT_IN_TRADE); return; }
	}
	else if (itemId != 0)
	{
		for (const auto& [dbId, item] : player->inventory.Items())
		{
			if (item.equipPart != 0 || item.itemId != itemId) continue;
			if (_room.GetTrade().IsItemInTrade(player, dbId)) continue;   // 거래에 올린 스택은 건너뛴다
			if (target == nullptr || item.count < target->count) target = &item;
		}
	}
	if (target == nullptr || target->count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }

	const ItemData* item = DataManager::GetItemData(target->itemId);
	if (item == nullptr) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
	if (item->useEffect == ItemUseEffect::None) { reject(Protocol::ITEM_RESULT_NOT_USABLE); return; }
	if (item->requiredLevel > player->GetInfo().level()) { reject(Protocol::ITEM_RESULT_LEVEL_TOO_LOW); return; }
	if (player->GetStat().IsDead()) { reject(Protocol::ITEM_RESULT_DEAD); return; }
	// 회복할 것이 없으면 쓰지 않는다(아이템을 버리지 않게).
	if (item->useEffect == ItemUseEffect::HealHp && player->GetInfo().stat().hp() >= player->GetInfo().stat().max_hp()) { reject(Protocol::ITEM_RESULT_HP_FULL); return; }
	// MP가 가득이면 쓰지 않는다(전용 결과 코드가 없어 NOT_USABLE — 결정 필요, 보고 참고)
	if (item->useEffect == ItemUseEffect::HealMp && player->GetInfo().stat().mp() >= player->GetInfo().stat().max_mp()) { reject(Protocol::ITEM_RESULT_NOT_USABLE); return; }

	// 재사용 시간: 종류별 다음 사용 가능 시각과 비교한다(타이머·저장 없음).
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	const auto cooldownIt = player->itemCooldownUntilMs.find(item->itemId);
	if (cooldownIt != player->itemCooldownUntilMs.end() && nowMs < cooldownIt->second) { reject(Protocol::ITEM_RESULT_COOLDOWN); return; }

	if (!player->itemOp.interval.IsReady()) { reject(Protocol::ITEM_RESULT_TOO_FREQUENT); return; }
	if (player->itemOp.inFlight || player->roomMove.Active()) { Metrics::ItemOpBusy.fetch_add(1); reject(Protocol::ITEM_RESULT_BUSY); return; }   // Room 이동 중에는 DB 작업을 시작하지 않는다
	if (!GDbWorker->AcceptsNewRequest()) { reject(Protocol::ITEM_RESULT_TRY_LATER); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::Use;
	op.itemId = item->itemId;
	op.useDbId = target->dbId;
	op.useExpectCount = target->count;

	player->itemOp.interval.Reset(DataManager::GetEconomy().itemMinIntervalMs);
	StartItemOp(player, op);
}

void RoomItems::PlayerSetQuickSlot(shared_ptr<Player> player, int slot, int itemId)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "액티브 칸 거부 player={} slot={} item={} result={}", player->GetId(), slot, itemId, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SET_QUICKSLOT, result));
	};

	if (false == _room.IsInRoom(player)) { reject(Protocol::ITEM_RESULT_NOT_IN_ROOM); return; }
	if (player->isDummy || player->GetPlayerUID() == 0) { reject(Protocol::ITEM_RESULT_NOT_ALLOWED); return; }
	if (!player->itemOp.interval.IsReady()) { reject(Protocol::ITEM_RESULT_TOO_FREQUENT); return; }
	if (player->roomMove.Active()) { reject(Protocol::ITEM_RESULT_BUSY); return; }   // Room 이동 대기·이동 중(DG3b)
	if (slot < 1 || slot > QUICK_SLOT_COUNT) { reject(Protocol::ITEM_RESULT_BAD_SLOT); return; }

	if (itemId != 0)
	{
		// 칸에는 사용할 수 있는 종류만 올린다(보유 여부는 보지 않는다 — 다 써도 칸은 남고 수량 0으로 보인다).
		const ItemData* item = DataManager::GetItemData(itemId);
		if (item == nullptr) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }
		if (item->useEffect == ItemUseEffect::None) { reject(Protocol::ITEM_RESULT_NOT_USABLE); return; }
		// 지금 무기의 스킬이 있는 칸은 스킬이 우선이라 올릴 수 없다(D-154).
		if (DataManager::GetSkillBySlot(player->GetWeaponType(), slot) != nullptr) { reject(Protocol::ITEM_RESULT_BAD_SLOT); return; }
	}

	QuickSlotArray& slots = player->quickSlots;
	if (slots[slot - 1] == itemId) return;   // 바뀌는 것이 없다

	// 한 종류는 한 칸에만 둔다: 다른 칸에 있던 것은 비운다(옮기기).
	if (itemId != 0)
	{
		for (int32_t& other : slots)
			if (other == itemId) other = 0;
	}
	slots[slot - 1] = itemId;
	player->itemOp.interval.Reset(DataManager::GetEconomy().itemMinIntervalMs);

	// 소유가 바뀌지 않는 설정값이라 메모리에 먼저 반영하고 알린 뒤 저장한다(itemOp를 쓰지 않는다).
	if (shared_ptr<Session> session = player->GetSession())
		session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE({}, {}, player->GetGold(), &slots));
	_room.GetSaves().RequestQuickSlotSave(player);
}

Protocol::ItemResult RoomItems::CheckItemRequest(const shared_ptr<Player>& player)
{
	if (false == _room.IsInRoom(player)) return Protocol::ITEM_RESULT_NOT_IN_ROOM;
	// 더미 봇은 전원이 DB 한 행을 쓴다 — 아이템·골드 요청을 모두 거부한다.
	if (player->isDummy || player->GetPlayerUID() == 0) return Protocol::ITEM_RESULT_NOT_ALLOWED;
	if (!player->itemOp.interval.IsReady()) return Protocol::ITEM_RESULT_TOO_FREQUENT;
	// Room 이동 대기·이동 중에는 새 DB 작업을 시작하지 않는다(DG3b) — 결과가 옛 Room으로 돌아오면 메모리에 반영되지 않는다.
	if (player->roomMove.Active())
	{
		Metrics::ItemOpBusy.fetch_add(1);
		return Protocol::ITEM_RESULT_BUSY;
	}
	if (player->itemOp.inFlight)
	{
		Metrics::ItemOpBusy.fetch_add(1);
		return Protocol::ITEM_RESULT_BUSY;
	}
	if (!GDbWorker->AcceptsNewRequest()) return Protocol::ITEM_RESULT_TRY_LATER;
	return Protocol::ITEM_RESULT_SUCCESS;
}

void RoomItems::StartItemOp(const shared_ptr<Player>& player, DB_ItemOp op)
{
	op.playerUID = player->GetPlayerUID();
	op.requestUs = Metrics::NowUs();

	// 시험용: N번째 아이템 트랜잭션을 일부러 롤백시킨다([Debug] DbItemFailEvery, D-162)
	static atomic<long long> opCounter{ 0 };
	if (GServerConfig.dbItemFailEvery > 0 && (opCounter.fetch_add(1) + 1) % GServerConfig.dbItemFailEvery == 0)
		op.forceFail = true;

	player->itemOp.inFlight = true;
	player->itemOp.writesExp = op.newLevel > 0;
	player->itemOp.weaponSwapPending = (op.kind == ItemOpKind::Equip && op.equipPart == Protocol::EQUIP_PART_WEAPON);
	Metrics::ItemOpSent.fetch_add(1);
	Metrics::ItemOpInFlight.fetch_add(1);
	// 경매 등록·구매·취소(A4.3)는 경매 서비스가 목록으로 먼저 검증한다(서비스 → DB → 서비스 → OnItemOpDone). 수령은 다른 작업처럼 DB로 바로 간다.
	if (op.kind == ItemOpKind::AuctionRegister || op.kind == ItemOpKind::AuctionBuy || op.kind == ItemOpKind::AuctionCancel)
		GAuction->PushJob(&AuctionService::BeginOp, _room.shared_from_this(), player, op);
	else
		GDbWorker->PushDbJob(&DatabaseWorker::ExecItemOp, _room.shared_from_this(), player, op);
}

void RoomItems::OnItemOpDone(shared_ptr<Player> player, DB_ItemOp op, DB_ItemOpResult result)
{
	_room.GetSaves().CheckDbResultOwner(player, "itemOp");
	ApplyItemOpResult(player, std::move(op), std::move(result));
	// 이 결과를 기다리던 Room 이동이 있으면 이어 간다(DG3b). 거래의 상대 쪽은 OnTradeDone 끝에서.
	_room.GetTransfer().TryAdvanceMove(player);
}

// ---- 아이템 작업 결과 공통(옛 ApplyItemOpResult의 람다, CC8) ----
// slot = 인벤토리 칸(장착하면 -1)
void ItemOpContext::SetEquipPart(int64_t dbId, int equipPart, int slot)
{
	const ItemInstance* found = player->inventory.Find(dbId);
	if (found == nullptr) return;
	ItemInstance moved = *found;
	moved.equipPart = equipPart;
	moved.slot = slot;
	player->inventory.Set(moved);
	changed.push_back(moved);
}

// 들어온 아이템·골드(지급·줍기의 계획 fills·newCounts·goldDelta)를 메모리에 반영하고 본인에게 알린다.
void ItemOpContext::ApplyAdded()
{
	if (result.newDbIds.size() != op.newCounts.size())
	{
		// 일어나면 안 된다(쿼리와 결과 읽기가 어긋남). DB에는 반영됐으므로 다음 로그인 때 맞춰진다.
		LOG_ERROR("Item", "지급·줍기 결과의 새 행 수가 다릅니다 (PlayerId {}, 기대 {}, 받음 {})", op.playerUID, op.newCounts.size(), result.newDbIds.size());
		return;
	}
	for (const DB_ItemOp::Fill& fill : op.fills)
	{
		const ItemInstance* found = player->inventory.Find(fill.itemDbId);
		if (found == nullptr) continue;
		ItemInstance filled = *found;
		filled.count = fill.expectCount + fill.add;
		player->inventory.Set(filled);
		changed.push_back(filled);
	}
	for (size_t i = 0; i < op.newCounts.size(); ++i)
	{
		const ItemInstance created{ result.newDbIds[i], op.itemId, op.newCounts[i], 0, op.newSlots[i] };
		player->inventory.Set(created);
		changed.push_back(created);
	}
	if (result.gold >= 0)
		player->SetGold(result.gold);
	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, {}, player->GetGold()));
}

void RoomItems::ApplyItemOpResult(shared_ptr<Player> player, DB_ItemOp op, DB_ItemOpResult result)
{
	Metrics::ItemOpInFlight.fetch_sub(1);
	player->itemOp.inFlight = false;
	player->itemOp.weaponSwapPending = false;
	player->itemOp.writesExp = false;

	const long long totalUs = Metrics::NowUs() - op.requestUs;
	Metrics::ItemOpTotalUs.Add(totalUs);
	Metrics::ItemOpTotalUsByKind[static_cast<int>(op.kind)].Add(totalUs);
	if (!result.success && result.auctionResult == 0)   // 경매의 사유 있는 거부(서비스·DB가 판단, 바뀐 것 없음)는 DB 실패로 세지 않는다
		Metrics::ItemOpFailed.fetch_add(1);

	// 방을 나간 플레이어(접속 해제)는 메모리·패킷 반영을 건너뛴다. DB에는 이미 들어갔고 다음 로그인 때 읽는다.
	const bool inRoom = _room.IsInRoom(player);
	const shared_ptr<GameSession> session = inRoom ? player->GetSession() : nullptr;

	// 결과를 알 수 없는 실패(실행 오류·결과 행 없음 — 예: COMMIT 뒤 연결이 끊김)는 DB에 반영됐을 수도 있다.
	// 메모리를 그대로 두면 DB와 어긋난 채 남으므로 접속을 끊어 다음 로그인 때 DB 값을 다시 읽게 한다.
	// (롤백이 확인된 실패는 메모리 = DB라 끊지 않고 DB_ERROR만 알린다.)
	if (result.unknown)
	{
		LOG_ERROR("Item", "아이템 작업 결과를 알 수 없어 접속을 끊습니다 (PlayerId {}) — 다음 로그인 때 DB 값을 다시 읽습니다", op.playerUID);
		if (inRoom && session) session->ForceClose(L"ItemOp: unknown DB result");
	}

	ItemOpContext ctx{ player, op, result, inRoom, session, totalUs };

	switch (op.kind)
	{
	case ItemOpKind::Give:
		ApplyGiveResult(ctx);
		break;
	case ItemOpKind::Pickup:
		ApplyPickupResult(ctx);
		break;
	case ItemOpKind::ShopBuy:
		_room.GetShop().ApplyBuyResult(ctx);
		break;
	case ItemOpKind::ShopSell:
		_room.GetShop().ApplySellResult(ctx);
		break;
	case ItemOpKind::Discard:
		ApplyDiscardResult(ctx);
		break;
	case ItemOpKind::Equip:
		ApplyEquipResult(ctx);
		break;
	case ItemOpKind::Trade:
		// 두 사람의 결과를 함께 처리한다(이 함수의 player는 요청한 쪽 A).
		_room.GetTrade().OnTradeDone(op, result);
		break;
	case ItemOpKind::Use:
		ApplyUseResult(ctx);
		break;
	case ItemOpKind::Move:
		ApplyMoveResult(ctx);
		break;
	case ItemOpKind::AuctionRegister:
	case ItemOpKind::AuctionBuy:
	case ItemOpKind::AuctionCancel:
	case ItemOpKind::MailClaim:
		_room.GetAuction().ApplyResult(ctx);
		break;
	case ItemOpKind::QuestAccept:
		_room.GetQuest().ApplyAcceptResult(ctx);
		break;
	case ItemOpKind::QuestComplete:
		_room.GetQuest().ApplyCompleteResult(ctx);
		break;
	case ItemOpKind::LoginFix:
		ApplyLoginFixResult(ctx);
		break;
	}

	// 방을 나간 플레이어의 마지막 DB 작업이 끝났으면 접속 목록에서 빼게 한다(A2.7).
	_room.GetSaves().NotifyClosedIfDone(player);
}


// Give 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyGiveResult(ItemOpContext& ctx)
{
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	if (!result.success)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_DEV_GIVE, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	if (!inRoom) return;
	ctx.ApplyAdded();
}

// Pickup 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyPickupResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	// 줍는 중인 드랍은 소멸·상한 제거가 건너뛰므로 같은 id로 그대로 남아 있다.
	const shared_ptr<DropItem> drop = _room.GetDrops().GetDrop(op.dropId);
	if (!result.success)
	{
		if (drop != nullptr && drop->picking)
		{
			drop->picking = false;
			const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
			if (result.unknown)
			{
				// DB에 들어갔을 수도 있다 — 바닥에 되돌리면 복제가 될 수 있으므로 지운다(플레이어는 위에서 끊었다).
				_room.GetDrops().RemoveDrop(op.dropId);
			}
			else if (nowMs >= drop->expireAtMs)
			{
				// 줍는 동안 수명이 다했다(ExpireDrop이 건너뛴 것).
				_room.GetDrops().RemoveDrop(op.dropId);
				Metrics::DropsExpired.fetch_add(1);
			}
		}
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_PICKUP_ITEM, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	// 월드 효과(드랍 제거)는 플레이어가 방을 나갔어도 적용한다 — DB에는 이미 들어갔다.
	if (_room.GetDrops().RemoveDrop(op.dropId))
		Metrics::DropsPicked.fetch_add(1);
	LOG_DEBUG("Item", "줍기 player={} uid={} drop={} item={} gold={}", player->GetId(), op.playerUID, op.dropId, op.itemId, op.goldDelta);
	if (!inRoom) return;
	ctx.ApplyAdded();
}

// Discard 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyDiscardResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	if (!result.committed)
	{
		// 커밋을 확인하지 못했으면 드랍을 만들지 않는다(DB에 행이 남아 있을 수 있어, 만들면 복제가 된다).
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_DROP_ITEM, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	if (inRoom)
	{
		player->inventory.Remove(op.discardDbId);
		if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE({}, { op.discardDbId }, player->GetGold()));
	}
	// 월드 효과(드랍 생성)는 방을 나갔어도 적용한다 — DB에서는 이미 지웠다. 방에 있으면 지금 위치, 없으면 요청 때 위치.
	// 발밑 둘레의 갈 수 있는 자리(내비메시 위)에 놓는다. 소유권 없음(누구나 주울 수 있다).
	Protocol::PositionInfo base;
	if (inRoom) base = player->GetPosition();
	else { base.set_x(op.discardX); base.set_y(op.discardY); base.set_z(op.discardZ); }
	const float scatter = static_cast<float>(DataManager::GetEconomy().dropScatterCm);
	const Protocol::PositionInfo dropPos = scatter > 0.f ? _room._gameMap.GetRandomPosNear(base, scatter) : base;
	_room.GetDrops().CreateDrop(op.itemId, op.discardCount, dropPos, 0);
	Metrics::DropsDiscarded.fetch_add(1);
}

// Equip 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyEquipResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	const long long totalUs = ctx.totalUs;
	Metrics::EquipApplyUs.Add(totalUs);
	const Protocol::EquipPart part = static_cast<Protocol::EquipPart>(op.equipPart);
	if (!result.success)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_CHANGE_EQUIP_RESULT(Protocol::EQUIP_RESULT_DB_ERROR, part, op.itemId, op.newDbId));
		return;
	}
	if (!inRoom) return;

	// 여기서는 사망·시전 여부를 다시 보지 않는다 — 이미 DB에 반영됐다(Docs/Server/ItemsTrade.md "트랜잭션과 결과 적용").
	if (op.newDbId != 0) ctx.SetEquipPart(op.newDbId, op.equipPart, -1);
	if (op.oldDbId != 0) ctx.SetEquipPart(op.oldDbId, 0, op.oldSlot);
	if (op.offhandDbId != 0) ctx.SetEquipPart(op.offhandDbId, 0, op.offhandSlot);

	// 무기가 바뀌면 조준 중인 스킬도 바뀌므로 조준을 해제한다. 상태만 바꾼다 — 원격은 SC_CHANGE_EQUIP으로, 본인은 자기 무기 교체 처리로 끈다.
	if (part == Protocol::EQUIP_PART_WEAPON && player->IsSkillAiming())
		player->CancelSkillAim();

	player->SetEquippedItem(part, op.itemId);
	const bool offhandCleared = op.offhandDbId != 0;
	if (offhandCleared)
		player->SetEquippedItem(Protocol::EQUIP_PART_OFFHAND, 0);

	player->RecalcStat();

	// 무기 슬롯이 바뀌면 착용·해제 모두 행동 잠금 — 스왑으로 쿨타임을 우회하지 못하게 한다(DECISIONS 2026-11-04, 2026-11-07).
	// 잠금은 결과를 적용하는 지금부터 건다.
	if (part == Protocol::EQUIP_PART_WEAPON)
	{
		const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);
		player->LockActionForSwap(rule->weaponSwapLockMs);
	}

	// 보조손 해제를 먼저 보내 클라이언트가 "활 + 방패" 상태를 거치지 않게 한다. 두 패킷 모두 최종 스탯을 싣는다.
	if (offhandCleared)
		_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_CHANGE_EQUIP(player->GetId(), Protocol::EQUIP_PART_OFFHAND, 0, player->GetInfo().stat()), true);
	_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_CHANGE_EQUIP(player->GetId(), part, op.itemId, player->GetInfo().stat()), true);

	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, {}, player->GetGold()));
}

// Use 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyUseResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	if (!result.committed)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_USE_ITEM, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	if (!inRoom) return;

	// 수량: 1개였으면 행이 사라지고, 아니면 1 줄어든다.
	vector<int64_t> removed;
	if (const ItemInstance* found = player->inventory.Find(op.useDbId))
	{
		if (op.useExpectCount <= 1)
		{
			player->inventory.Remove(op.useDbId);
			removed.push_back(op.useDbId);
		}
		else
		{
			ItemInstance used = *found;
			used.count = op.useExpectCount - 1;
			player->inventory.Set(used);
			changed.push_back(used);
		}
	}

	// 효과: DB에서는 이미 썼다. 그 사이 죽었으면 회복하지 않는다(OnHealed가 죽은 대상을 건너뛴다 — 부활은 CS_REVIVE로만).
	const ItemData* item = DataManager::GetItemData(op.itemId);
	int cooldownMs = 0;
	if (item != nullptr)
	{
		if (item->useEffect == ItemUseEffect::HealHp)
			player->GetStat().OnHealed(item->useValue);
		if (item->useEffect == ItemUseEffect::HealMp)
		{
			StatComponent& stat = player->GetStat();
			stat.SetMp(std::min(stat.GetMaxMp(), stat.GetMp() + item->useValue));
			if (session) session->Send(PacketSerializer::MAKE_SC_CHANGE_MP(stat.GetMp()));
		}
		cooldownMs = item->useCooldownMs;
		const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
		player->itemCooldownUntilMs[op.itemId] = nowMs + cooldownMs;
	}

	_room.BroadcastAOI(static_pointer_cast<Character>(player), PacketSerializer::MAKE_SC_USE_ITEM(player->GetId(), op.itemId, player->GetInfo().stat().hp(), cooldownMs), true);
	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, removed, player->GetGold()));
}

// Move 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyMoveResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	if (!result.success)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_MOVE_ITEM, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	if (!inRoom) return;
	// 장착 여부(0)는 그대로 두고 칸만 바꾼다.
	ctx.SetEquipPart(op.moveDbId, 0, op.moveTo);
	if (op.moveOtherDbId != 0) ctx.SetEquipPart(op.moveOtherDbId, 0, op.moveFrom);
	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, {}, player->GetGold()));
}

// LoginFix 결과(옛 ApplyItemOpResult의 case)
void RoomItems::ApplyLoginFixResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	// 메모리는 로그인 때 이미 내렸다. 실패하면 DB에는 장착으로 남아 다음 로그인 때 다시 시도한다
	// (그 사이 그 행을 장착하려 하면 트랜잭션 조건 불일치로 롤백되어 DB_ERROR — 손실·중복은 없다).
	if (result.success)
		player->pendingEquipFix.clear();
	else
		LOG_ERROR("Item", "로그인 장착 보정 실패 (PlayerId {}, 행 {}개) — 다음 로그인 때 다시 시도합니다", op.playerUID, op.demoteDbIds.size());
}
