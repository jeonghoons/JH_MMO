#include "CorePch.h"
#include "Network/Listener.h"
#include "Network/ServerService.h"
#include "Network/IocpEvent.h"
#include "Network/Session.h"
#include "Network/NetAddress.h"
#include "Network/NetStats.h"

Listener::~Listener()
{
	if (_listenSocket != INVALID_SOCKET)
		::closesocket(_listenSocket);
	delete _acceptOver;
}

HANDLE Listener::GetHandle()
{
	return reinterpret_cast<HANDLE>(_listenSocket);
}

void Listener::Dispatch(class IocpEvent* iocpEvent, int numBytes)
{
	// 일어나면 안 된다. 예전에는 exit(-1)이었으나 끝나지 않는 스레드의 join에서 프로세스가 멈췄다(감사 F6) — 로그만 남기고 버린다.
	if (iocpEvent->eventType != EventType::Accept)
	{
		LOG_ERROR("Network", "Listener에 Accept가 아닌 완료가 왔습니다 (type {}) — 버림", static_cast<int>(iocpEvent->eventType));
		return;
	}

	AcceptEvent* accpetEvent = static_cast<AcceptEvent*>(iocpEvent);
	ProcessAccept(accpetEvent);
}

bool Listener::StartAccept(shared_ptr<ServerService> service)
{
	_service = service;
	if (_service == nullptr)
		return false;

	_listenSocket = WSASocket(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);
	if (_listenSocket == INVALID_SOCKET)
		return false;

	if (_service->GetIocpInstance()->Register(shared_from_this()) == false)
		return false;

	if (SOCKET_ERROR == ::bind(_listenSocket, reinterpret_cast<SOCKADDR*>(&_service->GetNetAddress().GetSockAddr()), sizeof(SOCKADDR)))
		return false;

	if (SOCKET_ERROR == ::listen(_listenSocket, SOMAXCONN))
		return false;

	_acceptOver = new AcceptEvent();
	_acceptOver->owner = shared_from_this();
	RegisterAccept();

	return true;
}

void Listener::Close()
{
	// 락을 잡고 닫는다 — 다른 스레드가 이 핸들로 AcceptEx·setsockopt를 부르는 중이면 끝나기를 기다리고, 이 뒤에는 누구도 부르지 않는다.
	// 걸려 있던 AcceptEx는 실패 완료로 워커에게 오고(ProcessAccept가 세션을 놓음), 그때까지 이벤트(_acceptOver)는 Listener와 함께 살아 있다.
	lock_guard<mutex> lock(_listenLock);
	if (_closing.exchange(true))
		return;
	::closesocket(_listenSocket);
	// 닫은 뒤에는 멈춤 상태가 없다(다시 걸 일이 없음). 멈춤으로 들어가는 쪽도 이 락 안에서 _closing을 보므로 이 뒤에 다시 켜지지 않는다.
	_acceptStalled.store(false);
	_stallReported.store(false);
}

USHORT Listener::GetBoundPort()
{
	lock_guard<mutex> lock(_listenLock);
	if (_closing.load() || _listenSocket == INVALID_SOCKET)
		return 0;

	SOCKADDR_IN address{};
	int size = sizeof(address);
	if (SOCKET_ERROR == ::getsockname(_listenSocket, reinterpret_cast<SOCKADDR*>(&address), &size))
		return 0;
	return ::ntohs(address.sin_port);
}

void Listener::RetryIfStalled()
{
	if (_acceptStalled.load() == false || _closing.load())
		return;
	// 멈춤을 푸는 쪽이 받기 이벤트를 만질 권리를 가져간다. 동시에 불러도 한 스레드만 이긴다(Listener.h 머리 주석 ③ → ②).
	if (_acceptStalled.exchange(false) == false)
		return;

	RegisterAccept();
}

