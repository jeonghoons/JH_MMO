#include "pch.h"
#include "Game/Room/RoomQuest.h"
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
#include "Game/Room/RoomTransfer.h"

// ---------------------------------------------------------------------------------------------------------------
// 퀘스트 (Q1, D-259·D-261 — Docs/Server/Quest.md "상태")
// ---------------------------------------------------------------------------------------------------------------
namespace
{
	// 거부를 본인에게 알린다. 성공은 결과 적용(ApplyItemOpResult)에서 SC_QUEST_UPDATE로 알린다.
	void SendQuestReject(const shared_ptr<Player>& player, Protocol::PacketId request, int questId, Protocol::QuestResult result)
	{
		Metrics::QuestRejected.fetch_add(1);
		LOG_DEBUG("Quest", "거부 player={} request={} quest={} result={}", player->GetId(), Protocol::PacketId_Name(request), questId, Protocol::QuestResult_Name(result));
		if (shared_ptr<Session> session = player->GetSession())
			session->Send(PacketSerializer::MAKE_SC_QUEST_RESULT(request, questId, result));
	}

	Protocol::QuestResult ToQuestResult(Protocol::ItemResult result)
	{
		switch (result)
		{
		case Protocol::ITEM_RESULT_SUCCESS: return Protocol::QUEST_RESULT_SUCCESS;
		case Protocol::ITEM_RESULT_NOT_IN_ROOM: return Protocol::QUEST_RESULT_NOT_IN_ROOM;
		case Protocol::ITEM_RESULT_TOO_FREQUENT: return Protocol::QUEST_RESULT_TOO_FREQUENT;
		case Protocol::ITEM_RESULT_BUSY: return Protocol::QUEST_RESULT_BUSY;
		case Protocol::ITEM_RESULT_TRY_LATER: return Protocol::QUEST_RESULT_TRY_LATER;
		default: return Protocol::QUEST_RESULT_NOT_ALLOWED;
		}
	}
}

Protocol::QuestResult RoomQuest::CheckQuestRequest(const shared_ptr<Player>& player, int npcId, shared_ptr<TownNpc>& outNpc)
{
	// 검증 순서(CheckShopRequest와 같다): 방 안 → 더미 봇 아님 → 생존 → 요청 간격·진행 중인 작업 → 거래 중 아님 → 퀘스트 NPC 존재 → 거리
	if (false == _room.IsInRoom(player)) return Protocol::QUEST_RESULT_NOT_IN_ROOM;
	if (player->isDummy || player->GetPlayerUID() == 0) return Protocol::QUEST_RESULT_NOT_ALLOWED;
	if (player->GetStat().IsDead()) return Protocol::QUEST_RESULT_DEAD;
	// 수락·완료 모두 아이템 작업이다: 요청 간격 → Room 이동 중·진행 중인 작업(BUSY)
	const Protocol::ItemResult check = _room.GetItems().CheckItemRequest(player);
	if (check != Protocol::ITEM_RESULT_SUCCESS) return ToQuestResult(check);
	// 1:1 거래가 열려 있으면(요청 대기 포함) 퀘스트 전체를 막는다 — 완료가 인벤토리에서 아이템을 회수하므로 상점과 같은 규칙(D-201).
	if (player->tradeId != 0) return Protocol::QUEST_RESULT_IN_TRADE;

	const shared_ptr<TownNpc> npc = _room.GetNpcs().GetNpc(npcId);
	if (npc == nullptr || !npc->IsQuest()) return Protocol::QUEST_RESULT_NO_QUEST;

	const Protocol::PositionInfo& myPos = player->GetPosition();
	const Protocol::PositionInfo& npcPos = npc->GetPosition();
	const float dx = npcPos.x() - myPos.x(), dy = npcPos.y() - myPos.y();
	const float range = static_cast<float>(DataManager::GetEconomy().shopRangeCm);
	if (dx * dx + dy * dy > range * range) return Protocol::QUEST_RESULT_TOO_FAR;

	outNpc = npc;
	return Protocol::QUEST_RESULT_SUCCESS;
}

