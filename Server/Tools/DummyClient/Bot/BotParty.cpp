// 파티 묶음 — 함께 파티를 맺을 봇을 고른다
#include "Bot/BotInternal.h"

namespace BotDetail
{
// Party·Dungeon 봇은 같은 프로필끼리, 그 밖은 --party-size를 줬을 때 전체 봇 번호순으로 묶는다
static bool GroupsByProfile(const Bot& b) { return b.profile == BotProfile::Party || b.profile == BotProfile::Dungeon; }

int PartySizeOf(const Bot& b)
{
	constexpr int DEFAULT_PARTY = 4;   // EconomyTable.PartyMaxMembers
	if (GroupsByProfile(b)) return GConfig.partySize > 1 ? GConfig.partySize : DEFAULT_PARTY;
	return GConfig.partySize;
}

int PartyMateIndex(const Bot& b, int seat)
{
	const int size = PartySizeOf(b);
	if (size <= 1 || seat < 0 || seat >= size) return -1;
	if (GroupsByProfile(b))
	{
		const vector<int>& members = GProfileMembers[static_cast<int>(b.profile)];
		const int ordinal = GProfileOrdinals[b.index];
		const size_t at = static_cast<size_t>(ordinal - ordinal % size + seat);
		return at < members.size() ? members[at] : -1;
	}
	const int index = b.index - b.index % size + seat;
	return index < GConfig.bots ? index : -1;
}

bool IsMyShareOfDrop(const Bot& b, int dropId)
{
	if (!GroupsByProfile(b) || b.partyMembers.size() < 2) return true;
	// 파티원 번호 순서로 내 자리를 정하고 드랍 번호를 나눈 나머지로 맡는다
	int seat = 0;
	for (const int member : b.partyMembers) seat += member < b.objectId;
	return dropId % static_cast<int>(b.partyMembers.size()) == seat;
}
}
