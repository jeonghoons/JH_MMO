// 모험가 봇의 마을 방문 — 정해진 간격이 됐거나 물약이 떨어졌거나 가방이 차면 마을에 돌아가 퀘스트를 받고 끝낸 뒤 상점에서 팔고 산다
#include "Bot/BotInternal.h"

namespace BotDetail
{
namespace
{
constexpr int LOW_POTIONS = 2;                          // HP 물약이 이만큼 남으면 돌아간다
constexpr int STOCK_HP = 20, STOCK_MP = 8;              // 상점에서 채우는 수량
constexpr int FREE_ROWS = 8;                            // 가방에 남은 칸이 이보다 적으면 돌아간다
constexpr int MAX_SELLS = 15;                           // 한 번 방문에서 파는 횟수
constexpr long long TRIP_LIMIT_US = 360 * 1000000LL;    // 길이 막히는 등으로 이보다 오래 걸리면 그만둔다
constexpr long long TRIP_GAP_US = 180 * 1000000LL;      // 골드가 없어 물약을 못 채워도 이 시간 안에는 다시 가지 않는다

long long StockOf(const Bot& b, bool healsHp)
{
	long long count = 0;
	for (const BotData::Potion& p : BotData::Potions())
		if (p.healsHp == healsHp) count += CountInBag(b, p.itemId);
	return count;
}

// 한 번에 최대치의 절반을 넘게 채우지 않는 가장 큰 물약(낮은 레벨이 비싼 물약을 낭비하지 않게)
const BotData::Potion* PotionToBuy(const Bot& b, bool healsHp)
{
	const BotData::Potion* pick = nullptr;
	const int half = (healsHp ? b.maxHp : b.maxMp) / 2;
	for (const BotData::Potion& p : BotData::Potions())
	{
		if (p.healsHp != healsHp) continue;
		if (pick == nullptr || (p.value <= half && p.value > pick->value) || (pick->value > half && p.value < pick->value)) pick = &p;
	}
	return pick;
}

bool IsQuestItem(const Bot& b, int itemId)
{
	for (const BotData::Quest& q : BotData::Quests())
	{
		if (q.kill || q.targetId != itemId) continue;
		const auto it = b.quests.find(q.id);
		if (it == b.quests.end() || it->second.state != Protocol::QUEST_STATE_COMPLETED) return true;
	}
	return false;
}

// 지금 요청하면 서버가 받아 줄 퀘스트인가(새로 받기 또는 조건을 채운 완료)
bool CanRequest(const Bot& b, const BotData::Quest& q)
{
	const auto it = b.quests.find(q.id);
	if (it == b.quests.end()) return b.level >= q.recommendLevel;
	if (it->second.state != Protocol::QUEST_STATE_ACTIVE) return false;
	return (q.kill ? it->second.progress : CountInBag(b, q.targetId)) >= q.count;
}

// 이번에 보낼 퀘스트 요청이 더 없으면 false
bool SendNextQuest(Bot& b, long long now)
{
	const vector<BotData::Quest>& quests = BotData::Quests();
	while (b.tripQuestCursor < quests.size())
	{
		const BotData::Quest& q = quests[b.tripQuestCursor++];
		if (!CanRequest(b, q)) continue;
		Protocol::CS_QUEST_REQUEST_PACKET request;
		request.set_npc_id(b.questNpcId);
		request.set_quest_id(q.id);
		b.pendingQuestId = q.id;
		SendItemAct(b, now, BotItemAct::Quest, Protocol::CS_QUEST_REQUEST, request);
		return true;
	}
	return false;
}

bool SendNextSell(Bot& b, long long now)
{
	if (b.tripSells >= MAX_SELLS) return false;
	for (const auto& [dbId, item] : b.items)
	{
		if (item.equip != 0 || BotData::FindPotion(item.itemId) != nullptr || IsQuestItem(b, item.itemId)) continue;
		++b.tripSells;
		SendSell(b, now, dbId, item.count);
		return true;
	}
	return false;
}

bool SendNextBuy(Bot& b, long long now)
{
	for (const bool healsHp : { true, false })
	{
		const long long missing = (healsHp ? STOCK_HP : STOCK_MP) - StockOf(b, healsHp);
		const BotData::Potion* potion = PotionToBuy(b, healsHp);
		if (missing <= 0 || potion == nullptr || potion->price <= 0) continue;
		const long long count = min(missing, b.gold / potion->price);
		if (count <= 0) continue;
		SendBuy(b, now, potion->itemId, static_cast<int>(count));
		return true;
	}
	return false;
}

long long NextTripDelayUs()
{
	return (GConfig.tripIntervalSec / 2 + rand() % (GConfig.tripIntervalSec + 1)) * 1000000LL;
}

void EndTrip(Bot& b, long long now, bool done)
{
	b.trip = TripStage::None;
	b.nextTripUs = now + NextTripDelayUs();
	b.tripReadyUs = now + TRIP_GAP_US;
	(done ? GStat.tripDone : GStat.tripAborted).fetch_add(1);
}

void StartTripIfNeeded(Bot& b, long long now)
{
	// 처음 방문은 간격 안에 고르게 흩어 놓는다(측정하는 동안 늘 비슷한 수가 마을에 오도록)
	if (b.nextTripUs == 0) b.nextTripUs = now + (rand() % max(1, GConfig.tripIntervalSec)) * 1000000LL;
	if (InDungeonRoom(b) || now < b.tripReadyUs) return;
	if (now < b.nextTripUs && StockOf(b, true) > LOW_POTIONS && BagRows(b) <= b.maxSlots - FREE_ROWS) return;
	LeaveHuntSpot(b);
	b.trip = TripStage::Quest;
	b.tripStartUs = now;
	b.tripQuestCursor = 0;
	b.tripSells = 0;
	b.pickupTarget = 0;
	GStat.tripStarted.fetch_add(1);
}
}

void UpdateTownTrip(Bot& b, long long now)
{
	if (!IsAdventurer(b) || !b.inventoryKnown || b.dead || b.itemOpPending || now < b.nextTripActUs) return;
	b.nextTripActUs = now + (400 + rand() % 500) * 1000LL;
	if (!OnTownTrip(b)) { StartTripIfNeeded(b, now); return; }
	if (now - b.tripStartUs > TRIP_LIMIT_US) { EndTrip(b, now, false); return; }
	if (!InTownRoom(b)) return;   // 아직 가는 중(이동은 TravelGoal·DoorPortalGoal)

	if (b.trip == TripStage::Quest)
	{
		if (GQuestSpot.known && (b.questNpcId == 0 || !IsNear(b, GQuestSpot.x, GQuestSpot.y, NPC_USE_CM))) return;
		if (!GQuestSpot.known || !SendNextQuest(b, now)) b.trip = TripStage::Shop;
		return;
	}
	if (GShopSpot.known && (b.shopNpcId == 0 || !IsNear(b, GShopSpot.x, GShopSpot.y, NPC_USE_CM))) return;
	if (!GShopSpot.known || (!SendNextSell(b, now) && !SendNextBuy(b, now))) EndTrip(b, now, true);
}
}
