// 모험가 봇의 사냥터 — 레벨에 맞는 스폰을 골라 그 둘레에서만 싸우고, 몬스터가 없거나 오래 있었으면 다른 곳으로 옮긴다
#include "Bot/BotInternal.h"

namespace BotDetail
{
namespace
{
constexpr float ARRIVE_CM = 1500.f;                    // 이 안이면 사냥터에 도착한 것으로 본다(스폰 반경 12m 남짓)
constexpr float LEASH_CM = 4000.f;                     // 사냥터에서 이보다 먼 몬스터는 쫓지 않는다
constexpr long long EMPTY_LEAVE_US = 15 * 1000000LL;   // 이만큼 잡을 몬스터가 없으면 옮긴다
constexpr int STAY_MIN_SEC = 180, STAY_SPREAD_SEC = 240;
constexpr int LEVEL_REACH = 4;                         // 내 레벨보다 이만큼 높은 몬스터까지 잡는다
constexpr int LEVEL_BAND = 5;                          // 갈 수 있는 가장 높은 곳보다 이만큼 낮은 곳까지 섞는다

// 마을에서 나올 때는 갈 수 있는 곳 전체에서, 사냥터를 옮길 때(nearby)는 가까운 몇 곳에서 고른다
int PickSpot(const Bot& b, bool nearby)
{
	int best = 0;
	for (const int level : GMonsterSpawnLevels)
		if (level <= b.level + LEVEL_REACH) best = max(best, level);
	vector<pair<float, int>> spots;   // (거리 제곱, 스폰)
	for (int i = 0; i < static_cast<int>(GMonsterSpawnLevels.size()); ++i)
	{
		const int level = GMonsterSpawnLevels[i];
		if (level > b.level + LEVEL_REACH || level < best - LEVEL_BAND || i == b.huntSpot) continue;
		const float dx = GMonsterSpawns[i].first - b.x, dy = GMonsterSpawns[i].second - b.y;
		spots.push_back({ dx * dx + dy * dy, i });
	}
	if (spots.empty()) return -1;
	constexpr size_t NEARBY_SPOTS = 4;
	if (nearby && spots.size() > NEARBY_SPOTS)
	{
		partial_sort(spots.begin(), spots.begin() + NEARBY_SPOTS, spots.end());
		spots.resize(NEARBY_SPOTS);
	}
	return spots[rand() % spots.size()].second;
}

// 던전에서는 보이는 몬스터를 다 잡으면 다음 스폰 자리로 간다(우두머리는 앞 방에서 보이지 않는다)
void WalkDungeonSpawns(Bot& b)
{
	constexpr float SPAWN_REACHED_CM = 500.f;
	const int count = static_cast<int>(GDungeonSpawns.size());
	if (b.spawnTarget < 0 || b.spawnTarget >= count) return;   // 처음에는 이동 쪽이 가장 가까운 곳을 고른다
	const auto& spawn = GDungeonSpawns[b.spawnTarget];
	float x = 0.f, y = 0.f;
	if (IsNear(b, spawn.first, spawn.second, SPAWN_REACHED_CM) && NearestTarget(b, x, y) == 0)
		b.spawnTarget = (b.spawnTarget + 1) % count;
}

void SetSpot(Bot& b, int spot)
{
	b.huntSpot = spot;
	b.atHuntSpot = false;
	GBotHuntSpots[b.index].store(spot);
}
}

void LeaveHuntSpot(Bot& b)
{
	if (UsesHuntSpot(b)) SetSpot(b, -1);
}

void UpdateHuntSpot(Bot& b, long long now)
{
	if (b.profile == BotProfile::Dungeon && InDungeonRoom(b)) { WalkDungeonSpawns(b); return; }
	if (!UsesHuntSpot(b) || OnTownTrip(b) || b.portals.empty() || InTownRoom(b)) return;

	// 파티원은 묶음 첫 봇의 사냥터를 따라간다. 첫 봇이 아직 정하지 않았으면 스스로 고른다
	const int leader = PartyMateIndex(b, 0);
	if (b.profile == BotProfile::Party && leader >= 0 && leader != b.index)
	{
		const int spot = GBotHuntSpots[leader].load();
		if (spot >= 0 && spot != b.huntSpot) SetSpot(b, spot);
	}
	if (b.huntSpot < 0) SetSpot(b, PickSpot(b, false));
	if (b.huntSpot < 0) return;

	const auto& spot = GMonsterSpawns[b.huntSpot];
	if (!b.atHuntSpot)
	{
		if (!IsNear(b, spot.first, spot.second, ARRIVE_CM)) return;
		b.atHuntSpot = true;
		b.lastHuntTargetUs = now;
		b.huntSpotUntilUs = now + (STAY_MIN_SEC + rand() % STAY_SPREAD_SEC) * 1000000LL;
	}
	b.spawnTarget = b.huntSpot;   // 몬스터가 다시 나올 때까지 스폰 자리로 돌아가 기다린다
	if (now >= b.huntSpotUntilUs || now - b.lastHuntTargetUs > EMPTY_LEAVE_US)
		SetSpot(b, PickSpot(b, true));
}

int NearestTarget(const Bot& b, float& x, float& y)
{
	const bool leashed = UsesHuntSpot(b) && b.huntSpot >= 0;
	int target = 0;
	float best = FLT_MAX;
	for (const auto& [id, pos] : b.monsters)
	{
		if (b.deadMonsters.count(id)) continue;
		if (leashed)
		{
			const float sx = pos.first - GMonsterSpawns[b.huntSpot].first, sy = pos.second - GMonsterSpawns[b.huntSpot].second;
			if (sx * sx + sy * sy > LEASH_CM * LEASH_CM) continue;
		}
		const float dx = pos.first - b.x, dy = pos.second - b.y;
		const float d = dx * dx + dy * dy;
		if (d < best) { best = d; target = id; x = pos.first; y = pos.second; }
	}
	return target;
}
}
