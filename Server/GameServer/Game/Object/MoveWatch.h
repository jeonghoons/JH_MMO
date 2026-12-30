#pragma once
#include <array>
#include <string>

// 서버가 거부한 이동의 종류
enum class MoveOffense
{
	Speed,     // 이동 예산보다 멀리 감
	Lock,      // 이동 잠금(시전) 중에 움직임
	Terrain,   // 내비메시로 갈 수 없는 곳
	Invalid,   // NaN·Inf — 정상 클라이언트는 보낼 수 없다
};
constexpr int MOVE_OFFENSE_KINDS = 4;
const char* MoveOffenseName(MoveOffense kind);

// 플레이어 한 명의 이동 의심 점수. 거부될 때마다 종류별 점수를 더하고 시간이 지나면 내린다.
// Room을 옮겨도 이어지고 재접속하면 0부터 시작한다. 소유 Room 잡 안에서만 부른다.
class MoveWatch
{
public:
	struct Rule
	{
		std::array<int, MOVE_OFFENSE_KINDS> scores{};   // MoveOffense 순서
		int decayPerSec = 0;
		int suspectScore = 0;
		int kickScore = 0;
		int logsPerSec = 0;   // 한 사람이 1초에 남길 수 있는 로그 줄 수
	};
	struct Report
	{
		bool writeLog = false;
		int skippedLogs = 0;      // 지난번 로그 뒤로 줄 수 제한 때문에 남기지 않은 수
		bool becameSuspect = false;
		bool reachedKick = false; // 접속마다 한 번만 true
	};

	// countScore false = 서버가 밀리는 중이라 기록만 하고 점수는 올리지 않는다
	Report Add(MoveOffense kind, long long nowMs, bool countScore, const Rule& rule);

	double Score() const { return _score; }
	std::string Summary() const;   // "speed 12, lock 0, terrain 3, invalid 0" — 추방 기록에 남긴다

private:
	double _score = 0;
	long long _lastMs = 0;
	bool _suspect = false;
	bool _kickReported = false;
	std::array<int, MOVE_OFFENSE_KINDS> _counts{};
	long long _logWindowMs = 0;
	int _logsInWindow = 0;
	int _skippedLogs = 0;
};