void RoomQuest::PlayerQuestRequest(shared_ptr<Player> player, int npcId, int questId)
{
	if (player == nullptr) return;
	auto reject = [&](Protocol::QuestResult result) { SendQuestReject(player, Protocol::CS_QUEST_REQUEST, questId, result); };

	shared_ptr<TownNpc> npc;
	const Protocol::QuestResult check = CheckQuestRequest(player, npcId, npc);
	if (check != Protocol::QUEST_RESULT_SUCCESS) { reject(check); return; }

	// 퀘스트 존재 → 그 NPC가 주는 퀘스트
	const QuestData* quest = DataManager::GetQuestData(questId);
	if (quest == nullptr || quest->npcId != npc->GetTemplateId()) { reject(Protocol::QUEST_RESULT_NO_QUEST); return; }

	// 요청 하나(D-264): 할 일은 클라이언트가 아니라 서버의 퀘스트 상태가 정한다 — 받지 않음 = 수락, 진행 중 = 완료 시도, 완료함 = 거부.
	// 수락 DB 작업 중에 온 두 번째 요청은 CheckQuestRequest의 BUSY로 막힌다(연타가 바로 완료로 이어지지 않음).
	const Protocol::QuestState state = player->GetQuestState(questId);
	if (state == Protocol::QUEST_STATE_COMPLETED) { reject(Protocol::QUEST_RESULT_ALREADY_DONE); return; }
	if (state == Protocol::QUEST_STATE_ACTIVE) { BeginQuestComplete(player, *quest, questId); return; }
	BeginQuestAccept(player, questId);
}

