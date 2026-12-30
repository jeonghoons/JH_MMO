#include "pch.h"
#include "Game/Room/RoomSaves.h"
#include "Game/Room/Room.h"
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
#include "Game/Room/RoomQuest.h"
#include "Game/Room/RoomTransfer.h"

void RoomSaves::NotifyClosedIfDone(const shared_ptr<Player>& player)
{
	if (player == nullptr) return;
	if (player->closedNotified) return;

	// 아직 방에 있다(같은 id를 다른 플레이어가 다시 쓸 수 있으므로 포인터로 비교).
	const auto it = _room._players.find(player->GetId());
	if (it != _room._players.end() && it->second == player) return;

	// 접속이 살아 있다(입장에 실패해 방 밖에 있는 경우 등). 끊길 때 퇴장 잡이 다시 부른다.
	const shared_ptr<GameSession> session = player->GetSession();
	if (session != nullptr && session->IsConnected()) return;

	// DB에 가 있는 작업이 남았다. 결과를 받는 쪽이 다시 부른다.
	if (player->HasUnfinishedWork()) return;

	// 접속자 명부·채널 인원은 WorldService가 정리하고(더미 봇 포함), 중복 접속 목록(_online)은 서비스가 로비에 이어서 알린다(DG3a).
	if (player->closedNotified.exchange(true)) return;
	GWorld->PushJob(&WorldService::OnPlayerClosed, player->GetId(), player->GetPlayerUID(), player->isDummy);
}

void RoomSaves::CheckDbResultOwner(const shared_ptr<Player>& player, const char* what)
{
	if (player == nullptr || _room.IsInRoom(player)) return;
	const shared_ptr<Room> owner = player->GetCurrentRoom();
	if (owner == nullptr || owner.get() == &_room) return;   // 접속 해제로 이 방에서 나간 플레이어(정상 — 반영을 건너뛴다)

	// 다른 Room으로 옮긴 플레이어의 DB 결과가 옛 Room으로 왔다: 메모리에 반영되지 않으므로 접속을 끊어 다음 로그인 때 DB 값을 읽게 한다.
	LOG_ERROR("RoomMove", "DB 결과({})가 옛 Room {} 으로 왔습니다 (PlayerId {}, 지금 Room {}) — 접속을 끊습니다", what, _room._info.roomId, player->GetPlayerUID(), owner->GetRoomId());
	Metrics::DbResultOrphan.fetch_add(1);
	if (shared_ptr<GameSession> session = player->GetSession())
		session->ForceClose(L"RoomMove: DB result arrived at the old room");
}

void RoomSaves::RequestQuickSlotSave(shared_ptr<Player> player)
{
	if (player == nullptr || player->GetPlayerUID() == 0 || player->isDummy) return;

	// Room 이동 대기·이동 중에는 새 저장을 보내지 않는다(DG3b). 도착 Room이 들어오기 처리 끝에서 다시 부른다(값이 다르면 그때 저장).
	if (player->roomMove.Active() && _room.IsInRoom(player)) return;

	Player::SaveState& state = player->quickSlotSave;
	if (state.inFlight)
	{
		// DB 작업 스레드가 여러 개라 연달아 보내면 순서가 뒤바뀔 수 있다. 끝난 뒤 최신 값으로 한 번 더 보낸다.
		state.dirty = true;
		return;
	}

	state.dirty = false;
	if (player->quickSlots == player->lastSavedQuickSlots) return;   // DB에 있는 값과 같다

	state.inFlight = true;
	GDbWorker->PushDbJob(&DatabaseWorker::SaveQuickSlots, _room.shared_from_this(), player, player->GetPlayerUID(), player->quickSlots);
}

