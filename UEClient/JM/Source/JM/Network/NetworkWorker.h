#pragma once
#include "CoreMinimal.h"
#include <atomic>

class FSocket;
class FNetworkSession;
class FSendBuffer;

class JM_API FRecvWorker : public FRunnable
{
public:
	FRecvWorker(FSocket* Socket, TSharedPtr<FNetworkSession> Session);
	~FRecvWorker();

	virtual bool Init() override;
	virtual uint32 Run() override;
	virtual void Stop() override { bRunning = false; }
	virtual void Exit() override;

	// 종료를 요청하고 스레드가 끝날 때까지 기다린다. 소켓을 해제하기 전에 호출해야 한다.
	void Destroy();

private:
	bool ReceivePacket(TArray<uint8>& OutPacket);
	bool ReceiveDesiredBytes(uint8* Results, int32 Size);
	void NotifyConnectionLost();

protected:
	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bRunning{ true };
	FSocket* Socket;
	TWeakPtr<FNetworkSession> Session;
};

class JM_API FSendWorker : public FRunnable
{
public:
	FSendWorker(FSocket* Socket, TSharedPtr<FNetworkSession> Session);
	~FSendWorker();

	virtual bool Init() override;
	virtual uint32 Run() override;
	virtual void Stop() override { bRunning = false; }
	virtual void Exit() override;

	bool SendPacket(TSharedPtr<FSendBuffer> sendBuffer);

	// 종료를 요청하고 스레드가 끝날 때까지 기다린다. 소켓을 해제하기 전에 호출해야 한다.
	void Destroy();

private:
	bool SendDesiredBytes(uint8* buffer, int32 size);
	void NotifyConnectionLost();

protected:
	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bRunning{ true };
	FSocket* Socket;
	TWeakPtr<FNetworkSession> Session;
	// 하트비트 간격(초, FNetworkSession에서 받음). 0 이하면 보내지 않는다
	float HeartbeatIntervalSec = 0.f;
};