bool Listener::RegisterAccept()
{
	int failures = 0;
	int resets = 0;
	string lastFailure;

	while (true)
	{
		if (_closing.load())
			return false;

		// 세션을 만들지 못하는 것은 자원 문제다(소켓·커널 메모리 부족 — 원인은 ServerService::CreateSession이 로그에 남긴다)
		shared_ptr<Session> session = _service->CreateSession();
		if (session == nullptr)
		{
			lastFailure = "세션 생성 실패";
		}
		else
		{
			int errorCode = 0;
			{
				// 리슨 핸들을 쓰는 구간: Close()와 같은 락 안에서 닫혔는지 다시 본다(세션을 만드는 사이 닫혔을 수 있다)
				lock_guard<mutex> lock(_listenLock);
				if (_closing.load())
					return false;   // 방금 만든 세션은 지역 변수와 함께 사라진다

				_acceptOver->Init();
				_acceptOver->session = session;
				_acceptExCalls.fetch_add(1, memory_order_relaxed);

				DWORD numBytes{};
				const bool done = AcceptEx(_listenSocket, session->GetSocket(), session->GetRecvBuffer().WritePos(), 0,
					sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &numBytes, static_cast<LPOVERLAPPED>(_acceptOver)) != FALSE;
				errorCode = done ? 0 : ::WSAGetLastError();
				if (done || errorCode == WSA_IO_PENDING)
				{
					// 걸렸다(바로 끝났어도 완료는 IOCP로 온다). 이제 완료를 받은 워커가 _acceptOver를 쓰므로 이 스레드는 더 만지지 않는다.
					// 재개 로그는 락 안에서 남긴다 — 그 워커는 ProcessAccept에서 이 락을 거쳐야 하므로, 곧바로 다시 멈추더라도
					// 그 멈춤 로그가 이 줄보다 먼저 찍히지 않는다.
					if (_stallReported.exchange(false))
						LOG_INFO("Network", "접속 받기 재개");
					return true;
				}
				// 걸리지 않았다 — 완료가 오지 않으므로 _acceptOver는 아직 이 스레드의 것이다. 세션을 이벤트에서 뺀다.
				_acceptOver->session = nullptr;
			}
			session = nullptr;   // 실패한 세션(소켓)은 다음 시도 전에 놓는다

			// 받기 전에 상대가 끊은 연결 하나만의 문제다. 대기열에서 그 연결이 빠졌으므로 새 세션으로 바로 다시 건다.
			if (errorCode == WSAECONNRESET && ++resets <= ACCEPT_RESET_LIMIT)
				continue;

			lastFailure = format("AcceptEx 오류 {}", errorCode);
		}

		// 실패를 세고 멈춤을 알리는 것도 Close()와 같은 락 안에서 정한다. 세션을 만드는 사이에 닫혔으면(CC3) 그 실패는 종료 때문일 수 있고
		// 다시 걸 일도 없으므로, 세지 않고 멈춤도 남기지 않은 채 끝낸다(종료 뒤에 멈춤 Error·acceptFails가 남지 않게).
		lock_guard<mutex> lock(_listenLock);
		if (_closing.load())
			return false;

		NetStats::AcceptFails.fetch_add(1, memory_order_relaxed);
		if (++failures <= ACCEPT_RETRY_LIMIT)
			continue;

		// 자원 부족은 바로 다시 해도 풀리지 않는다. 워커가 헛돌지 않게 여기서 멈추고, 주기 호출(RetryIfStalled)이 다시 건다.
		// 이미 접속한 세션은 그대로 서비스된다. 멈춘 동안 들어온 연결은 OS 대기열에서 기다린다.
		if (_stallReported.exchange(true) == false)
			LOG_ERROR("Network", "접속 받기를 걸지 못해 새 접속을 멈춥니다 — {} ({}번 연속 실패). 주기적으로 다시 시도합니다", lastFailure, failures);
		// 권리를 내려놓는 마지막 동작이다. 이 뒤에는 RetryIfStalled를 부른 다른 스레드가 _acceptOver를 쓸 수 있으므로 아무것도 만지지 않는다.
		_acceptStalled.store(true);
		return false;
	}
}

void Listener::ProcessAccept(AcceptEvent* acceptEvent)
{
	// 이벤트의 세션을 꺼내 비운다. 다음 받기를 걸지 못하고 멈추더라도 이 세션이 이벤트에 붙잡혀 남지 않는다
	// (끊긴 뒤에도 소켓 하나를 쥐고 있으면 소켓 부족에서 회복하는 것을 스스로 막는다).
	shared_ptr<Session> session = std::move(acceptEvent->session);
	acceptEvent->session = nullptr;

	// 실패로 끝난 받기(받는 중에 상대가 끊음 등)는 완료에 오류가 실려 오지 않으므로 아래 두 호출의 실패로 알아낸다.
	// 그 연결 하나만의 문제라 세션을 놓고 다시 건다.
	bool contextUpdated = false;
	{
		lock_guard<mutex> lock(_listenLock);
		// 닫는 중(CC3): 리슨 소켓을 닫아 실패로 끝난 AcceptEx, 또는 닫기 직전에 받은 연결 — 세션으로 만들지 않고 버린다
		if (_closing.load())
			return;
		contextUpdated = (SOCKET_ERROR != ::setsockopt(session->GetSocket(), SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT,
			(char*)&_listenSocket, sizeof(_listenSocket)));
	}
	if (contextUpdated == false)
	{
		session = nullptr;
		RegisterAccept();
		return;
	}

	if (Session::IsTcpNoDelay())
	{
		BOOL noDelay = TRUE;
		::setsockopt(session->GetSocket(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
	}

	SOCKADDR_IN sockAddress;
	int sizeOfSockAddr = sizeof(sockAddress);
	if (SOCKET_ERROR == ::getpeername(session->GetSocket(), reinterpret_cast<SOCKADDR*>(&sockAddress), &sizeOfSockAddr))
	{
		session = nullptr;
		RegisterAccept();
		return;
	}

	NetStats::Accepts.fetch_add(1, memory_order_relaxed);
	int newId = IdGenerate();
	session->SetId(newId);
	session->Connected();
	session = nullptr;   // 이제 서비스의 세션 목록이 잡고 있다

	RegisterAccept();
}
