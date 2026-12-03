#include "SendBuffer.h"

FSendBuffer::FSendBuffer(int32 bufferSize)
{
	_buffer.SetNum(bufferSize);
}

FSendBuffer::~FSendBuffer()
{

}

void FSendBuffer::Commit(uint32 writeSize)
{
	_writePos = writeSize;
}