#include "CorePch.h"
#include "Network/Listener.h"
#include "Network/ServerService.h"
#include "Network/IocpEvent.h"
#include "Network/Session.h"
#include "Network/NetAddress.h"
#include "Network/NetStats.h"

Listener::~Listener()
{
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
	if (iocpEvent->_type != EventType::Accept)
	{
		LOG_ERROR("Network", "Listener에 Accept가 아닌 완료가 왔습니다 (type {}) — 버림", static_cast<int>(iocpEvent->_type));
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
	_acceptOver->_owner = shared_from_this();
	RegisterAccept(_acceptOver);

	return true;
}

void Listener::Close()
{
	if (_closing.exchange(true))
		return;
	// 핸들 값은 그대로 둔다 — 워커가 RegisterAccept에서 읽는 중일 수 있다(닫힌 핸들로 부른 AcceptEx는 실패하고 _closing으로 빠져나감)
	::closesocket(_listenSocket);
}

void Listener::RegisterAccept(AcceptEvent* acceptEvent)
{
	if (_closing.load())
	{
		acceptEvent->_session = nullptr;   // 받으려던 세션(소켓)을 놓는다
		return;
	}
	shared_ptr<Session> session = _service->CreateSession();
	_acceptOver->Init();
	_acceptOver->_session = session;

	DWORD num_bytes{};
	if (false == AcceptEx(_listenSocket, session->GetSocket(), session->_recvBuffer.WritePos(), 0,
		sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &num_bytes, static_cast<LPOVERLAPPED>(acceptEvent)))
	{
		const int errorCode = ::WSAGetLastError();
		if (errorCode != WSA_IO_PENDING)
		{
			RegisterAccept(_acceptOver);
		}
	}

}

void Listener::ProcessAccept(AcceptEvent* acceptEvent)
{
	shared_ptr<Session> session = acceptEvent->_session;
	// 닫는 중(CC3): 리슨 소켓을 닫아 실패로 끝난 AcceptEx, 또는 닫기 직전에 받은 연결 — 세션으로 만들지 않고 버린다
	if (_closing.load())
	{
		acceptEvent->_session = nullptr;
		return;
	}

	::setsockopt(session->GetSocket(), SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT,
		(char*)&_listenSocket, sizeof(_listenSocket));

	if (Session::TcpNoDelay())
	{
		BOOL noDelay = TRUE;
		::setsockopt(session->GetSocket(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
	}

	SOCKADDR_IN sockAddress;
	int sizeOfSockAddr = sizeof(sockAddress);
	if (SOCKET_ERROR == ::getpeername(session->GetSocket(), reinterpret_cast<SOCKADDR*>(&sockAddress), &sizeOfSockAddr))
	{
		RegisterAccept(acceptEvent);
		return;
	}

	NetStats::Accepts.fetch_add(1, memory_order_relaxed);
	session->SetNetAddress(NetAddress(sockAddress));
	int newId = IdGenerate();
	session->SetId(newId);
	session->Connected();

	

	RegisterAccept(acceptEvent);
}
