#include "pch.h"
#include "Game/Room/RoomAuction.h"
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
#include "Game/Room/RoomTrade.h"

// ---------------------------------------------------------------------------------------------------------------
// 경매장 (A4.3, D-159·D-234·D-235 — Docs/Server/Auction.md "서비스와 Room")
// ---------------------------------------------------------------------------------------------------------------
namespace
{
	// 거부를 본인에게 알린다. 성공은 결과 적용(ApplyItemOpResult)에서 보낸다.
	void SendAuctionReject(const shared_ptr<Player>& player, Protocol::PacketId request, Protocol::AuctionResult result, int64_t id)
	{
		Metrics::AuctionRejected.fetch_add(1);
		LOG_DEBUG("Auction", "거부 player={} request={} id={} result={}", player->GetId(), Protocol::PacketId_Name(request), id, Protocol::AuctionResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_AUCTION_RESULT(request, result, id));
	}

	Protocol::AuctionResult ToAuctionResult(Protocol::ItemResult result)
	{
		switch (result)
		{
		case Protocol::ITEM_RESULT_SUCCESS: return Protocol::AUCTION_RESULT_SUCCESS;
		case Protocol::ITEM_RESULT_NOT_IN_ROOM: return Protocol::AUCTION_RESULT_NOT_IN_ROOM;
		case Protocol::ITEM_RESULT_TOO_FREQUENT: return Protocol::AUCTION_RESULT_TOO_FREQUENT;
		case Protocol::ITEM_RESULT_BUSY: return Protocol::AUCTION_RESULT_BUSY;
		case Protocol::ITEM_RESULT_TRY_LATER: return Protocol::AUCTION_RESULT_TRY_LATER;
		default: return Protocol::AUCTION_RESULT_NOT_ALLOWED;
		}
	}
}

Protocol::AuctionResult RoomAuction::CheckAuctionRequest(const shared_ptr<Player>& player, AuctionRequest kind, int npcId)
{
	if (false == _room.IsInRoom(player)) return Protocol::AUCTION_RESULT_NOT_IN_ROOM;
	// 더미 봇은 전원이 DB 한 행을 쓴다 — 검색(DB 행을 건드리지 않음)만 받는다. 부하 시험의 조회 부하용(D-235).
	const bool isDummy = player->isDummy || player->GetPlayerUID() == 0;
	if (isDummy && kind != AuctionRequest::Search) return Protocol::AUCTION_RESULT_NOT_ALLOWED;
	if (player->GetStat().IsDead()) return Protocol::AUCTION_RESULT_DEAD;
	// 던전 안에서는 경매를 쓸 수 없다(D-234).
	if (_room._info.kind == RoomKind::Dungeon) return Protocol::AUCTION_RESULT_IN_DUNGEON;

	// 검색의 간격은 query 종류마다 달라 PlayerAuctionSearch가 본다(D-281).
	if (kind == AuctionRequest::Search) return Protocol::AUCTION_RESULT_SUCCESS;
	// 내 목록은 같은 길이(AuctionActionIntervalMs)의 간격을 따로 갖는다 — 등록·취소·수령 성공 뒤 클라이언트가 자동으로 다시 받는데,
	// 이 요청이 사용자가 누른 다음 등록·구매를 막지 않게(AU2b PIE에서 확인, D-281).
	if (kind == AuctionRequest::My) return player->auctionMy.IsReady() ? Protocol::AUCTION_RESULT_SUCCESS : Protocol::AUCTION_RESULT_TOO_FREQUENT;
	// 그 밖의 경매 요청(정렬 변경·다음 묶음·구매·등록·취소·수령)은 경매 요청 간격을 함께 쓴다.
	if (!player->auctionAction.IsReady()) return Protocol::AUCTION_RESULT_TOO_FREQUENT;

	// 아이템·골드가 바뀌는 요청: 요청 간격 → Room 이동 중·진행 중인 작업(BUSY)
	const Protocol::ItemResult check = _room.GetItems().CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) return ToAuctionResult(check);

	if (kind == AuctionRequest::NpcChange)
	{
		// 등록·취소·수령은 경매 NPC 근처에서만(D-234). 서버에 "창을 연 상태"는 없고 요청마다 본다(상점과 같음).
		const shared_ptr<TownNpc> npc = _room.GetNpcs().GetNpc(npcId);
		if (npc == nullptr || !npc->IsAuction()) return Protocol::AUCTION_RESULT_TOO_FAR;

		const Protocol::PositionInfo& myPos = player->GetPosition();
		const Protocol::PositionInfo& npcPos = npc->GetPosition();
		const float dx = npcPos.x() - myPos.x(), dy = npcPos.y() - myPos.y();
		const float range = static_cast<float>(DataManager::GetEconomy().shopRangeCm);
		if (dx * dx + dy * dy > range * range) return Protocol::AUCTION_RESULT_TOO_FAR;
	}
	return Protocol::AUCTION_RESULT_SUCCESS;
}

