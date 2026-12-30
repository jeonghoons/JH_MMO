#pragma once
#include "Network/Session.h"
#include "Session/PlayerClock.h"
#include "Session/RecvLimiter.h"

class Player;

// 게임 쪽 세션. 네트워크 계층의 Session 훅으로 패킷 처리와 접속 종료 정리를 맡는다.
class GameSession : public Session
{
public:
	shared_ptr<GameSession> GetGameSessionRef() { return static_pointer_cast<GameSession>(shared_from_this()); }

	// 이 연결로 로그인한 플레이어(로그인 전에는 nullptr). 로비 잡(AuthLobby::OnLoginSuccess)이 한 번 넣고, 수신 스레드(PacketHandler)와
	// Disconnect를 부른 스레드(HandlePlayerGone)가 읽으므로 원자적으로 읽고 쓴다(A5.0, 감사 F3). 한 핸들러 안에서는 한 번만 읽어 지역 변수로 쓴다.
	shared_ptr<Player>	GetPlayer() const { return _currPlayer.load(); }
	void				SetPlayer(shared_ptr<Player> player) { _currPlayer.store(std::move(player)); }

	// 끊긴 세션의 플레이어를 정리한다(세션당 한 번): 방에 있으면 퇴장 잡, 방에 들어가기 전이면 로비에 접속 종료를 알린다(A2.7).
	// OnDisconnected가 부르고, 로그인 처리 도중에 끊긴 경우(OnDisconnected가 _currPlayer를 못 본 경우)는 AuthLobby가 부른다.
	void				HandlePlayerGone();

	// 이 연결의 로그인 인증이나 가입이 DB에 가 있다(연결마다 1건). 로비 잡에서만 읽고 쓴다(AuthLobby::TryBeginAuth).
	bool				authInFlight = false;

	// CS_LOGIN을 받은 시각(us, Metrics::NowUs). 로비가 SC_LOGIN을 보낼 때 로그인 전체 시간 지표를 낸다(A5.4b).
	atomic<long long>	loginRecvUs = 0;

	// 처리 중인 패킷이 보내진 시각(플레이어 시각, PlayerClock). 수신 콜백(PacketHandler)에서만 부른다.
	long long			StampPlayerTime(uint64_t clientTimeMs);
	// 접속 뒤 첫 핑으로 플레이어 시각을 맞춘다. 수신 콜백에서만 부른다.
	void				SyncPlayerTime(uint64_t clientTimeMs);
	// 서버 시각 - 밀림이 없을 때의 플레이어 시각(PlayerClock::OffsetMs). 어느 스레드에서 읽어도 된다.
	long long			PlayerTimeOffsetMs() const { return _playerTimeOffsetMs.load(memory_order_relaxed); }

	// 추방을 시작한다(한 번만 true). 이 뒤로 온 패킷은 버린다. 알림(SC_KICK)과 끊기는 부른 쪽이 한다(Room::KickPlayer).
	bool				BeginKick() { return _kicking.exchange(true) == false; }
	bool				IsKicking() const { return _kicking.load(); }

protected:
	virtual void	OnDisconnected() override;
	virtual void	OnRecvPacket(BYTE* buffer, int len) override;

private:
	std::atomic<shared_ptr<Player>>	_currPlayer;
	atomic<bool>		_playerGoneHandled = false;
	atomic<bool>		_kicking = false;

	// 수신 콜백에서만 쓴다
	long long			_recvMs = 0;   // 처리 중인 패킷이 도착한 시각(steady_clock ms)
	RecvLimiter			_recvLimiter;
	PlayerClock			_playerClock;
	atomic<long long>	_playerTimeOffsetMs = 0;
};
