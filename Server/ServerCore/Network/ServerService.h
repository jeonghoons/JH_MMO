#pragma once
#include "Network/Listener.h"
#include "Network/IocpCore.h"
#include "Network/Session.h"
#include "Network/NetAddress.h"
#include <functional>

// 접속마다 세션 객체를 만드는 함수. 콘텐츠 쪽이 자기 Session 파생 클래스를 넘긴다.
using SessionFactory = std::function<shared_ptr<Session>()>;

class ServerService : public enable_shared_from_this<ServerService>
{
public:
	ServerService(NetAddress address, shared_ptr<IocpCore> iocpCore, SessionFactory factory);
	~ServerService();

	// 포트를 열고 받기를 건다. 포트를 열지 못하면 false. 첫 받기만 걸지 못한 경우는 true(멈춤 상태 — RetryAcceptIfStalled가 다시 건다).
	bool Start();

	shared_ptr<IocpCore>& GetIocpInstance() { return _iocpCore; }
	NetAddress	GetNetAddress() { return _netAddress; }

	// 받기에 쓸 세션을 만들어 IOCP에 등록한다. 팩토리가 못 만들었거나 소켓·등록이 실패하면 nullptr.
	shared_ptr<Session>	CreateSession();
	void			AddSession(shared_ptr<Session> session);
	void			ReleaseSession(shared_ptr<Session> session);

	// 마지막 수신 뒤 timeoutMs가 지난 세션을 끊는다(유휴 타임아웃, D-220). 끊은 수를 돌려준다. 어느 스레드에서 불러도 된다.
	int			CloseIdleSessions(long long timeoutMs);
	// 정상 종료(CC3): 새 접속을 받지 않는다 / 지금 연결된 세션 목록(복사본)
	void		StopAccept();
	// 받기를 걸지 못해 멈춘 상태(SV10)면 다시 건다. 주기적으로 부른다(GameServer는 AuthLobby의 1초 잡). 어느 스레드에서 불러도 되고,
	// 멈춤이 아니면 하는 일이 없다. 부르는 쪽이 이 서비스의 shared_ptr을 쥐고 있어야 한다(호출 중 Listener가 살아 있게).
	void		RetryAcceptIfStalled();
	bool		IsAcceptStalled() const;
	// 리슨 소켓이 실제로 묶인 포트(주소의 포트를 0으로 주면 OS가 고른다). 시작 전이거나 StopAccept 뒤에는 0.
	USHORT		GetBoundPort();
	// AcceptEx를 부른 횟수(누적) — 단위 시험용
	int			AcceptExCallCount() const;
	vector<shared_ptr<Session>> SnapshotSessions();

private:
	RWLock					_lock;
	

	shared_ptr<Listener>		_listener;
	NetAddress				_netAddress;
	shared_ptr<IocpCore>		_iocpCore;
	SessionFactory			_sessionFactory;
	
	unordered_map<int, shared_ptr<Session>> _sessions;

};