void RoomQuest::BeginQuestAccept(const shared_ptr<Player>& player, int questId)
{
	// 받지 않은 상태(호출 전에 확인). 권장 레벨은 안내용이라 보지 않는다(D-259).
	DB_ItemOp op;
	op.kind = ItemOpKind::QuestAccept;
	op.questId = questId;

	player->itemOp.interval.Reset(DataManager::GetEconomy().itemMinIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomQuest::BeginQuestComplete(const shared_ptr<Player>& player, const QuestData& questData, int questId)
{
	// 진행 중인 상태(호출 전에 확인). 조건(처치 수·수집 수량)·보상 칸·골드 상한을 보고 한 트랜잭션으로 보낸다.
	auto reject = [&](Protocol::QuestResult result) { SendQuestReject(player, Protocol::CS_QUEST_REQUEST, questId, result); };
	const QuestData* quest = &questData;
	const auto entryIt = player->quests.find(questId);
	if (entryIt == player->quests.end()) return;   // 호출 전에 ACTIVE를 확인했다

	const EconomyData& economy = DataManager::GetEconomy();
	DB_ItemOp op;
	op.kind = ItemOpKind::QuestComplete;
	op.questId = questId;

	// 보상이 들어갈 칸은 "회수를 적용한 뒤의 인벤토리"로 계획한다 — 제출해서 빈 칸에 보상이 들어갈 수 있다(DB도 회수 → 추가 순서).
	Inventory afterTake = player->inventory;
	if (quest->kind == QuestKind::Kill)
	{
		if (entryIt->second.progress < quest->count) { reject(Protocol::QUEST_RESULT_NOT_FINISHED); return; }
		op.questProgress = entryIt->second.progress;
	}
	else
	{
		// 인벤토리 위치의 그 종류만 센다(1:1 거래 중이면 위에서 이미 거부했다). 수량이 적은 스택부터 가져간다(같으면 ItemDbId 순).
		vector<const ItemInstance*> stacks;
		int64_t have = 0;
		for (const auto& [dbId, item] : player->inventory.Items())
		{
			if (item.equipPart != 0 || item.itemId != quest->targetId) continue;
			stacks.push_back(&item);
			have += item.count;
		}
		if (have < quest->count) { reject(Protocol::QUEST_RESULT_NOT_ENOUGH_ITEM); return; }
		std::stable_sort(stacks.begin(), stacks.end(), [](const ItemInstance* a, const ItemInstance* b) { return a->count < b->count; });

		int32_t remain = quest->count;
		for (const ItemInstance* stack : stacks)
		{
			if (remain <= 0) break;
			const int32_t take = std::min(remain, stack->count);
			op.questTakes.push_back({ stack->dbId, stack->count, take });
			if (take >= stack->count)
			{
				afterTake.Remove(stack->dbId);
			}
			else
			{
				ItemInstance left = *stack;
				left.count -= take;
				afterTake.Set(left);
			}
			remain -= take;
		}
		op.questTakeItemId = quest->targetId;
	}

	if (quest->rewardItemId != 0)
	{
		// 덜 찬 스택부터 채우고 남으면 새 칸. 전부 들어갈 자리가 없으면 통째로 거부한다(D-155).
		const ItemData* reward = DataManager::GetItemData(quest->rewardItemId);   // 로더가 존재를 확인했다
		if (reward == nullptr || false == afterTake.PlanAdd(quest->rewardItemId, quest->rewardItemCount, reward->maxStack, economy.inventorySlots, op.fills, op.newCounts, op.newSlots))
		{
			reject(Protocol::QUEST_RESULT_INVENTORY_FULL);
			return;
		}
		op.itemId = quest->rewardItemId;
	}
	if (quest->rewardGold > 0)
	{
		// 상한을 넘기는 보상은 거부한다(일부만 주지 않는다). 실제 증액은 DB에서 조건부로 하고 잔액을 돌려받는다(D-152).
		if (quest->rewardGold > static_cast<int64_t>(economy.goldMax) - player->GetGold()) { reject(Protocol::QUEST_RESULT_GOLD_FULL); return; }
		op.goldDelta = quest->rewardGold;
		op.goldMax = economy.goldMax;
	}
	// 보상 경험치도 같은 트랜잭션에 쓴다. 최대 레벨이면 쌓이지 않으므로 쓰지 않는다.
	if (const Player::ExpGain gain = player->PreviewExp(quest->rewardExp); gain.gained > 0)
	{
		op.newLevel = gain.newLevel;
		op.newExp = gain.newExp;
	}

	player->itemOp.interval.Reset(economy.itemMinIntervalMs);
	_room.GetItems().StartItemOp(player, op);
}

void RoomQuest::RequestQuestSave(shared_ptr<Player> player)
{
	if (player == nullptr || player->GetPlayerUID() == 0 || player->isDummy) return;

	// Room 이동 대기·이동 중에는 새 저장을 보내지 않는다(DG3b). 도착 Room이 들어오기 처리 끝에서 다시 부른다(커진 값이 있으면 그때 저장).
	if (player->roomMove.Active() && _room.IsInRoom(player)) return;

	Player::SaveState& state = player->questSave;
	if (state.inFlight)
	{
		// DB 작업 스레드가 여러 개라 연달아 보내면 순서가 뒤바뀔 수 있다. 끝난 뒤 최신 값으로 한 번 더 보낸다.
		state.dirty = true;
		return;
	}

	state.dirty = false;
	const QuestProgressList list = player->MakeQuestSaveList();
	if (list.empty()) return;   // DB 값보다 커진 것이 없다

	state.inFlight = true;
	Metrics::QuestSaveSent.fetch_add(1);
	Metrics::QuestSaveInFlight.fetch_add(1);
	GDbWorker->PushDbJob(&DatabaseWorker::SaveQuestProgress, _room.shared_from_this(), player, player->GetPlayerUID(), list);
}

void RoomQuest::OnQuestSaved(shared_ptr<Player> player, QuestProgressList saved, bool success)
{
	_room.GetSaves().CheckDbResultOwner(player, "questSave");
	Metrics::QuestSaveInFlight.fetch_sub(1);
	Player::SaveState& state = player->questSave;
	state.inFlight = false;
	const bool inRoom = _room.IsInRoom(player);

	if (success)
	{
		for (const auto& [questId, progress] : saved)
		{
			// 저장하는 동안 완료된 퀘스트는 완료 트랜잭션이 최종 값을 적었다(DB 값 기록도 그때 지웠다) — 다시 만들지 않는다.
			if (player->GetQuestState(questId) != Protocol::QUEST_STATE_ACTIVE) continue;
			int32_t& savedProgress = player->lastSavedQuestProgress[questId];
			savedProgress = std::max(savedProgress, progress);
		}
		// 저장하는 동안 또 올랐거나 그 사이 방을 나갔으면 최신 값으로 한 번 더(커진 값이 없으면 보내지 않는다).
		if (state.dirty || !inRoom)
			RequestQuestSave(player);
	}
	// 실패: 방에 있으면 다음 처치·주기 저장·퇴장 때 다시 저장한다(DB 값 기록이 그대로라 다시 보낸다).
	// 방을 나갔으면 다음 기회가 없으므로 시한까지 다시 시도한다.
	else if (!inRoom && false == _room.GetSaves().ScheduleLeaveRetry(player))
	{
		LOG_ERROR("Room", "퀘스트 진행 퇴장 저장을 포기합니다 (PlayerId {}) — DB에는 이전 처치 수가 남습니다", player->GetPlayerUID());
	}

	_room.GetTransfer().TryAdvanceMove(player);   // 이 저장을 기다리던 Room 이동(DG3b)
	// 방을 나간 플레이어의 마지막 저장이 끝났으면 접속 목록에서 빼게 한다(A2.7).
	_room.GetSaves().NotifyClosedIfDone(player);
}

void RoomQuest::CreditKill(const vector<shared_ptr<Player>>& receivers, int monsterTemplateId)
{
	if (receivers.empty()) return;   // 막타를 알 수 없거나 더미 봇

	// 인정 대상 = 경험치를 받는 사람. 던전 Room에서는 막타와 같은 파티인 이 방의 전원도 인정한다 — 죽어 있거나 시야 밖이어도(D-261:
	// 우두머리전에서 죽은 파티원·다른 방을 정리하던 파티원이 함께 깬 것으로 친다). 로딩 대기 중(_loading)인 사람은 아직 방에 없다.
	vector<shared_ptr<Player>> targets = receivers;
	const shared_ptr<Player>& lastHitter = receivers.front();
	if (_room._info.kind == RoomKind::Dungeon && lastHitter->partyId != 0)
	{
		for (const auto& [id, member] : _room._players)
		{
			if (member->isDummy || member->partyId != lastHitter->partyId) continue;
			if (std::find(targets.begin(), targets.end(), member) != targets.end()) continue;
			targets.push_back(member);
		}
	}

	for (const shared_ptr<Player>& target : targets)
	{
		bool changed = false;
		for (auto& [questId, entry] : target->quests)
		{
			if (entry.state != Protocol::QUEST_STATE_ACTIVE) continue;
			const QuestData* quest = DataManager::GetQuestData(questId);
			if (quest == nullptr || quest->kind != QuestKind::Kill || quest->targetId != monsterTemplateId) continue;
			if (entry.progress >= quest->count) continue;   // 목표에 닿으면 더 세지 않는다(완료는 NPC에게 가서 요청한다)

			++entry.progress;
			changed = true;
			Metrics::QuestKillCredits.fetch_add(1);
			LOG_DEBUG("Quest", "처치 인정 player={} quest={} monster={} progress={}/{}", target->GetId(), questId, monsterTemplateId, entry.progress, quest->count);
			if (shared_ptr<Session> session = target->GetSession())
				session->Send(PacketSerializer::MAKE_SC_QUEST_UPDATE(questId, entry.state, entry.progress));
		}
		// 바뀔 때마다 저장한다(D-261). 저장이 진행 중이면 끝난 뒤 최신 값으로 한 번 더 간다.
		if (changed)
			RequestQuestSave(target);
	}
}

// QuestAccept 결과(RoomItems::ApplyItemOpResult가 부른다)
void RoomQuest::ApplyAcceptResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	if (!result.success)
	{
		// 롤백 확인: 바뀐 것 없음(결과 불명이면 위에서 접속을 끊었다 — 다음 로그인 때 DB 값을 읽는다).
		if (session) session->Send(PacketSerializer::MAKE_SC_QUEST_RESULT(Protocol::CS_QUEST_REQUEST, op.questId, Protocol::QUEST_RESULT_DB_ERROR));
		return;
	}
	Metrics::QuestAccepted.fetch_add(1);
	LOG_DEBUG("Quest", "수락 player={} uid={} quest={}", player->GetId(), op.playerUID, op.questId);
	if (!inRoom) return;

	Player::QuestEntry& entry = player->quests[op.questId];
	entry.state = Protocol::QUEST_STATE_ACTIVE;
	entry.progress = 0;
	player->lastSavedQuestProgress[op.questId] = 0;
	if (session) session->Send(PacketSerializer::MAKE_SC_QUEST_UPDATE(op.questId, entry.state, entry.progress));
}

// QuestComplete 결과(RoomItems::ApplyItemOpResult가 부른다)
void RoomQuest::ApplyCompleteResult(ItemOpContext& ctx)
{
	const shared_ptr<Player>& player = ctx.player;
	const DB_ItemOp& op = ctx.op;
	const DB_ItemOpResult& result = ctx.result;
	const bool inRoom = ctx.inRoom;
	const shared_ptr<GameSession>& session = ctx.session;
	vector<ItemInstance>& changed = ctx.changed;
	if (!result.committed)
	{
		if (session) session->Send(PacketSerializer::MAKE_SC_QUEST_RESULT(Protocol::CS_QUEST_REQUEST, op.questId, Protocol::QUEST_RESULT_DB_ERROR));
		// 완료를 기다리며 미룬 진행 저장(RoomSaves::RequestProgressSave)
		if (player->progressSave.dirty || !inRoom) _room.GetSaves().RequestProgressSave(player);
		return;
	}
	Metrics::QuestCompleted.fetch_add(1);
	const QuestData* quest = DataManager::GetQuestData(op.questId);
	const int rewardExp = quest != nullptr ? quest->rewardExp : 0;
	LOG_DEBUG("Quest", "완료 player={} uid={} quest={} 회수 {}행 보상 item={} gold=+{} 잔액={} exp=+{}", player->GetId(), op.playerUID, op.questId,
		op.questTakes.size(), op.itemId, op.goldDelta, result.gold, rewardExp);
	if (!inRoom || !result.success)
	{
		// 결과를 기다리는 동안 접속이 끊겨 방을 나갔거나, 완료는 커밋됐는데 새 행 번호·잔액을 다 읽지 못해 접속을 끊었다: 아이템·골드·퀘스트 상태는 DB에 들어갔고 다음 로그인 때 읽는다.
		// 보상 경험치도 DB에 들어갔지만 메모리에 더해 두어야, 완료를 기다리는 동안 사냥으로 얻은 경험치까지 합친 값이
		// 마지막 진행 상황 저장에 실린다(패킷·명부 통지 없음). 다른 Room으로 옮긴 플레이어에게는 경험치를 더하지 않는다(CheckDbResultOwner가 접속 종료를 요청했다).
		const shared_ptr<Room> owner = player->GetCurrentRoom();
		if (rewardExp > 0 && (owner == nullptr || owner.get() == &_room))
		{
			player->AddExp(rewardExp);
			_room.GetSaves().RequestProgressSave(player);
		}
		return;
	}

	// 회수 → 보상 순서로 메모리에 반영한다(계획을 세운 순서 = DB가 실행한 순서). 같은 행이 두 번 바뀔 수 있어 마지막 값만 보낸다.
	vector<int64_t> removed;
	vector<int64_t> touched;
	auto touch = [&](int64_t dbId) { if (std::find(touched.begin(), touched.end(), dbId) == touched.end()) touched.push_back(dbId); };
	for (const DB_ItemOp::QuestTake& take : op.questTakes)
	{
		const ItemInstance* found = player->inventory.Find(take.itemDbId);
		if (found == nullptr) continue;
		if (take.take >= take.expectCount)
		{
			player->inventory.Remove(take.itemDbId);
			removed.push_back(take.itemDbId);
		}
		else
		{
			ItemInstance left = *found;
			left.count = take.expectCount - take.take;
			player->inventory.Set(left);
			touch(take.itemDbId);
		}
	}
	if (result.newDbIds.size() == op.newCounts.size())
	{
		for (const DB_ItemOp::Fill& fill : op.fills)
		{
			const ItemInstance* found = player->inventory.Find(fill.itemDbId);
			if (found == nullptr) continue;
			ItemInstance filled = *found;
			filled.count = fill.expectCount + fill.add;
			player->inventory.Set(filled);
			touch(fill.itemDbId);
		}
		for (size_t i = 0; i < op.newCounts.size(); ++i)
		{
			player->inventory.Set(ItemInstance{ result.newDbIds[i], op.itemId, op.newCounts[i], 0, op.newSlots[i] });
			touch(result.newDbIds[i]);
		}
	}
	else
	{
		// 일어나면 안 된다(쿼리와 결과 읽기가 어긋남). DB에는 반영됐으므로 다음 로그인 때 맞춰진다.
		LOG_ERROR("Quest", "퀘스트 완료 결과의 새 행 수가 다릅니다 (PlayerId {}, 기대 {}, 받음 {})", op.playerUID, op.newCounts.size(), result.newDbIds.size());
	}
	if (result.gold >= 0)
		player->SetGold(result.gold);
	for (const int64_t dbId : touched)
	{
		if (const ItemInstance* item = player->inventory.Find(dbId))
			changed.push_back(*item);
	}
	if (session) session->Send(PacketSerializer::MAKE_SC_INVENTORY_UPDATE(changed, removed, player->GetGold()));

	// 완료 표시. DB 값 기록은 지운다(완료 트랜잭션이 최종 처치 수를 적었다 — 진행 저장 대상에서 빠진다).
	Player::QuestEntry& entry = player->quests[op.questId];
	entry.state = Protocol::QUEST_STATE_COMPLETED;
	entry.progress = op.questProgress;
	player->lastSavedQuestProgress.erase(op.questId);
	if (session) session->Send(PacketSerializer::MAKE_SC_QUEST_UPDATE(op.questId, entry.state, entry.progress));

	// 보상 경험치: 메모리에 더하고(레벨업 방송 포함) 바로 저장을 요청한다 — 보상은 완료 트랜잭션에 있지만, 그동안 미룬 저장(사냥 경험치·HP)을 이어서 보낸다.
	if (rewardExp > 0)
	{
		_room.GetGrowth().ApplyExpGain(player, rewardExp);
		_room.GetSaves().RequestProgressSave(player);
	}
}
