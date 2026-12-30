#include "pch.h"
#include "Game/Object/MoveWatch.h"

const char* MoveOffenseName(MoveOffense kind)
{
	switch (kind)
	{
	case MoveOffense::Speed: return "speed";
	case MoveOffense::Lock: return "lock";
	case MoveOffense::Terrain: return "terrain";
	case MoveOffense::Invalid: return "invalid";
	}
	return "?";
}

MoveWatch::Report MoveWatch::Add(MoveOffense kind, long long nowMs, bool countScore, const Rule& rule)
{
	Report report;
	const int index = static_cast<int>(kind);
	++_counts[index];

	if (_lastMs != 0) _score = std::max(0.0, _score - (nowMs - _lastMs) * rule.decayPerSec / 1000.0);
	_lastMs = nowMs;
	if (_score < rule.suspectScore) _suspect = false;
	if (countScore) _score += rule.scores[index];
	if (!_suspect && _score >= rule.suspectScore) _suspect = report.becameSuspect = true;
	if (!_kickReported && _score >= rule.kickScore) _kickReported = report.reachedKick = true;

	if (nowMs - _logWindowMs >= 1000)
	{
		_logWindowMs = nowMs;
		_logsInWindow = 0;
	}
	if (_logsInWindow < rule.logsPerSec)
	{
		++_logsInWindow;
		report.writeLog = true;
		report.skippedLogs = std::exchange(_skippedLogs, 0);
	}
	else
		++_skippedLogs;
	return report;
}

std::string MoveWatch::Summary() const
{
	std::string text;
	for (int i = 0; i < MOVE_OFFENSE_KINDS; ++i)
		text += std::format("{}{} {}", i == 0 ? "" : ", ", MoveOffenseName(static_cast<MoveOffense>(i)), _counts[i]);
	return text;
}