void RoomAuction::PlayerAuctionSearch(shared_ptr<Player> player, int slot, Protocol::AuctionQuery query, wstring keyword, Protocol::AuctionSort sort, bool desc, int64_t cursorKey, int64_t cursorId)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::AuctionResult result) { SendAuctionReject(player, Protocol::CS_AUCTION_SEARCH, result, 0); };

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::Search, 0);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { reject(check); return; }
	// 필터(slot)는 나중(D-281) — 지금은 0(전체)만 받는다.
	if (slot != 0 || !Protocol::AuctionQuery_IsValid(query) || !Protocol::AuctionSort_IsValid(sort)) { reject(Protocol::AUCTION_RESULT_NOT_ALLOWED); return; }

	// 간격(D-281): 새 검색·새로고침은 AuctionSearchIntervalMs, 정렬 변경·다음 묶음은 AuctionActionIntervalMs.
	const EconomyData& economy = DataManager::GetEconomy();
	const bool newSearch = (query == Protocol::AUCTION_QUERY_SEARCH);
	Cooldown& cooldown = newSearch ? player->auctionSearch : player->auctionAction;
	if (!cooldown.IsReady()) { reject(Protocol::AUCTION_RESULT_TOO_FREQUENT); return; }

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr) return;

	if (newSearch)
	{
		// 검색어를 기억한다 — SORT·MORE는 요청의 keyword를 보지 않고 이 값으로 찾는다(검색어를 바꿔 검색 간격을 피하지 못하게).
		const wstring normalized = DataManager::NormalizeSearchText(keyword);
		player->auctionSearchAll = normalized.empty();
		player->auctionItemIds = player->auctionSearchAll ? vector<int>{} : DataManager::FindItemsByName(normalized);
		player->auctionKeyword = Utils::WStringToUTF8(keyword);
		cooldown.Reset(economy.auctionSearchIntervalMs);
	}
	else
	{
		cooldown.Reset(economy.auctionActionIntervalMs);
	}

	AuctionService::SearchRequest request;
	request.query = query;
	request.sort = sort;
	request.desc = desc;
	request.all = player->auctionSearchAll;
	request.itemIds = player->auctionItemIds;
	request.keyword = player->auctionKeyword;
	request.cursorKey = (query == Protocol::AUCTION_QUERY_MORE) ? cursorKey : 0;
	request.cursorId = (query == Protocol::AUCTION_QUERY_MORE) ? cursorId : 0;
	GAuction->PushJob(&AuctionService::Search, session, player->GetPlayerUID(), request);
}

void RoomAuction::PlayerAuctionMy(shared_ptr<Player> player)
{
	if (player == nullptr) return;

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::My, 0);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { SendAuctionReject(player, Protocol::CS_AUCTION_MY, check, 0); return; }

	const shared_ptr<GameSession> session = player->GetSession();
	if (session == nullptr) return;

	// 수령함은 DB에서 읽는다 — 혼잡 기준(D-235)에 든다. 서비스가 답을 보낼 때(AuctionService::OnMailRead) 진행 수를 줄인다.
	if (!AuctionService::TryBeginDbWork()) { SendAuctionReject(player, Protocol::CS_AUCTION_MY, Protocol::AUCTION_RESULT_TRY_LATER, 0); return; }

	player->auctionMy.Reset(DataManager::GetEconomy().auctionActionIntervalMs);
	GAuction->PushJob(&AuctionService::QueryMy, session, player->GetPlayerUID());
}

