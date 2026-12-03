#include "CorePch.h"
#include "Network/IocpEvent.h"

IocpEvent::IocpEvent(EventType type) : eventType(type)
{
	Init();
}

IocpEvent::IocpEvent(EventType type, shared_ptr<IocpObject> owner) : eventType(type), owner(owner)
{
	Init();
}

void IocpEvent::Init()
{
	OVERLAPPED::Internal = 0;
	OVERLAPPED::InternalHigh = 0;
	OVERLAPPED::Offset = 0;
	OVERLAPPED::OffsetHigh = 0;
	OVERLAPPED::hEvent = nullptr;
}
