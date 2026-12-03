#include "pch.h"
#include "Game/Room/RoomShop.h"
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

Protocol::ItemResult RoomShop::CheckShopRequest(const shared_ptr<Player>& player, int npcId, bool needItemOp, shared_ptr<TownNpc>& outNpc)
{
	// 검증 순서: 방 안 → 더미 봇 아님 → 생존 → 요청 간격(·진행 중인 작업) → 거래 중 아님 → NPC·상점 존재 → 거리
	if (false == _room.IsInRoom(player)) return Protocol::ITEM_RESULT_NOT_IN_ROOM;
	if (player->isDummy || player->GetPlayerUID() == 0) return Protocol::ITEM_RESULT_NOT_ALLOWED;
	if (player->GetStat().IsDead()) return Protocol::ITEM_RESULT_DEAD;
	if (needItemOp)
	{
		const Protocol::ItemResult check = _room.GetItems().CheckItemRequest(player);
		if (check != Protocol::ITEM_RESULT_SUCCESS) return check;
	}
	else if (!player->itemOp.interval.IsReady())
	{
		return Protocol::ITEM_RESULT_TOO_FREQUENT;
	}
	// 1:1 거래가 열려 있으면(요청 대기 포함) 상점 전체를 막는다 — 올린 아이템만 막는 줍기·버리기와 다르다(D-201).
	if (player->tradeId != 0) return Protocol::ITEM_RESULT_IN_TRADE;

	const shared_ptr<TownNpc> npc = _room.GetNpcs().GetNpc(npcId);
	if (npc == nullptr || npc->GetShopId() == 0) return Protocol::ITEM_RESULT_NO_ITEM;

	const Protocol::PositionInfo& myPos = player->GetPosition();
	const Protocol::PositionInfo& npcPos = npc->GetPosition();
	const float dx = npcPos.x() - myPos.x(), dy = npcPos.y() - myPos.y();
	const float range = static_cast<float>(DataManager::GetEconomy().shopRangeCm);
	if (dx * dx + dy * dy > range * range) return Protocol::ITEM_RESULT_TOO_FAR;

	outNpc = npc;
	return Protocol::ITEM_RESULT_SUCCESS;
}

void RoomShop::PlayerShopOpen(shared_ptr<Player> player, int npcId)
{
	if (player == nullptr) return;

	shared_ptr<TownNpc> npc;
	const Protocol::ItemResult check = CheckShopRequest(player, npcId, false, npc);
	if (check != Protocol::ITEM_RESULT_SUCCESS)
	{
		LOG_DEBUG("Item", "상점 열기 거부 player={} npc={} result={}", player->GetId(), npcId, Protocol::ItemResult_Name(check));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SHOP_OPEN, check));
		return;
	}

	player->itemOp.interval.Reset(DataManager::GetEconomy().itemMinIntervalMs);
	if (shared_ptr<Session> session = player->GetSession())
		session->Send(PacketSerializer::MAKE_SC_SHOP_OPEN(npcId, DataManager::GetShopItems(npc->GetShopId())));
}

