// 봇의 아이템 요청 — 한 번에 하나만 보내고 응답까지의 시간을 종류별로 잰다. 물약 사용과 상점 앞 정리(Shop)
#include "Bot/BotInternal.h"

namespace BotDetail
{
namespace
{
constexpr float HP_POTION_RATIO = 0.5f;    // HP가 이 비율 아래면 물약을 쓴다
constexpr float MP_POTION_RATIO = 0.25f;

// 가방에서 지금 쓸 물약: 모자란 양을 넘지 않는 가장 큰 것, 모두 넘치면 가장 작은 것. 없거나 모두 재사용 대기면 nullptr
const BotData::Potion* PickPotion(const Bot& b, long long now, bool healsHp, int missing)
{
	const BotData::Potion* pick = nullptr;
	for (const auto& [dbId, item] : b.items)
	{
		if (item.equip != 0) continue;
		const BotData::Potion* p = BotData::FindPotion(item.itemId);
		if (p == nullptr || p->healsHp != healsHp) continue;
		if (const auto ready = b.potionReadyUs.find(p->itemId); ready != b.potionReadyUs.end() && now < ready->second) continue;
		const bool better = pick == nullptr || (p->value <= missing ? (pick->value > missing || p->value > pick->value) : p->value < pick->value);
		if (better) pick = p;
	}
	return pick;
}

// 가방의 행 하나를 고른다(저수지 표본). part가 0이 아니면 그 슬롯의 장비만, stacksOnly면 여러 개 쌓인 것만. 없으면 0
long long RandomBagRow(const Bot& b, int part, bool stacksOnly = false)
{
	long long pick = 0;
	int seen = 0;
	for (const auto& [dbId, item] : b.items)
	{
		if (item.equip != 0 || (part != 0 && item.itemId / 1000 != part) || (stacksOnly && item.count < 2)) continue;
		if (rand() % ++seen == 0) pick = dbId;
	}
	return pick;
}

void SendSlotMove(Bot& b, long long now)
{
	const long long row = RandomBagRow(b, 0);
	if (row == 0) return;
	Protocol::CS_MOVE_ITEM_PACKET move;
	move.set_item_db_id(row);
	move.set_to_slot(rand() % b.maxSlots);
	SendItemAct(b, now, BotItemAct::SlotMove, Protocol::CS_MOVE_ITEM, move);
	GStat.slotMoveSent.fetch_add(1);
}

void SendEquip(Bot& b, long long now)
{
	// 갈아입을 장비가 있는 슬롯을 찾는다. 보조손(7)은 무기에 따라 거부되므로 고르지 않는다
	constexpr int EQUIP_PARTS = 6;
	const int first = rand() % EQUIP_PARTS;
	int part = 0;
	long long row = 0;
	for (int k = 0; k < EQUIP_PARTS && row == 0; ++k)
	{
		part = 1 + (first + k) % EQUIP_PARTS;
		row = RandomBagRow(b, part);
	}
	if (row == 0) { SendSlotMove(b, now); return; }
	Protocol::CS_CHANGE_EQUIP_PACKET equip;
	equip.set_part(static_cast<Protocol::EquipPart>(part));
	equip.set_item_db_id(row);
	SendItemAct(b, now, BotItemAct::Equip, Protocol::CS_CHANGE_EQUIP, equip);
	GStat.equipSent.fetch_add(1);
}
}

int BagRows(const Bot& b)
{
	int rows = 0;
	for (const auto& [dbId, item] : b.items) rows += item.equip == 0;
	return rows;
}

long long CountInBag(const Bot& b, int itemId)
{
	long long count = 0;
	for (const auto& [dbId, item] : b.items)
		if (item.equip == 0 && item.itemId == itemId) count += item.count;
	return count;
}

void SendItemAct(Bot& b, long long now, BotItemAct act, uint16_t packetId, const google::protobuf::Message& msg)
{
	SendPacket(b, packetId, msg);
	b.itemOpPending = true;
	b.itemAct = act;
	b.itemOpSentUs = now;
	GStat.itemActSent[static_cast<int>(act)].fetch_add(1);
}

void EndItemAct(Bot& b, SampleBuffer& samples, bool ok)
{
	if (!b.itemOpPending) return;
	const int act = static_cast<int>(b.itemAct);
	(ok ? GStat.itemActOk : GStat.itemActRejected)[act].fetch_add(1);
	if (ok)
	{
		lock_guard<mutex> lock(samples.m);
		samples.itemUs[act].push_back(static_cast<uint32_t>(NowUs() - b.itemOpSentUs));
	}
	b.itemOpPending = false;
	b.itemAct = BotItemAct::None;
}

// 응답이 오지 않는 요청을 포기한다. 줍기였으면 그 드랍은 다시 노리지 않는다
void ExpireItemAct(Bot& b, long long now)
{
	const long long limitUs = b.profile == BotProfile::Loot ? 3 * 1000000LL : 10 * 1000000LL;
	if (!b.itemOpPending || now - b.itemOpSentUs <= limitUs) return;
	GStat.itemActTimeout[static_cast<int>(b.itemAct)].fetch_add(1);
	b.itemOpPending = false;
	b.itemAct = BotItemAct::None;
	if (b.pickupTarget != 0) b.skipDrops.insert(b.pickupTarget);
	b.pickupTarget = 0;
}

void SendBuy(Bot& b, long long now, int itemId, int count)
{
	Protocol::CS_SHOP_BUY_PACKET buy;
	buy.set_npc_id(b.shopNpcId);
	buy.set_item_id(itemId);
	buy.set_count(count);
	SendItemAct(b, now, BotItemAct::Buy, Protocol::CS_SHOP_BUY, buy);
	GStat.shopBuySent.fetch_add(1);
}

void SendSell(Bot& b, long long now, long long itemDbId, long long count)
{
	Protocol::CS_SHOP_SELL_PACKET sell;
	sell.set_npc_id(b.shopNpcId);
	sell.set_item_db_id(itemDbId);
	sell.set_count(static_cast<int>(count));
	SendItemAct(b, now, BotItemAct::Sell, Protocol::CS_SHOP_SELL, sell);
	GStat.shopSellSent.fetch_add(1);
}

void UsePotionIfNeeded(Bot& b, long long now)
{
	if (!IsAdventurer(b) || b.dead || b.itemOpPending || !b.inventoryKnown || b.maxHp <= 0) return;
	const BotData::Potion* potion = nullptr;
	if (b.hp < b.maxHp * HP_POTION_RATIO) potion = PickPotion(b, now, true, b.maxHp - b.hp);
	if (potion == nullptr && b.mp < b.maxMp * MP_POTION_RATIO) potion = PickPotion(b, now, false, b.maxMp - b.mp);
	if (potion == nullptr) return;

	Protocol::CS_USE_ITEM_PACKET use;
	use.set_item_id(potion->itemId);
	SendItemAct(b, now, BotItemAct::Potion, Protocol::CS_USE_ITEM, use);
	b.potionReadyUs[potion->itemId] = now + (potion->cooldownMs + 300) * 1000LL;
}

// Shop 봇: 상점 앞에 서서 가방 칸 정리·판매·구매·장비 교체를 섞는다(4 : 2.5 : 2 : 1.5)
void UseShopDesk(Bot& b, long long now)
{
	if (b.profile != BotProfile::Shop || b.dead || b.itemOpPending || !b.inventoryKnown || b.shopNpcId == 0 || now < b.nextDeskUs) return;
	if (!GShopSpot.known || !IsNear(b, GShopSpot.x, GShopSpot.y, NPC_USE_CM)) return;
	b.nextDeskUs = now + (GConfig.deskIntervalMs / 2 + rand() % (GConfig.deskIntervalMs + 1)) * 1000LL;

	const int roll = rand() % 100;
	if (roll < 40) { SendSlotMove(b, now); return; }
	if (roll >= 85) { SendEquip(b, now); return; }
	const vector<BotData::Potion>& potions = BotData::Potions();
	const long long row = RandomBagRow(b, 0, true);   // 갈아입을 장비는 팔지 않고 물약만 사고판다
	if (roll < 65 && row != 0) { SendSell(b, now, row, 1); return; }
	if (potions.empty()) return;
	const BotData::Potion& potion = potions[rand() % potions.size()];
	const int count = 1 + rand() % 3;
	if (b.gold >= static_cast<long long>(potion.price) * count) SendBuy(b, now, potion.itemId, count);
	else if (row != 0) SendSell(b, now, row, 1);
}
}
