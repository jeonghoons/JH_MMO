#pragma once
#include "Network/IocpCore.h"

class ServerService;
class AcceptEvent;



class Listener : public IocpObject
{
	
public:
	Listener() = default;
	~Listener();

	virtual HANDLE GetHandle() override;
	virtual void Dispatch(class IocpEvent* iocpEvent, int numBytes = 0) override;


public:
	bool StartAccept(shared_ptr<ServerService> service);
	// 새 접속을 더 받지 않는다(CC3 정상 종료). 리슨 소켓을 닫으면 걸려 있던 AcceptEx가 실패로 끝나고, 다시 걸지 않는다.
	void Close();


private:
	void RegisterAccept(AcceptEvent* acceptEvent);
	void ProcessAccept(AcceptEvent* acceptEvent);
	int  IdGenerate() { return _clientId++; }

private:
	SOCKET _listenSocket;
	atomic<bool> _closing = false;
	atomic<int> _clientId = 1;
	
	shared_ptr<ServerService> _service;
	AcceptEvent*  _acceptOver;
};

