#include "Data/BotData.h"
#include "Data/BotPaths.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

using namespace std;

namespace
{
	unordered_map<int, BotData::Skill> GSkills;
	int GAuctionNpc = 0;
	int GShopNpc = 0;
	int GDropOwnerSec = 30;
	vector<BotData::Quest> GQuests;
	vector<BotData::Potion> GPotions;
	unordered_map<string, int> GZoneLevels;   // "<맵>/<구역>" → 몬스터 최고 레벨
	bool GLoaded = false;

	// 쉼표로 나눈 칸(따옴표 없는 단순 CSV — DataTable 규약)
	vector<string> SplitCsv(const string& line)
	{
		vector<string> out;
		string cell;
		stringstream ss(line);
		while (getline(ss, cell, ',')) out.push_back(cell);
		if (!line.empty() && line.back() == ',') out.emplace_back();
		return out;
	}

	// 머리 줄의 열 이름 → 위치. 첫 열(Name)은 id
	bool ReadTable(const string& path, vector<string>& header, vector<vector<string>>& rows)
	{
		ifstream f(path);
		if (!f.is_open()) return false;
		string line;
		if (!getline(f, line)) return false;
		if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);   // UTF-8 BOM
		if (!line.empty() && line.back() == '\r') line.pop_back();
		header = SplitCsv(line);
		while (getline(f, line))
		{
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (line.empty()) continue;
			rows.push_back(SplitCsv(line));
		}
		return true;
	}

	int Col(const vector<string>& header, const char* name)
	{
		for (size_t i = 0; i < header.size(); ++i)
			if (header[i] == name) return static_cast<int>(i);
		return -1;
	}

	int IntAt(const vector<string>& row, int col)
	{
		return (col >= 0 && col < static_cast<int>(row.size())) ? atoi(row[col].c_str()) : 0;
	}

	string StrAt(const vector<string>& row, int col)
	{
		return (col >= 0 && col < static_cast<int>(row.size())) ? row[col] : string();
	}

	void LoadQuests(const string& dir)
	{
		vector<string> header;
		vector<vector<string>> rows;
		if (!ReadTable(dir + "QuestTable.csv", header, rows)) return;
		const int cNpc = Col(header, "NpcId"), cKind = Col(header, "Kind"), cTarget = Col(header, "TargetId"), cCount = Col(header, "Count"), cLevel = Col(header, "RecommendLevel");
		for (const vector<string>& r : rows)
			GQuests.push_back({ IntAt(r, 0), IntAt(r, cNpc), StrAt(r, cKind) == "Kill", IntAt(r, cTarget), IntAt(r, cCount), IntAt(r, cLevel) });
	}

	void LoadPotions(const string& dir)
	{
		vector<string> header;
		vector<vector<string>> rows;
		unordered_map<int, int> prices;
		if (ReadTable(dir + "ShopTable.csv", header, rows))
			for (const vector<string>& r : rows) prices[IntAt(r, Col(header, "ItemId"))] = IntAt(r, Col(header, "BuyPrice"));
		header.clear(); rows.clear();
		if (!ReadTable(dir + "ItemTable.csv", header, rows)) return;
		const int cEffect = Col(header, "UseEffect"), cValue = Col(header, "UseValue"), cCool = Col(header, "UseCooldownMs");
		for (const vector<string>& r : rows)
		{
			const string effect = StrAt(r, cEffect);
			const auto price = prices.find(IntAt(r, 0));
			if ((effect != "HealHp" && effect != "HealMp") || price == prices.end()) continue;
			GPotions.push_back({ IntAt(r, 0), effect == "HealHp", IntAt(r, cValue), IntAt(r, cCool), price->second });
		}
	}

	void LoadZoneLevels(const string& dir)
	{
		vector<string> header;
		vector<vector<string>> rows;
		unordered_map<int, int> monsterLevels;
		if (ReadTable(dir + "MonsterTable.csv", header, rows))
			for (const vector<string>& r : rows) monsterLevels[IntAt(r, 0)] = IntAt(r, Col(header, "Level"));
		header.clear(); rows.clear();
		if (!ReadTable(dir + "SpawnTable.csv", header, rows)) return;
		const int cMap = Col(header, "MapName"), cZone = Col(header, "Zone"), cMonster = Col(header, "MonsterTemplateId");
		for (const vector<string>& r : rows)
		{
			int& level = GZoneLevels[StrAt(r, cMap) + "/" + StrAt(r, cZone)];
			level = max(level, monsterLevels[IntAt(r, cMonster)]);
		}
	}
}

