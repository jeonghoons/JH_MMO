#pragma once
#include <algorithm>
#include <cstdint>

// 연결 하나의 플레이어 시각 — 클라이언트가 이동·조준·공격을 "보낸" 시각을 서버 시계(steady_clock ms)로 옮긴 값.
// 도착 시각으로 재면 네트워크가 막혔다 풀릴 때 몰려 온 정상 이동이 과속으로 보이고, 클라이언트 시각을 그대로 믿으면 시계를 빨리 돌려 속도를 올릴 수 있다.
// 그래서 클라이언트 시각은 두 패킷의 차이만 쓰고, 도착 간격보다 앞서면 maxEarlyMs까지, 밀리면 maxLateMs까지만 인정한다.
// 오래 보면 플레이어 시각은 서버 시각보다 maxEarlyMs 넘게 빨리 갈 수 없다. 뒤로 가지도 않는다.
// 이 연결의 수신 콜백에서만 부른다(락 없음).
class PlayerClock
{
public:
	struct Rule
	{
		double maxEarlyMs = 0;   // MovementTable.ServerMaxEarlyMs
		double maxLateMs = 0;    // MovementTable.ServerMaxLateMs
	};

	// 첫 시각을 맞춘다(접속 뒤 첫 핑). 이미 맞췄으면 아무것도 하지 않는다 — 핑은 다른 스레드가 보내 이동보다 먼저 닿을 수 있어 그 뒤로는 쓰지 않는다.
	void SyncFirst(uint64_t clientMs, long long arrivalMs)
	{
		if (_synced) return;
		_synced = true;
		_lastClientMs = clientMs;
		_lastArrivalMs = arrivalMs;
		_playerMs = static_cast<double>(arrivalMs);
	}

	// 시각이 실린 패킷 하나의 플레이어 시각을 돌려준다.
	long long Stamp(uint64_t clientMs, long long arrivalMs, const Rule& rule)
	{
		SyncFirst(clientMs, arrivalMs);
		const double arrivalGap = static_cast<double>(std::max(0LL, arrivalMs - _lastArrivalMs));
		_lastArrivalMs = std::max(_lastArrivalMs, arrivalMs);

		// 뒤로 간 시각은 0으로, 아무리 큰 값도 인정할 수 있는 최대치로 자른다(그 이상은 아래에서 어차피 잘리고, 자르지 않으면 수가 넘칠 수 있다).
		double clientGap = 0;
		if (clientMs > _lastClientMs)
		{
			clientGap = std::min(static_cast<double>(clientMs - _lastClientMs), arrivalGap + rule.maxLateMs + rule.maxEarlyMs);
			_lastClientMs = clientMs;
		}

		_lagMs += arrivalGap - clientGap;
		_playerMs += clientGap;
		// 두 시계의 빠르기 차이로 조금씩 쌓이는 밀림은 도착 간격의 0.1%씩 지운다(PC 시계의 오차는 이보다 작다).
		if (_lagMs > 0)
		{
			const double drift = std::min(_lagMs, arrivalGap * DRIFT_RATE);
			_lagMs -= drift;
			_playerMs += drift;
		}
		if (_lagMs < -rule.maxEarlyMs)
		{
			_playerMs -= -rule.maxEarlyMs - _lagMs;
			_lagMs = -rule.maxEarlyMs;
		}
		_lagMs = std::min(_lagMs, rule.maxLateMs);

		if (_lagMs >= LONG_DELAY_MS && !_inLongDelay) { _inLongDelay = true; ++_longDelays; }
		else if (_lagMs < LONG_DELAY_MS / 2) _inLongDelay = false;
		return static_cast<long long>(_playerMs);
	}

	// 도착 시각 - 밀림이 없었을 때의 플레이어 시각. 서버가 일으킨 일의 시각을 플레이어 시각으로 옮길 때 뺀다.
	// 그 일을 알고 난 뒤 보낸 패킷은 아무리 늦게 와도 옮긴 시각보다 이르지 않다. 지금 밀린 만큼까지 빼면, 그 전에 모아 둔 밀림을 부활·포털 뒤 새 자리에서 이동으로 쓸 수 있다.
	long long OffsetMs() const { return _lastArrivalMs - static_cast<long long>(_playerMs + _lagMs); }
	double LagMs() const { return _lagMs; }
	int LongDelays() const { return _longDelays; }   // 1초 넘게 밀린 횟수(500ms 아래로 내려온 뒤 다시 센다)

private:
	static constexpr double DRIFT_RATE = 0.001;
	static constexpr double LONG_DELAY_MS = 1000;

	bool _synced = false;
	uint64_t _lastClientMs = 0;      // 받은 클라이언트 시각의 최대값
	long long _lastArrivalMs = 0;
	double _playerMs = 0;
	double _lagMs = 0;               // 지금 밀린 정도(양수 = 도착이 늦음, 음수 = 앞섬)
	bool _inLongDelay = false;
	int _longDelays = 0;
};