void RoomSaves::OnQuickSlotsSaved(shared_ptr<Player> player, QuickSlotArray saved, bool success)
{
	CheckDbResultOwner(player, "quickSlotSave");
	Player::SaveState& state = player->quickSlotSave;
	state.inFlight = false;
	const bool inRoom = _room.IsInRoom(player);

	if (success)
	{
		player->lastSavedQuickSlots = saved;
		// 저장하는 동안 또 바뀌었거나 그 사이 방을 나갔으면 최신 값으로 한 번 더(값이 같으면 보내지 않는다).
		if (state.dirty || !inRoom)
			RequestQuickSlotSave(player);
	}
	// 실패: 방에 있으면 다음 변경·퇴장 때 다시 저장한다(lastSavedQuickSlots가 그대로라 값이 다르면 다시 보낸다).
	// 방을 나갔으면 다음 기회가 없으므로 시한까지 다시 시도한다.
	else if (!inRoom && false == ScheduleLeaveRetry(player))
	{
		LOG_ERROR("Room", "액티브 칸 퇴장 저장을 포기합니다 (PlayerId {}) — DB에는 이전 배치가 남습니다", player->GetPlayerUID());
	}

	_room.GetTransfer().TryAdvanceMove(player);   // 이 저장을 기다리던 Room 이동(DG3b)
	// 방을 나간 플레이어의 마지막 저장이 끝났으면 접속 목록에서 빼게 한다(A2.7).
	NotifyClosedIfDone(player);
}

void RoomSaves::UpdateSaves(long long nowMs)
{
	const long long intervalMs = static_cast<long long>(GServerConfig.playerSaveIntervalSec) * 1000;
	for (const auto& [id, player] : _room._players)
	{
		if (nowMs < player->nextProgressSaveMs) continue;
		if (player->roomMove.Active()) continue;   // 이동이 끝난 뒤(도착 Room의 다음 틱) 저장한다
		player->nextProgressSaveMs = nowMs + intervalMs;
		RequestProgressSave(player);
		// 퀘스트 진행은 바뀔 때마다 저장하지만, 실패했거나 Room 이동이 취소돼 미룬 채 남은 것은 여기서 다시 보낸다(커진 값이 없으면 보내지 않는다).
		_room.GetQuest().RequestQuestSave(player);
	}
	_room.GetTransfer().UpdateMoves(nowMs);
}

void RoomSaves::RequestProgressSave(shared_ptr<Player> player)
{
	if (player == nullptr || player->GetPlayerUID() == 0) return;   // DB 캐릭터가 아닌 경우(로그인 전 등)
	if (player->isDummy) return;                                     // 더미 봇은 전원이 한 행을 쓴다
	// Room 이동 대기·이동 중에는 새 저장을 보내지 않는다(DG3b). 값은 Player가 들고 가고 도착 Room의 주기 저장이 이어받는다.
	if (player->roomMove.Active() && _room.IsInRoom(player)) return;

	Player::SaveState& state = player->progressSave;
	if (state.inFlight)
	{
		state.dirty = true;
		Metrics::ProgressSaveCoalesced.fetch_add(1);
		return;
	}

	// 레벨·경험치를 쓰는 퀘스트 완료가 DB에 가 있다. 결과를 받은 뒤(RoomQuest::ApplyCompleteResult) 보낸다.
	if (player->itemOp.writesExp)
	{
		state.dirty = true;
		return;
	}

	// DB에 있는 값과 같으면 보내지 않는다.
	const DB_PlayerProgress snapshot = player->MakeProgressSnapshot();
	state.dirty = false;
	if (snapshot == player->lastSavedProgress) return;

	state.inFlight = true;
	Metrics::ProgressSaveSent.fetch_add(1);
	Metrics::ProgressSaveInFlight.fetch_add(1);
	GDbWorker->PushDbJob(&DatabaseWorker::SavePlayerProgress, _room.shared_from_this(), player, player->GetPlayerUID(), snapshot, Metrics::NowUs());
}