bool BotData::Load(const string& dir)
{
	vector<string> dirs;
	if (!dir.empty()) dirs.push_back(dir + "/");
	else dirs = { BotPaths::ServerRoot() + "/../Common/DataTable/" };   // exe 기준(CC4d, D-320)

	for (const string& d : dirs)
	{
		vector<string> header;
		vector<vector<string>> rows;
		if (!ReadTable(d + "SkillTable.csv", header, rows)) continue;
		const int cSlot = Col(header, "Slot"), cAnim = Col(header, "AnimMs"), cCool = Col(header, "CooldownMs"), cLock = Col(header, "MoveLockMs");
		if (cSlot < 0 || cAnim < 0 || cCool < 0 || cLock < 0) { printf("[bot] SkillTable.csv columns missing (%s)\n", d.c_str()); return false; }
		for (const vector<string>& r : rows)
		{
			Skill s;
			s.slot = IntAt(r, cSlot); s.animMs = IntAt(r, cAnim); s.cooldownMs = IntAt(r, cCool); s.moveLockMs = IntAt(r, cLock);
			GSkills[IntAt(r, 0)] = s;
		}

		header.clear(); rows.clear();
		if (ReadTable(d + "NpcTable.csv", header, rows))
		{
			const int cAuction = Col(header, "Auction"), cShop = Col(header, "ShopId");
			for (const vector<string>& r : rows)
			{
				if (GAuctionNpc == 0 && IntAt(r, cAuction) == 1) GAuctionNpc = IntAt(r, 0);
				if (GShopNpc == 0 && IntAt(r, cShop) > 0) GShopNpc = IntAt(r, 0);
			}
		}
		header.clear(); rows.clear();
		if (ReadTable(d + "EconomyTable.csv", header, rows) && !rows.empty())
		{
			const int cOwner = Col(header, "DropOwnerSec");
			if (cOwner >= 0) GDropOwnerSec = IntAt(rows[0], cOwner);
		}
		LoadQuests(d);
		LoadPotions(d);
		LoadZoneLevels(d);
		GLoaded = true;
		printf("[bot] data tables loaded: skills %zu, auction npc %d, shop npc %d (%s)\n", GSkills.size(), GAuctionNpc, GShopNpc, d.c_str());
		return true;
	}
	printf("[bot] data tables not found (use --data-dir) — attacks use a fixed 700ms interval and no move lock\n");
	return false;
}

bool BotData::Loaded() { return GLoaded; }

const BotData::Skill* BotData::FindSkill(int skillId)
{
	auto it = GSkills.find(skillId);
	return it == GSkills.end() ? nullptr : &it->second;
}

int BotData::AuctionNpcTemplate() { return GAuctionNpc; }
int BotData::ShopNpcTemplate() { return GShopNpc; }
const vector<BotData::Quest>& BotData::Quests() { return GQuests; }
int BotData::QuestNpcTemplate() { return GQuests.empty() ? 0 : GQuests.front().npcId; }
const vector<BotData::Potion>& BotData::Potions() { return GPotions; }

const BotData::Potion* BotData::FindPotion(int itemId)
{
	for (const Potion& p : GPotions)
		if (p.itemId == itemId) return &p;
	return nullptr;
}

int BotData::ZoneMonsterLevel(const string& map, const string& zone)
{
	const auto it = GZoneLevels.find(map + "/" + zone);
	return it == GZoneLevels.end() ? 0 : it->second;
}

int BotData::DropOwnerSec() { return GDropOwnerSec; }
