#pragma once
#include "Network/IocpCore.h"

class ServerService;
class AcceptEvent;

// 리슨 소켓 하나와 "받기"(AcceptEx) 하나를 가진다. 받기는 한 번에 하나만 걸려 있고, 걸려 있지 않은 동안 들어온 연결은
// OS 대기열(backlog)에서 기다린다.
//
// 받기 이벤트(_acceptOver)는 하나뿐이라 한 번에 한 스레드만 만져야 한다(SV10). 만지는 권리는 셋 중 정확히 한 곳에 있다:
//   ① AcceptEx가 걸려 있다 → 그 완료를 받은 워커(ProcessAccept → RegisterAccept)
//   ② 어떤 스레드가 RegisterAccept 안에 있다 → 그 스레드. AcceptEx가 성공(걸림)한 뒤에는 ①로 넘어갔으므로 더 만지지 않는다
//   ③ 멈춤(_acceptStalled == true) → 아무도 없음. RetryIfStalled가 exchange(false)로 가져간 한 스레드만 ②가 된다
// 그래서 주기 재시도(RetryIfStalled)와 IOCP 완료 처리가 같은 이벤트로 AcceptEx를 겹쳐 거는 일이 없다.
// 권리를 가진 스레드가 RegisterAccept 안에 있는 동안 이벤트의 세션(_acceptOver->session)은 비어 있다 — AcceptEx를 걸기 직전에만 넣고,
// 걸리지 않았으면 바로 뺀다. 멈춤 상태로 남는 세션이 없다.
//
// 리슨 소켓 핸들은 따로 _listenLock이 지킨다: Close()의 closesocket과, 핸들을 넘기는 호출(AcceptEx·SO_UPDATE_ACCEPT_CONTEXT·getsockname)이
// 같은 락 안에서 _closing을 확인한다. 실패를 세고 멈춤으로 들어가는 결정도 같은 락 안이라, 닫은 뒤에는 멈춤 상태가 남지 않는다. 닫힌 핸들 값은 OS가 곧바로 다른 소켓에 다시 줄 수 있어, 닫힌 뒤에는 그 값으로 아무것도 부르지 않는다.
// 락 범위: 세션 생성은 락 밖, 리슨 핸들을 쓰는 호출과 실패 계수·멈춤·재개 상태 변경(그 로그 포함)은 락 안. 락을 쥔 채 다른 Listener·서비스 락을 잡지 않는다.
class Listener : public IocpObject
{
public:
	// 받기를 걸지 못했을 때(세션 생성 실패·AcceptEx 오류) 그 자리에서 다시 해 보는 횟수. 이만큼 더 해도 안 되면 멈춤으로 들어간다.
	static constexpr int ACCEPT_RETRY_LIMIT = 3;
	// 받기 전에 상대가 끊은 연결(WSAECONNRESET)을 한 번에 건너뛰는 상한. 넘으면 보통 실패로 센다(워커가 여기서 끝없이 돌지 않게).
	static constexpr int ACCEPT_RESET_LIMIT = 64;
	// 세션 번호(= 게임의 플레이어 오브젝트 id)는 1부터 이 값까지 차례로 주고 끝에서 1로 돌아간다(SV6). 몬스터·NPC·드랍 id는 이보다 큰 범위(GameServer Room.h).
	// 돌아갈 때 접속 중인 번호를 건너뛰지 않는다 — 한 바퀴(약 5억 접속) 동안 끊기지 않은 세션이 있어야 겹친다(알려진 한계).
	static constexpr int SESSION_ID_LAST = 499999999;
	// 이번에 준 번호 다음 번호(단위 시험용으로 따로 둔다)
	static constexpr int NextSessionId(int id) { return (id >= SESSION_ID_LAST || id < 1) ? 1 : id + 1; }

	Listener() = default;
	~Listener();

	virtual HANDLE GetHandle() override;
	virtual void Dispatch(class IocpEvent* iocpEvent, int numBytes = 0) override;


public:
	// 실패는 포트를 열지 못한 경우뿐이다. 포트는 열었는데 첫 받기를 걸지 못하면 멈춤 상태로 true를 돌려준다(RetryIfStalled가 다시 건다).
	bool StartAccept(shared_ptr<ServerService> service);
	// 새 접속을 더 받지 않는다(CC3 정상 종료). 리슨 소켓을 닫으면 걸려 있던 AcceptEx가 실패로 끝나고, 다시 걸지 않는다.
	void Close();

	// 멈춤 상태면 받기를 다시 건다(주기 호출용, 어느 스레드에서 불러도 된다). 멈춤이 아니면 원자 변수 한 번 읽고 끝난다.
	// 부르는 쪽이 이 Listener를 살려 둔 채로 불러야 한다 — ServerService::RetryAcceptIfStalled는 서비스(= _listener 소유자)의
	// shared_ptr을 쥔 쪽이 부르므로 호출 중에 Listener가 사라지지 않는다.
	void RetryIfStalled();
	// 받기를 걸지 못해 새 접속을 받지 못하는 상태인가(다음 RetryIfStalled를 기다리는 중). 닫은 뒤에는 항상 false
	bool IsAcceptStalled() const { return _acceptStalled.load(); }
	// 리슨 소켓이 실제로 묶인 포트(포트 0으로 열어 OS가 고르게 했을 때 쓴다). 열기 전이거나 닫은 뒤에는 0.
	USHORT GetBoundPort();
	// AcceptEx를 부른 횟수(누적) — 닫은 뒤에 받기를 걸지 않는지 단위 시험이 확인한다.
	int AcceptExCallCount() const { return _acceptExCalls.load(); }


private:
	// 받기를 건다. 걸었으면 true. 닫는 중이거나 멈춤으로 들어갔으면 false. 위 ②의 권리를 가진 스레드만 부른다.
	bool RegisterAccept();
	void ProcessAccept(AcceptEvent* acceptEvent);
	int IdGenerate()
	{
		int id = _clientId.load();
		while (!_clientId.compare_exchange_weak(id, NextSessionId(id))) {}
		return id;
	}

private:
	mutex _listenLock;		// _listenSocket 핸들을 넘기는 호출과 Close()의 closesocket을 직렬화한다
	SOCKET _listenSocket = INVALID_SOCKET;
	atomic<bool> _closing = false;	// true로 바꾸는 것은 _listenLock 안에서만(Close)
	atomic<bool> _acceptStalled = false;
	atomic<bool> _stallReported = false;	// 멈춤 Error 로그를 남겼다 — 다시 걸릴 때까지 되풀이하지 않는다
	atomic<int> _clientId = 1;
	atomic<int> _acceptExCalls = 0;

	shared_ptr<ServerService> _service;
	AcceptEvent*  _acceptOver = nullptr;
};