void RoomAuction::PlayerAuctionRegister(shared_ptr<Player> player, int npcId, int64_t itemDbId, int count, int64_t unitPrice)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::AuctionResult result) { SendAuctionReject(player, Protocol::CS_AUCTION_REGISTER, result, 0); };

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::NpcChange, npcId);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { reject(check); return; }

	// 인벤토리 위치의 내 행만 올린다(장착 중인 것은 먼저 해제해야 한다). 스택은 일부만 올릴 수 있다.
	const ItemInstance* owned = player->inventory.Find(itemDbId);
	if (owned == nullptr || owned->equipPart != 0 || count < 1 || count > owned->count) { reject(Protocol::AUCTION_RESULT_NO_ITEM); return; }
	if (DataManager::GetItemData(owned->itemId) == nullptr) { reject(Protocol::AUCTION_RESULT_NO_ITEM); return; }
	// 1:1 거래에 올린 행은 일부만 올렸어도 등록할 수 없다.
	if (_room.GetTrade().IsItemInTrade(player, itemDbId)) { reject(Protocol::AUCTION_RESULT_IN_TRADE); return; }

	const EconomyData& economy = DataManager::GetEconomy();
	// 값은 1개당 가격(D-281). 총액(단가 × 수량)이 골드 상한을 넘으면 판매자가 받을 수 없으므로 거부한다(수량 ≤ MaxStack이라 곱은 넘치지 않음).
	if (unitPrice < economy.auctionMinPrice || unitPrice > economy.auctionMaxPrice ||
		unitPrice * static_cast<int64_t>(count) > static_cast<int64_t>(economy.goldMax)) { reject(Protocol::AUCTION_RESULT_BAD_PRICE); return; }

	// 혼잡 기준(D-235). 여기를 지나면 결과 적용(ApplyItemOpResult)에서 진행 수를 줄인다.
	if (!AuctionService::TryBeginDbWork()) { reject(Protocol::AUCTION_RESULT_TRY_LATER); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::AuctionRegister;
	op.itemId = owned->itemId;
	op.auctionDbId = itemDbId;
	op.auctionExpectCount = owned->count;
	op.auctionCount = count;
	op.auctionSlot = owned->slot;
	op.auctionUnitPrice = unitPrice;
	op.auctionDurationSec = economy.auctionDurationSec;

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	player->auctionAction.Reset(economy.auctionActionIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomAuction::PlayerAuctionBuy(shared_ptr<Player> player, int64_t listingId, int count)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::AuctionResult result) { SendAuctionReject(player, Protocol::CS_AUCTION_BUY, result, listingId); };

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::Change, 0);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { reject(check); return; }
	if (listingId <= 0) { reject(Protocol::AUCTION_RESULT_NO_LISTING); return; }
	// 수량(D-281 — 부분 구매): 1 이상. 남은 수량과의 비교는 서비스가 예약과 함께 한다.
	if (count < 1) { reject(Protocol::AUCTION_RESULT_NOT_ALLOWED); return; }

	if (!AuctionService::TryBeginDbWork()) { reject(Protocol::AUCTION_RESULT_TRY_LATER); return; }

	// 등록의 존재·값·판매자·남은 수량은 서비스의 목록이 안다. 여기서는 보유 골드를 실어 보내 서비스가 수량 × 단가와 비교하게 한다.
	// 산 물건은 수령함으로 가므로 빈 칸은 보지 않는다.
	const EconomyData& economy = DataManager::GetEconomy();
	DB_ItemOp op;
	op.kind = ItemOpKind::AuctionBuy;
	op.listingId = listingId;
	op.auctionBuyCount = count;
	op.auctionGold = player->GetGold();

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	player->auctionAction.Reset(economy.auctionActionIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomAuction::PlayerAuctionCancel(shared_ptr<Player> player, int npcId, int64_t listingId)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::AuctionResult result) { SendAuctionReject(player, Protocol::CS_AUCTION_CANCEL, result, listingId); };

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::NpcChange, npcId);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { reject(check); return; }
	if (listingId <= 0) { reject(Protocol::AUCTION_RESULT_NO_LISTING); return; }

	if (!AuctionService::TryBeginDbWork()) { reject(Protocol::AUCTION_RESULT_TRY_LATER); return; }

	DB_ItemOp op;
	op.kind = ItemOpKind::AuctionCancel;
	op.listingId = listingId;

	const EconomyData& economy = DataManager::GetEconomy();
	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	player->auctionAction.Reset(economy.auctionActionIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomAuction::PlayerMailClaim(shared_ptr<Player> player, int npcId, int64_t mailId)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::AuctionResult result) { SendAuctionReject(player, Protocol::CS_MAIL_CLAIM, result, mailId); };

	const Protocol::AuctionResult check = CheckAuctionRequest(player, AuctionRequest::NpcChange, npcId);
	if (check != Protocol::AUCTION_RESULT_SUCCESS) { reject(check); return; }
	if (mailId <= 0) { reject(Protocol::AUCTION_RESULT_NO_MAIL); return; }

	if (!AuctionService::TryBeginDbWork()) { reject(Protocol::AUCTION_RESULT_TRY_LATER); return; }

	// 우편이 아이템인지 골드인지는 메모리에 없다(수령함은 DB에만 있다). 아이템일 때 들어갈 빈 칸을 골라 보내고,
	// 빈 칸이 없으면 -1을 보낸다 — 골드 우편이면 그대로 받고, 아이템 우편이면 DB가 INVENTORY_FULL로 거부한다. 받은 아이템은 스택에 합치지 않는다.
	const EconomyData& economy = DataManager::GetEconomy();
	const vector<int> freeSlots = player->inventory.FreeSlots(economy.inventorySlots, 1);

	DB_ItemOp op;
	op.kind = ItemOpKind::MailClaim;
	op.mailId = mailId;
	op.claimSlot = freeSlots.empty() ? -1 : freeSlots[0];
	op.goldMax = economy.goldMax;

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	player->auctionAction.Reset(economy.auctionActionIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

// AuctionRegister·AuctionBuy·AuctionCancel·MailClaim 결과(RoomItems::ApplyItemOpResult가 부른다)
void RoomAuction::ApplyResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	// 요청 핸들러의 TryBeginDbWork와 짝이다. 서비스가 거부해 DB에 가지 않았어도, 플레이어가 방을 나갔어도 여기로 온다.
	AuctionService::EndDbWork();

	Protocol::PacketId request = Protocol::CS_MAIL_CLAIM;
	int64_t targetId = op.mailId;
	if (op.kind == ItemOpKind::AuctionRegister) { request = Protocol::CS_AUCTION_REGISTER; targetId = 0; }
	else if (op.kind == ItemOpKind::AuctionBuy) { request = Protocol::CS_AUCTION_BUY; targetId = op.listingId; }
	else if (op.kind == ItemOpKind::AuctionCancel) { request = Protocol::CS_AUCTION_CANCEL; targetId = op.listingId; }

	if (!result.success)
	{
		// 사유가 있으면 서비스나 DB가 거부한 것(바뀐 것 없음), 없으면 DB 실패다.
		const Protocol::AuctionResult reason = result.auctionResult != 0
			? static_cast<Protocol::AuctionResult>(result.auctionResult) : Protocol::AUCTION_RESULT_DB_ERROR;
		Metrics::AuctionRejected.fetch_add(1);
		LOG_DEBUG("Auction", "실패 player={} uid={} request={} id={} result={}", player->GetId(), op.playerUID, Protocol::PacketId_Name(request), targetId, Protocol::AuctionResult_Name(reason));
		if (session) session->Send(PacketSerializer::MAKE_SC_AUCTION_RESULT(request, reason, targetId, result.auctionRemain));
		return;
	}
	if (op.kind == ItemOpKind::MailClaim) Metrics::AuctionClaimed.fetch_add(1);
	if (!inRoom) return;

	vector<int64_t> removed;
	if (op.kind == ItemOpKind::AuctionRegister)
	{
		// 올린 수량이 인벤토리에서 빠진다: 통째면 행이 사라지고(DB에서는 경매 보관으로 옮겨짐), 일부면 그만큼 줄어든다.
		targetId = result.listingId;
		if (const ItemInstance* found = player->inventory.Find(op.auctionDbId))
		{
			if (op.auctionCount >= op.auctionExpectCount)
			{
				player->inventory.Remove(op.auctionDbId);
				removed.push_back(op.auctionDbId);
			}
			else
			{
				ItemInstance left = *found;
				left.count = op.auctionExpectCount - op.auctionCount;
				player->inventory.Set(left);
				changed.push_back(left);
			}
		}
	}
	else if (op.kind == ItemOpKind::MailClaim && result.claimDbId != 0)
	{
		// 받은 아이템은 기존 스택에 합치지 않고 고른 빈 칸에 한 행으로 들어온다.
		if (DataManager::GetItemData(result.claimItemId) != nullptr)
		{
			const ItemInstance got{ result.claimDbId, result.claimItemId, result.claimCount, 0, op.claimSlot };
			player->inventory.Set(got);
			changed.push_back(got);
		}
		else
		{
			// ItemTable에 없는 종류: 로그인 때처럼 메모리에는 올리지 않고 그 칸만 비워 둔다(DB 행은 그대로).
			LOG_WARN("Item", "수령한 아이템 종류 {} 가 ItemTable에 없습니다 (PlayerId {}, ItemDbId {})", result.claimItemId, op.playerUID, result.claimDbId);
			player->inventory.ReserveSlot(op.claimSlot);
		}
	}
	// 구매는 골드만 줄고(산 물건은 수령함), 취소는 인벤토리가 바뀌지 않는다(아이템은 수령함).
	if (result.gold >= 0)
		player->SetGold(result.gold);

	if (session)
	{
		if (op.kind != ItemOpKind::AuctionCancel)
			session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, removed, player->GetGold()));
		session->Send(PacketSerializer::MAKE_SC_AUCTION_RESULT(request, Protocol::AUCTION_RESULT_SUCCESS, targetId,
			op.kind == ItemOpKind::AuctionBuy ? result.auctionRemain : 0));
	}
}