void RoomShop::PlayerShopBuy(shared_ptr<Player> player, int npcId, int itemId, int count)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "상점 구매 거부 player={} npc={} item={} count={} result={}", player->GetId(), npcId, itemId, count, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SHOP_BUY, result));
	};

	shared_ptr<TownNpc> npc;
	const Protocol::ItemResult check = CheckShopRequest(player, npcId, true, npc);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	// 품목 → 수량 → 골드 → 빈 칸
	const ShopData* row = DataManager::FindShopItem(npc->GetShopId(), itemId);
	const ItemData* item = row != nullptr ? DataManager::GetItemData(itemId) : nullptr;
	if (row == nullptr || item == nullptr || count < 1) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }

	const EconomyData& economy = DataManager::GetEconomy();
	// 수량 상한(MaxStack × 칸 수)을 먼저 본다 — 아래 총액 계산이 넘치지 않게(PlanAdd도 같은 상한을 본다).
	if (static_cast<int64_t>(count) > static_cast<int64_t>(item->maxStack) * economy.inventorySlots) { reject(Protocol::ITEM_RESULT_INVENTORY_FULL); return; }
	const int64_t total = static_cast<int64_t>(row->buyPrice) * count;
	if (total > player->GetGold()) { reject(Protocol::ITEM_RESULT_NOT_ENOUGH_GOLD); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::ShopBuy;
	op.itemId = itemId;
	// 덜 찬 스택부터 채우고 남으면 새 칸. 전부 들어갈 자리가 없으면 통째로 거부한다(D-155).
	if (false == player->inventory.PlanAdd(itemId, count, item->maxStack, economy.inventorySlots, op.fills, op.newCounts, op.newSlots)) { reject(Protocol::ITEM_RESULT_INVENTORY_FULL); return; }
	op.goldDelta = -total;
	op.goldMax = economy.goldMax;

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomShop::PlayerShopSell(shared_ptr<Player> player, int npcId, int64_t itemDbId, int count)
{
	if (player == nullptr) return;

	auto reject = [&](Protocol::ItemResult result) {
		LOG_DEBUG("Item", "상점 판매 거부 player={} npc={} dbId={} count={} result={}", player->GetId(), npcId, itemDbId, count, Protocol::ItemResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SHOP_SELL, result));
	};

	shared_ptr<TownNpc> npc;
	const Protocol::ItemResult check = CheckShopRequest(player, npcId, true, npc);
	if (check != Protocol::ITEM_RESULT_SUCCESS) { reject(check); return; }

	// 인벤토리 위치의 내 행만 판다(장착 중인 것은 먼저 해제해야 한다). 스택은 일부만 팔 수 있다.
	const ItemInstance* owned = player->inventory.Find(itemDbId);
	if (owned == nullptr || owned->equipPart != 0 || count < 1 || count > owned->count) { reject(Protocol::ITEM_RESULT_NO_ITEM); return; }

	const ItemData* item = DataManager::GetItemData(owned->itemId);
	if (item == nullptr || item->sellPrice <= 0) { reject(Protocol::ITEM_RESULT_NOT_SELLABLE); return; }

	const EconomyData& economy = DataManager::GetEconomy();
	const int64_t total = static_cast<int64_t>(item->sellPrice) * count;
	if (total > static_cast<int64_t>(economy.goldMax) - player->GetGold()) { reject(Protocol::ITEM_RESULT_GOLD_FULL); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::ShopSell;
	op.itemId = owned->itemId;
	op.sellDbId = itemDbId;
	op.sellExpectCount = owned->count;
	op.sellCount = count;
	op.goldDelta = total;
	op.goldMax = economy.goldMax;

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

// ShopBuy 결과(옛 Room::ApplyItemOpResult의 case — RoomItems::ApplyItemOpResult가 부른다)
void RoomShop::ApplyBuyResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	if (!result.success)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SHOP_BUY, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	LOG_DEBUG("Item", "상점 구매 player={} uid={} item={} gold={} 잔액={}", player->GetId(), op.playerUID, op.itemId, op.goldDelta, result.gold);
	if (!inRoom) return;
	ctx.ApplyAdded();
}

// ShopSell 결과(옛 Room::ApplyItemOpResult의 case — RoomItems::ApplyItemOpResult가 부른다)
void RoomShop::ApplySellResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	if (!result.success)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_ITEM_RESULT(Protocol::CS_SHOP_SELL, Protocol::ITEM_RESULT_DB_ERROR));
		return;
	}
	LOG_DEBUG("Item", "상점 판매 player={} uid={} dbId={} item={} count={}/{} gold=+{} 잔액={}", player->GetId(), op.playerUID, op.sellDbId, op.itemId, op.sellCount, op.sellExpectCount, op.goldDelta, result.gold);
	if (!inRoom) return;

	// 수량: 전량이면 행이 사라지고, 아니면 판 만큼 줄어든다.
	vector<int64_t> removed;
	if (const ItemInstance* found = player->inventory.Find(op.sellDbId))
	{
		if (op.sellCount >= op.sellExpectCount)
		{
			player->inventory.Remove(op.sellDbId);
			removed.push_back(op.sellDbId);
		}
		else
		{
			ItemInstance left = *found;
			left.count = op.sellExpectCount - op.sellCount;
			player->inventory.Set(left);
			changed.push_back(left);
		}
	}
	if (result.gold >= 0)
		player->SetGold(result.gold);
	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, removed, player->GetGold()));
}
