#pragma once
#include "CorePch.h"

class RecvBuffer
{
public:
	RecvBuffer() = default;
	RecvBuffer(int bufferSize);
	~RecvBuffer();
	
	// 버퍼가 가득 차면 WritePos()는 버퍼 끝(한 칸 뒤)을 가리킨다 — 그때 FreeSize()는 0이라 쓰지 않는다. 범위 검사에 걸리는 operator[] 대신 data()로 계산한다.
	BYTE* ReadPos() { return _buffer.data() + _readPos; }
	BYTE* WritePos() { return _buffer.data() + _writePos; }
	int DataSize() { return _writePos - _readPos; }
	int FreeSize() { return _bufferSize - _writePos; }

	bool OnRead(int numOfBytes);
	bool OnWrite(int numOfBytes);
	// 수신을 한 번 처리한 뒤 부른다: 아직 읽지 않은 데이터(잘려 온 패킷의 앞부분)를 버퍼 맨 앞으로 옮겨, 다음 수신이 그 바로 뒤에 이어지게 한다.
	// 부른 뒤에는 항상 읽기 위치가 0이고 FreeSize() == 버퍼 크기 - DataSize()이다.
	void CleanCheck();
	
private:
	int		_bufferSize;
	int		_readPos = 0;
	int		_writePos = 0;
	vector<BYTE>	 _buffer;
};