void RoomSaves::OnProgressSaved(shared_ptr<Player> player, DB_PlayerProgress saved, ProgressSaveResult result)
{
	CheckDbResultOwner(player, "progressSave");
	Metrics::ProgressSaveInFlight.fetch_sub(1);
	Player::SaveState& state = player->progressSave;
	state.inFlight = false;

	// 같은 id를 다른 플레이어가 다시 쓸 수 있으므로 포인터로 비교한다.
	const auto it = _room._players.find(player->GetId());
	const bool inRoom = it != _room._players.end() && it->second == player;

	if (result == ProgressSaveResult::Saved)
	{
		player->lastSavedProgress = saved;
		// 저장하는 동안 다시 요청됐거나 그 사이 방을 나갔으면 최신 값으로 한 번 더 저장한다(값이 같으면 보내지 않는다).
		if (state.dirty || !inRoom)
			RequestProgressSave(player);
	}
	else if (result == ProgressSaveResult::Behind)
	{
		// 이 저장보다 퀘스트 완료가 먼저 쓰였으면 정상이다: 완료 결과를 기다리거나(writesExp), 이미 반영된 더 새로운 값으로 다시 저장한다.
		const DB_PlayerProgress latest = player->MakeProgressSnapshot();
		if (player->itemOp.writesExp || latest.level != saved.level || latest.exp != saved.exp)
		{
			RequestProgressSave(player);
		}
		else
		{
			// 더 새로운 값이 없는데도 DB가 앞서 있다: 옛 값을 읽고 들어온 접속이다. 끊어서 다음 로그인 때 DB 값을 읽게 한다.
			LOG_ERROR("Room", "레벨·경험치가 DB보다 뒤처져 저장하지 않습니다 (PlayerId {}, Level {}, Exp {})", player->GetPlayerUID(), saved.level, saved.exp);
			player->lastSavedProgress = saved;   // 같은 값을 다시 보내지 않는다
			const shared_ptr<GameSession> session = inRoom ? player->GetSession() : nullptr;
			if (session) session->ForceClose(L"Save: progress is behind DB");
		}
	}
	// 실패: 방에 있으면 다음 주기에 다시 저장한다(lastSavedProgress가 그대로라 값이 다르면 다시 보낸다).
	// 방을 나갔으면 다음 기회가 없으므로 시한까지 다시 시도하고, 그래도 안 되면 값을 로그에 남긴다.
	else if (!inRoom && false == ScheduleLeaveRetry(player))
	{
		const DB_PlayerProgress lost = player->MakeProgressSnapshot();
		LOG_ERROR("Room", "퇴장 저장을 포기합니다 (PlayerId {}, Level {}, Exp {}, Hp {}) — DB에는 이전 값이 남습니다",
			player->GetPlayerUID(), lost.level, lost.exp, lost.hp);
	}

	_room.GetTransfer().TryAdvanceMove(player);   // 이 저장을 기다리던 Room 이동(DG3b)
	// 방을 나간 플레이어의 마지막 저장이 끝났으면(다시 보낸 저장이 없으면) 접속 목록에서 빼게 한다.
	NotifyClosedIfDone(player);
}

bool RoomSaves::ScheduleLeaveRetry(const shared_ptr<Player>& player)
{
	constexpr int RETRY_INTERVAL_MS = 1000;
	const long long nowMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	Player::LeaveRetryState& retry = player->leaveRetry;
	if (retry.deadlineMs == 0) retry.deadlineMs = nowMs + GServerConfig.leaveSaveRetrySec * 1000LL;
	if (nowMs >= retry.deadlineMs) return false;
	if (retry.scheduled) return true;   // 다른 종류의 저장이 이미 예약했다(한 번에 모두 다시 보낸다)

	retry.scheduled = true;
	// 던전이 닫힌 뒤에도 저장은 마쳐야 하므로 닫힘과 상관없이 실행한다.
	_room.ReserveJobAlways(RETRY_INTERVAL_MS, &RoomSaves::RetryLeaveSaves, player);
	return true;
}

void RoomSaves::RetryLeaveSaves(shared_ptr<Player> player)
{
	player->leaveRetry.scheduled = false;
	RequestProgressSave(player);
	RequestQuickSlotSave(player);
	_room.GetQuest().RequestQuestSave(player);
	NotifyClosedIfDone(player);   // 그사이 다른 경로로 모두 저장됐으면 보낼 것이 없다
}
