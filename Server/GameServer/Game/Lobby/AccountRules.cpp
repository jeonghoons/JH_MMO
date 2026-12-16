#include "pch.h"
#include "Game/Lobby/AccountRules.h"

namespace AccountRules
{
	bool IsValidLoginId(std::string_view id, int minLen, int maxLen)
	{
		if (static_cast<int>(id.size()) < minLen || static_cast<int>(id.size()) > maxLen) return false;
		for (const char c : id)
		{
			const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
			if (!ok) return false;
		}
		return true;
	}

	bool IsValidPassword(std::string_view pw, int minLen, int maxLen)
	{
		if (static_cast<int>(pw.size()) < minLen || static_cast<int>(pw.size()) > maxLen) return false;
		for (const char c : pw)
		{
			const unsigned char u = static_cast<unsigned char>(c);
			if (u < 0x20 || u > 0x7E) return false;
		}
		return true;
	}

	std::string AccountKey(std::string_view id)
	{
		std::string key(id);
		for (char& c : key)
		{
			if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		}
		return key;
	}
}

LoginGuardTable::BeginResult LoginGuardTable::TryBegin(const std::string& key, uint64_t nowMs, uint64_t& attempt)
{
	Entry& e = _entries[key];
	if (e.lockUntilMs != 0)
	{
		if (nowMs < e.lockUntilMs) return BeginResult::Locked;
		e.lockUntilMs = 0;   // 잠금이 끝났다: 다시 처음부터 센다
		e.fails = 0;
	}
	if (e.attempt != 0) return BeginResult::Busy;

	e.attempt = ++_nextAttempt;
	attempt = e.attempt;
	return BeginResult::Ok;
}

bool LoginGuardTable::IsLocked(const std::string& key, uint64_t nowMs) const
{
	const auto it = _entries.find(key);
	return it != _entries.end() && it->second.lockUntilMs != 0 && nowMs < it->second.lockUntilMs;
}

bool LoginGuardTable::Finish(const std::string& key, uint64_t attempt, Outcome outcome, uint64_t nowMs, int failLimit, uint64_t lockMs)
{
	const auto it = _entries.find(key);
	if (it == _entries.end() || attempt == 0 || it->second.attempt != attempt) return false;

	Entry& e = it->second;
	e.attempt = 0;
	switch (outcome)
	{
	case Outcome::Success:
		_entries.erase(it);
		return true;
	case Outcome::WrongPassword:
		if (++e.fails >= failLimit)
			e.lockUntilMs = nowMs + lockMs;
		return true;
	case Outcome::Other:
		if (e.fails == 0 && e.lockUntilMs == 0)
			_entries.erase(it);
		return true;
	}
	return true;
}
