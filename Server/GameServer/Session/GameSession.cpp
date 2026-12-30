#include "pch.h"
#include "Session/GameSession.h"
#include "Packet/PacketHandler.h"
#include "Game/Object/Player.h"
#include "Game/Room/Room.h"
#include "Game/Lobby/AuthLobby.h"
#include "Data/ServerData.h"
#include "Db/DatabaseWorker.h"
#include "Utils/Metrics.h"

void GameSession::OnDisconnected()
{
	HandlePlayerGone();
}

void GameSession::HandlePlayerGone()
{
	// 로그인 전에 끊기면 _currPlayer가 아직 없다.
	shared_ptr<Player> player = GetPlayer();
	if (player == nullptr) return;
	if (_playerGoneHandled.exchange(true)) return;

	if (shared_ptr<Room> room = player->GetCurrentRoom()) {
		// 접속 목록에서 빼는 신호는 퇴장 처리와 마지막 저장이 끝난 뒤 Room이 보낸다(RoomSaves::NotifyClosedIfDone).
		room->PushJob(&Room::PlayerLeaveRoom, player);
	}
	else {
		// 방에 들어가기 전에 끊겼다: 저장할 것이 없으므로 바로 알린다(명부·채널 인원 정리 → 로비의 접속 목록 정리, 더미 봇 포함).
		// 이 직후 입장 요청이 처리돼도 서비스가 명부에 없는 세션을 버리고, 먼저 처리됐다면 입장 잡이 끊긴 세션을 보고 취소한다.
		GWorld->PushJob(&WorldService::OnPlayerClosed, player->GetId(), player->GetPlayerUID(), player->isDummy);
	}
}

void GameSession::OnRecvPacket(BYTE* buffer, int len)
{
	if (IsKicking()) return;
	_recvMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();

	// 방의 작업 줄에 넣기 전에 막는다 — 넣은 뒤에 거르면 같은 방 사람들의 처리가 이미 밀린다.
	if (false == _recvLimiter.OnPacket(_recvMs, GServerConfig.recvPacketsPerSec, GServerConfig.recvBurstPackets))
	{
		if (false == BeginKick()) return;
		Metrics::FloodKicks.fetch_add(1);
		const string detail = format("패킷 {}개 / {}ms", _recvLimiter.Received(), _recvLimiter.ElapsedMs());
		shared_ptr<Player> player = GetPlayer();
		if (player != nullptr)
		{
			LOG_WARN("Security", "대량 전송으로 끊습니다: account={} player={} {}", player->GetAccountUID(), player->GetPlayerUID(), detail);
			player->SaveKickLog(KickLogReason::PacketFlood, detail);
		}
		else
			LOG_WARN("Security", "대량 전송으로 끊습니다: 로그인 전 연결 {} {}", GetId(), detail);
		Disconnect(L"Recv flood");
		return;
	}

	PacketHandler::ProcessPacket(GetGameSessionRef(), buffer, len);
}

long long GameSession::StampPlayerTime(uint64_t clientTimeMs)
{
	const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID);   // 서버 시작 때 존재를 확인했다
	const int longDelays = _playerClock.LongDelays();
	const long long playerMs = _playerClock.Stamp(clientTimeMs, _recvMs, PlayerClock::Rule{ static_cast<double>(rule->maxEarlyMs), static_cast<double>(rule->maxLateMs) });
	_playerTimeOffsetMs.store(_playerClock.OffsetMs(), memory_order_relaxed);

	// 통신이 나쁜 정상 이용자와 막힌 척하는 사람을 구분할 수 없어 점수는 올리지 않고 횟수만 남긴다.
	if (_playerClock.LongDelays() > longDelays)
	{
		if (shared_ptr<Player> player = GetPlayer())
			LOG_INFO("MoveWatch", "보낸 시각보다 1초 넘게 늦게 옴: account={} player={} {:.0f}ms (이 접속에서 {}번째)", player->GetAccountUID(), player->GetPlayerUID(), _playerClock.LagMs(), _playerClock.LongDelays());
	}
	return playerMs;
}

void GameSession::SyncPlayerTime(uint64_t clientTimeMs)
{
	_playerClock.SyncFirst(clientTimeMs, _recvMs);
}
