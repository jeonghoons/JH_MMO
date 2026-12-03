#pragma once
#include <concurrent_queue.h>

class SendBuffer
{
public:
	SendBuffer(int bufferSize);
	~SendBuffer();

	BYTE* Buffer() { return _buffer.data(); }
	int WritePos() { return _writePos; }

	void Commit(int len);

private:
	vector<BYTE> _buffer;
	int		_writePos = 0;
};

class SendBufferQueue
{
public:
	void Push(shared_ptr<SendBuffer> sendBuffer)
	{
		_queue.push(sendBuffer);
	}
	
	bool TryPop(shared_ptr<SendBuffer>& buffer)
	{
		return _queue.try_pop(buffer);
	}

	bool IsEmpty() { return _queue.empty(); }

private:
	concurrency::concurrent_queue<shared_ptr<SendBuffer>> _queue;
};

