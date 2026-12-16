#include "CorePch.h"
#include "Network/RecvBuffer.h"

RecvBuffer::RecvBuffer(int bufferSize) : _bufferSize(bufferSize)
{
	_buffer.resize(_bufferSize);
}

RecvBuffer::~RecvBuffer()
{
	_buffer.clear();
}

bool RecvBuffer::OnRead(int numOfBytes)
{
	if (numOfBytes > DataSize())
		return false;

	_readPos += numOfBytes;

	return true;
}

bool RecvBuffer::OnWrite(int numOfBytes)
{
	if (numOfBytes > FreeSize())
		return false;

	_writePos += numOfBytes;

	return true;
}

void RecvBuffer::CleanCheck()
{
	// 남은 길이를 위치를 바꾸기 전에 구한다(읽기 위치를 먼저 0으로 하면 이미 처리한 바이트까지 남은 데이터로 세어진다 — SV10).
	// 옮길 구간이 겹칠 수 있어 memmove를 쓴다.
	const int dataSize = DataSize();
	if (dataSize > 0 && _readPos > 0)
		::memmove(_buffer.data(), _buffer.data() + _readPos, dataSize);

	_readPos = 0;
	_writePos = dataSize;
}


