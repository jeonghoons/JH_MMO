#pragma once
#include <algorithm>

// 연결 하나가 보내는 패킷 수의 상한(토큰 버킷). 초당 packetsPerSec개씩 채워지고 최대 burst개까지 모인다.
// burst는 네트워크가 막힌 동안(최대 IdleTimeoutSec) 쌓였다가 한꺼번에 오는 정상 패킷을 받아 줄 만큼 크게 둔다 —
// 막혔던 사람은 위치만 보정돼야지 끊기면 안 된다. 이 연결의 수신 콜백에서만 부른다(락 없음).
class RecvLimiter
{
public:
	// 패킷 하나를 받았다. 상한을 넘었으면 false. packetsPerSec 0 = 끔
	bool OnPacket(long long nowMs, int packetsPerSec, int burst)
	{
		if (_received++ == 0)
		{
			_firstMs = _lastMs = nowMs;
			_tokens = burst;
		}
		if (packetsPerSec <= 0) return true;
		_tokens = std::min<double>(burst, _tokens + (nowMs - _lastMs) * packetsPerSec / 1000.0);
		_lastMs = nowMs;
		if (_tokens < 1.0) return false;
		_tokens -= 1.0;
		return true;
	}

	long long Received() const { return _received; }
	long long ElapsedMs() const { return _lastMs - _firstMs; }

private:
	double _tokens = 0;
	long long _firstMs = 0;
	long long _lastMs = 0;
	long long _received = 0;
};
