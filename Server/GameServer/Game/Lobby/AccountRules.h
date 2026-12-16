#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

// 계정 입력 규칙 (SV1, D-372). 길이 상한은 AccountTable(서버·UE 공용, DataManager::GetAccount)에서 받는다.
// 가입·로그인 핸들러가 DB 작업 전에 부른다. UE 로그인 화면(ULoginWidget)도 같은 규칙으로 먼저 거른다.
namespace AccountRules
{
	// ID: 영문·숫자·밑줄만, minLen~maxLen자. 캐릭터 이름이 ID와 같아서 이름 버퍼(WCHAR[20])에 들어가야 한다.
	bool IsValidLoginId(std::string_view id, int minLen, int maxLen);

	// 비밀번호: 출력 가능한 ASCII(공백 0x20 ~ 0x7E)만, minLen~maxLen자.
	bool IsValidPassword(std::string_view pw, int minLen, int maxLen);

	// 같은 계정을 가리키는 키. DB 정렬이 대소문자를 구분하지 않으므로(test1으로도 Test1에 로그인됨) 소문자로 맞춘다.
	std::string AccountKey(std::string_view id);
}

// 계정별 로그인 진행·실패 잠금 표 (SV1, D-372). AuthLobby가 로비 잡 안에서만 쓴다(락 없음). 시각은 밀리초로 받는다(시험에서 넣을 수 있게).
//  - 같은 계정의 비밀번호 확인은 한 번에 1건: 진행 중이면 새 요청은 Busy.
//  - 틀린 비밀번호가 failLimit번 연속이면 그때부터 lockMs 동안 Locked(그 번째 응답은 WRONG_PASSWORD 그대로).
//  - 맞으면 기록을 지운다. 없는 ID·서버 오류는 진행 표시만 푼다(없는 ID는 표에 남지 않아 표가 무한히 자라지 않음).
class LoginGuardTable
{
public:
	enum class BeginResult { Ok, Locked, Busy };
	enum class Outcome { Success, WrongPassword, Other };

	// 시도를 시작한다. Ok이면 attempt에 시도 번호를 넣는다(끝낼 때 같은 번호를 준다).
	BeginResult TryBegin(const std::string& key, uint64_t nowMs, uint64_t& attempt);

	// 시도를 끝낸다. 번호가 진행 중인 시도와 다르면(늦게 온 중복 결과) 아무것도 하지 않고 false.
	bool Finish(const std::string& key, uint64_t attempt, Outcome outcome, uint64_t nowMs, int failLimit, uint64_t lockMs);

	// 지금 잠겨 있는지(잠금 시작을 로그로 남길 때 쓴다).
	bool IsLocked(const std::string& key, uint64_t nowMs) const;

	size_t Size() const { return _entries.size(); }

private:
	struct Entry
	{
		int fails = 0;              // 연속으로 틀린 횟수
		uint64_t lockUntilMs = 0;   // 0 = 잠기지 않음
		uint64_t attempt = 0;       // 0 = 진행 중인 시도 없음
	};

	std::unordered_map<std::string, Entry> _entries;
	uint64_t _nextAttempt = 0;
};
