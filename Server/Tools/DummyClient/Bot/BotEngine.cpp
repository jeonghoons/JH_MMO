// 봇 엔진 바깥 API(Bot/BotEngine.h): 설정 파싱·시작/종료·표본·스냅숏 + 공유 상태 정의. 행동·송수신은 BotWorker·Network·Packet(CC4b에서 나눔).
#include "Bot/BotInternal.h"

#pragma comment(lib, "ws2_32.lib")
// protobuf lib은 Server/Directory.Build.targets가 링크한다(vcpkg, CC4e·D-321)

using namespace std;
using namespace BotDetail;
using BotEngine::NowUs;

BotConfig GConfig;
BotCounters GStat;
vector<pair<float, float>> GMonsterSpawns;
vector<int> GMonsterSpawnLevels;
vector<pair<float, float>> GDungeonSpawns;
vector<TownZone> GTownZones;

namespace BotDetail
{
atomic<bool> GRunning{ true };
vector<BotProfile> GBotProfiles;   // 봇 번호 → 프로필(Start에서 --mix 비율로 정함)
// 경매 NPC 위치(맵 로직 JSON의 Npc 마커 중 NpcTable.Auction=1) — Auction 봇이 걸어가는 곳. 못 찾으면 has = false
bool GAuctionNpcKnown = false;
float GAuctionNpcX = 0.f, GAuctionNpcY = 0.f;
// 거래 봇의 오브젝트 id(로그인 때 넣음). 거래 봇이 시야 안 플레이어 중 상대를 고르는 데 쓴다(워커 스레드 사이 공유)
mutex GTradeIdsLock;
unordered_set<int> GTradeObjectIds;

const char* const PROFILE_NAMES[static_cast<int>(BotProfile::Count)] = { "idle", "move", "turn", "chat", "hunt", "loot", "trade", "auction", "solo", "party", "dungeon", "town", "shop" };
static const char* const ITEM_ACT_NAMES[BotCounters::ITEM_ACTS] = { "none", "pickup", "drop", "potion", "buy", "sell", "slotMove", "equip", "quest" };
vector<int> GProfileOrdinals;
vector<int> GProfileMembers[static_cast<int>(BotProfile::Count)];
NpcSpot GShopSpot, GQuestSpot;
atomic<bool> GShuttingDown{ false };
atomic<int> GAllowed{ 0 };   // 램프업으로 지금까지 접속이 허용된 봇 수
long long GStartUs = 0;
vector<thread> GWorkers;


vector<unique_ptr<SampleBuffer>> GSamples;

vector<unique_ptr<SnapshotBuffer>> GSnapshots;



// 봇 번호 → 오브젝트 id(로그인 응답으로 받은 값, 0 = 아직 모름). 파티 초대 대상을 찾는 데 쓴다(워커 스레드 사이 공유).
unique_ptr<atomic<int>[]> GBotObjectIds;
unique_ptr<atomic<int>[]> GBotHuntSpots;
}

const char* BotEngine::ProfileName(BotProfile p)
{
	const int i = static_cast<int>(p);
	return (i >= 0 && i < static_cast<int>(BotProfile::Count)) ? PROFILE_NAMES[i] : "?";
}

const char* BotEngine::ItemActName(BotItemAct act)
{
	return ITEM_ACT_NAMES[static_cast<int>(act)];
}

long long BotEngine::NowUs()
{
	return chrono::duration_cast<chrono::microseconds>(Clock::now().time_since_epoch()).count();
}

uint32_t BotEngine::Percentile(const vector<uint32_t>& sorted, double p)
{
	if (sorted.empty()) return 0;
	size_t idx = static_cast<size_t>(p * (sorted.size() - 1) + 0.5);
	return sorted[min(idx, sorted.size() - 1)];
}

// ---------------------------------------------------------------- 시작/종료
void BotEngine::Usage(const char* program)
{
	printf("%s --bots N --ramp-rate R --duration S [--host H] [--port P] [--threads T]\n"
		"         [--move-interval ms] [--ping-interval ms] [--profile idle|move|turn|chat|hunt|loot|trade|auction|solo|party|dungeon|town|shop] [--mix idle=25,move=15,...] [--body male|female] [--chaos] [--equip-interval ms] [--give-gear] [--give-interval ms] [--slot-interval ms] [--shop-interval ms] [--portal-interval ms] [--party-size N] [--party-churn-sec S] [--dungeon] [--dungeon-stay-sec S] [--dungeon-map logic.json] [--aim] [--map logic.json] [--nav-dir dir] [--town-wander] [--out file.csv] [--server-proc name.exe]\n"
		"         [--zone x,y,r]   (hotspot: bots walk to (x,y) and stay within radius r cm)\n"
		"         [--login dummy|account] [--account-start N] [--login-retries N] [--login-timeout ms] [--data-dir dir] [--chat-interval ms] [--trade-interval ms] [--auction-interval ms] [--trip-interval-sec S] [--desk-interval ms]\n"
		"         (account = bot_<index+start>/1234 normal login, accounts made by Server/Tests/Load/make_bot_accounts.py)\n"
		"         [--view]   (window: top-down view of bots/monsters for demos; default = headless load run with CSV --out)\n",
		program);
}

static int ProfileFromName(const string& name)
{
	for (int k = 0; k < static_cast<int>(BotProfile::Count); ++k)
		if (name == PROFILE_NAMES[k]) return k;
	return -1;
}

// --mix "idle=25,move=15,..." → GConfig.mix(합 100). 잘못되면 false
static bool ParseMix(const string& text)
{
	int mix[static_cast<int>(BotProfile::Count)] = {};
	int sum = 0;
	size_t pos = 0;
	while (pos < text.size())
	{
		size_t comma = text.find(',', pos);
		if (comma == string::npos) comma = text.size();
		const string item = text.substr(pos, comma - pos);
		const size_t eq = item.find('=');
		if (eq == string::npos) return false;
		const int k = ProfileFromName(item.substr(0, eq));
		const int pct = atoi(item.substr(eq + 1).c_str());
		if (k < 0 || pct < 0 || pct > 100) return false;
		mix[k] += pct;
		sum += pct;
		pos = comma + 1;
	}
	if (sum != 100) return false;
	memcpy(GConfig.mix, mix, sizeof(mix));
	GConfig.mixText = text;
	return true;
}

bool BotEngine::ParseArgs(int argc, char** argv)
{
	for (int i = 1; i < argc; ++i)
	{
		string a = argv[i];
		auto next = [&](const char* what) -> const char* {
			if (i + 1 >= argc) { printf("missing value for %s\n", what); return nullptr; }
			return argv[++i];
		};
		const char* v = nullptr;
		if (a == "--help" || a == "-h") { Usage(argv[0]); return false; }
		else if (a == "--host") { if (!(v = next("--host"))) return false; GConfig.host = v; }
		else if (a == "--port") { if (!(v = next("--port"))) return false; GConfig.port = atoi(v); }
		else if (a == "--bots") { if (!(v = next("--bots"))) return false; GConfig.bots = atoi(v); }
		else if (a == "--ramp-rate") { if (!(v = next("--ramp-rate"))) return false; GConfig.rampRate = atoi(v); }
		else if (a == "--duration") { if (!(v = next("--duration"))) return false; GConfig.durationSec = atoi(v); }
		else if (a == "--threads") { if (!(v = next("--threads"))) return false; GConfig.threads = atoi(v); }
		else if (a == "--move-interval") { if (!(v = next("--move-interval"))) return false; GConfig.moveIntervalMs = atoi(v); }
		else if (a == "--ping-interval") { if (!(v = next("--ping-interval"))) return false; GConfig.pingIntervalMs = atoi(v); }
		else if (a == "--profile")
		{
			if (!(v = next("--profile"))) return false;
			const int k = ProfileFromName(v);
			if (k < 0) { printf("unknown profile: %s\n", v); return false; }
			memset(GConfig.mix, 0, sizeof(GConfig.mix));
			GConfig.mix[k] = 100;
			GConfig.mixText = v;
		}
		else if (a == "--mix") { if (!(v = next("--mix"))) return false; if (!ParseMix(v)) { printf("--mix must be profile=pct,... summing to 100 (profiles: idle move turn chat hunt loot trade auction solo party dungeon town shop)\n"); return false; } }
		else if (a == "--login")
		{
			if (!(v = next("--login"))) return false;
			if (string(v) == "account") GConfig.accountLogin = true;
			else if (string(v) == "dummy") GConfig.accountLogin = false;
			else { printf("--login must be dummy or account\n"); return false; }
		}
		else if (a == "--account-start") { if (!(v = next("--account-start"))) return false; GConfig.accountStart = atoi(v); }
		else if (a == "--login-retries") { if (!(v = next("--login-retries"))) return false; GConfig.loginRetries = atoi(v); }
		else if (a == "--login-timeout") { if (!(v = next("--login-timeout"))) return false; GConfig.loginTimeoutMs = max(1000, atoi(v)); }
		else if (a == "--data-dir") { if (!(v = next("--data-dir"))) return false; GConfig.dataDir = v; }
		else if (a == "--chat-interval") { if (!(v = next("--chat-interval"))) return false; GConfig.chatIntervalMs = max(600, atoi(v)); }
		else if (a == "--trade-interval") { if (!(v = next("--trade-interval"))) return false; GConfig.tradeIntervalMs = max(1000, atoi(v)); }
		else if (a == "--trip-interval-sec") { if (!(v = next("--trip-interval-sec"))) return false; GConfig.tripIntervalSec = max(10, atoi(v)); }
		else if (a == "--desk-interval") { if (!(v = next("--desk-interval"))) return false; GConfig.deskIntervalMs = max(500, atoi(v)); }
		else if (a == "--auction-interval") { if (!(v = next("--auction-interval"))) return false; GConfig.auctionIntervalMs = max(1200, atoi(v)); }
		else if (a == "--body") { if (!(v = next("--body"))) return false; GConfig.body = v; if (GConfig.body != "male" && GConfig.body != "female") { printf("--body must be male or female\n"); return false; } }
		else if (a == "--chaos") { GConfig.chaos = true; }
		else if (a == "--turn-send") { GConfig.turnSend = true; }
		else if (a == "--turn-interval") { if (!(v = next("--turn-interval"))) return false; GConfig.turnIntervalMs = max(200, atoi(v)); }
		else if (a == "--aim") GConfig.aim = true;
		else if (a == "--equip-interval") { if (!(v = next("--equip-interval"))) return false; GConfig.equipIntervalMs = atoi(v); }
		else if (a == "--give-gear") GConfig.giveGear = true;
		else if (a == "--slot-interval") { if (!(v = next("--slot-interval"))) return false; GConfig.slotIntervalMs = atoi(v); }
		else if (a == "--shop-interval") { if (!(v = next("--shop-interval"))) return false; GConfig.shopIntervalMs = atoi(v); }
		else if (a == "--portal-interval") { if (!(v = next("--portal-interval"))) return false; GConfig.portalIntervalMs = atoi(v); }
		else if (a == "--dungeon") GConfig.dungeon = true;
		else if (a == "--dungeon-stay-sec") { if (!(v = next("--dungeon-stay-sec"))) return false; GConfig.dungeonStaySec = atoi(v); }
		else if (a == "--dungeon-map") { if (!(v = next("--dungeon-map"))) return false; GConfig.dungeonMapLogic = v; }
		else if (a == "--party-size") { if (!(v = next("--party-size"))) return false; GConfig.partySize = atoi(v); }
		else if (a == "--party-churn-sec") { if (!(v = next("--party-churn-sec"))) return false; GConfig.partyChurnSec = atoi(v); }
		else if (a == "--give-interval") { if (!(v = next("--give-interval"))) return false; GConfig.giveIntervalMs = atoi(v); }
		else if (a == "--nav-dir") { if (!(v = next("--nav-dir"))) return false; GConfig.navDir = v; }
		else if (a == "--town-wander") GConfig.townWander = true;
		else if (a == "--map") { if (!(v = next("--map"))) return false; GConfig.mapLogic = v; }
		else if (a == "--out") { if (!(v = next("--out"))) return false; GConfig.outFile = v; }
		else if (a == "--server-proc") { if (!(v = next("--server-proc"))) return false; GConfig.serverProc = v; }
		else if (a == "--zone")
		{
			if (!(v = next("--zone"))) return false;
			if (sscanf_s(v, "%f,%f,%f", &GConfig.zoneX, &GConfig.zoneY, &GConfig.zoneR) != 3 || GConfig.zoneR <= 0.f)
			{
				printf("--zone must be x,y,r (cm, r > 0)\n");
				return false;
			}
			GConfig.zone = true;
		}
		else { printf("unknown option: %s\n", a.c_str()); Usage(argv[0]); return false; }
	}
	if (GConfig.bots < 1 || GConfig.rampRate < 1 || GConfig.durationSec < 1 || GConfig.threads < 1 ||
		GConfig.moveIntervalMs < 1 || GConfig.pingIntervalMs < 1)
	{
		printf("invalid option value\n");
		return false;
	}
	if (GConfig.threads > GConfig.bots) GConfig.threads = GConfig.bots;
	// 이 실행에 있는 프로필(시작·요약 출력과 맵 로드 판단용). 봇마다의 행동은 Bot::profile
	const int* m = GConfig.mix;
	GConfig.hunt = m[static_cast<int>(BotProfile::Hunt)] > 0 || m[static_cast<int>(BotProfile::Loot)] > 0
		|| m[static_cast<int>(BotProfile::Solo)] > 0 || m[static_cast<int>(BotProfile::Party)] > 0 || m[static_cast<int>(BotProfile::Dungeon)] > 0;
	GConfig.turn = m[static_cast<int>(BotProfile::Turn)] > 0;
	GConfig.move = m[static_cast<int>(BotProfile::Idle)] < 100;
	return true;
}

static void KeepNpcSpot(NpcSpot& spot, const nlohmann::json& marker, int npcTemplate)
{
	if (spot.known || npcTemplate == 0 || marker.value("npcTemplateId", 0) != npcTemplate) return;
	spot = { true, marker.at("position").at("x").get<float>(), marker.at("position").at("y").get<float>() };
}

// 맵 로직 JSON에서 몬스터 스폰 위치를 읽는다.
static void LoadMonsterSpawns()
{
	// --map이 없으면 exe 기준 <Server 루트>/Data/Map/Continent01/Continent01_Logic.json(CC4d, D-320)
	string path = GConfig.mapLogic;
	if (path.empty())
	{
		const string cand = BotPaths::ServerRoot() + "/Data/Map/Continent01/Continent01_Logic.json";
		ifstream probe(cand);
		if (probe.is_open()) path = cand;
	}

	ifstream file(path);
	if (!path.empty() && file.is_open())
	{
		try
		{
			nlohmann::json root;
			file >> root;
			for (const auto& marker : root.at("markers"))
			{
				const string type = marker.at("type").get<string>();
				if (type == "Npc")
				{
					KeepNpcSpot(GShopSpot, marker, BotData::ShopNpcTemplate());
					KeepNpcSpot(GQuestSpot, marker, BotData::QuestNpcTemplate());
				}
				if (type == "MonsterSpawn")
				{
					GMonsterSpawns.push_back({ marker.at("position").at("x").get<float>(), marker.at("position").at("y").get<float>() });
					GMonsterSpawnLevels.push_back(BotData::ZoneMonsterLevel(filesystem::path(path).parent_path().filename().string(), marker.value("zoneName", string())));
				}
				else if (type == "SafeZone" && marker.value("area", string()) == "town")
					GTownZones.push_back({ marker.at("position").at("x").get<float>(), marker.at("position").at("y").get<float>(), marker.value("radius", 0.f) });
				else if (type == "Npc" && BotData::AuctionNpcTemplate() != 0 && marker.value("npcTemplateId", 0) == BotData::AuctionNpcTemplate() && !GAuctionNpcKnown)
				{
					GAuctionNpcKnown = true;
					GAuctionNpcX = marker.at("position").at("x").get<float>();
					GAuctionNpcY = marker.at("position").at("y").get<float>();
				}
			}
			if (GAuctionNpcKnown) printf("[bot] auction npc marker: (%.0f, %.0f)\n", GAuctionNpcX, GAuctionNpcY);
			printf("[bot] monster spawns loaded: %zu, town zones: %zu (%s)\n", GMonsterSpawns.size(), GTownZones.size(), path.c_str());
		}
		catch (const exception& e) { printf("[bot] map json error: %s\n", e.what()); }
	}
	else printf("[bot] map logic json not found; hunt bots will wander randomly (use --map <path>)\n");

	// 던전 레벨의 스폰(--dungeon-map). Dungeon 봇이 있으면 안 줘도 기본 던전을 읽는다
	if (GConfig.dungeonMapLogic.empty() && GConfig.mix[static_cast<int>(BotProfile::Dungeon)] > 0)
		GConfig.dungeonMapLogic = BotPaths::ServerRoot() + "/Data/Map/Continent01_Dungeon/Continent01_Dungeon_Logic.json";
	if (!GConfig.dungeonMapLogic.empty())
	{
		ifstream dungeonFile(GConfig.dungeonMapLogic);
		if (dungeonFile.is_open())
		{
			try
			{
				nlohmann::json root;
				dungeonFile >> root;
				for (const auto& marker : root.at("markers"))
					if (marker.at("type").get<string>() == "MonsterSpawn")
						GDungeonSpawns.push_back({ marker.at("position").at("x").get<float>(), marker.at("position").at("y").get<float>() });
				printf("[bot] dungeon spawns loaded: %zu (%s)\n", GDungeonSpawns.size(), GConfig.dungeonMapLogic.c_str());
			}
			catch (const exception& e) { printf("[bot] dungeon map json error: %s\n", e.what()); }
		}
		else printf("[bot] dungeon map logic json not found: %s\n", GConfig.dungeonMapLogic.c_str());
	}
}

void BotEngine::Start()
{
	WSADATA wsa;
	WSAStartup(MAKEWORD(2, 2), &wsa);
	srand(static_cast<unsigned>(time(nullptr)));

	BotData::Load(GConfig.dataDir);
	const bool townProfiles = GConfig.mix[static_cast<int>(BotProfile::Trade)] > 0 || GConfig.mix[static_cast<int>(BotProfile::Auction)] > 0
		|| GConfig.mix[static_cast<int>(BotProfile::Town)] > 0 || GConfig.mix[static_cast<int>(BotProfile::Shop)] > 0;
	if (GConfig.hunt || GConfig.trackWorld || GConfig.townWander || townProfiles)
		LoadMonsterSpawns();

	// 봇 번호 → 프로필(A5.2, D-298): 번호 순서대로 비율에 가장 모자란 프로필을 준다(어느 시점에 세어도 비율이 맞고, 램프 중에도 고르게 섞임)
	GBotProfiles.assign(max(1, GConfig.bots), BotProfile::Move);
	GProfileOrdinals.assign(max(1, GConfig.bots), 0);
	{
		int given[static_cast<int>(BotProfile::Count)] = {};
		for (int i = 0; i < GConfig.bots; ++i)
		{
			int pick = -1;
			double bestLack = -1e18;
			for (int k = 0; k < static_cast<int>(BotProfile::Count); ++k)
			{
				if (GConfig.mix[k] <= 0) continue;
				const double lack = (i + 1) * GConfig.mix[k] / 100.0 - given[k];
				if (lack > bestLack) { bestLack = lack; pick = k; }
			}
			if (pick < 0) pick = static_cast<int>(BotProfile::Move);
			GProfileOrdinals[i] = given[pick]++;
			GProfileMembers[pick].push_back(i);
			GBotProfiles[i] = static_cast<BotProfile>(pick);
			GStat.profileBots[pick].fetch_add(1);
		}
	}
	BotNav::SetDir(GConfig.navDir);

	GBotObjectIds = make_unique<atomic<int>[]>(max(1, GConfig.bots));
	for (int i = 0; i < GConfig.bots; ++i) GBotObjectIds[i].store(0);
	GBotHuntSpots = make_unique<atomic<int>[]>(max(1, GConfig.bots));
	for (int i = 0; i < GConfig.bots; ++i) GBotHuntSpots[i].store(-1);
	for (int i = 0; i < GConfig.threads; ++i) GSamples.push_back(make_unique<SampleBuffer>());
	for (int i = 0; i < GConfig.threads; ++i) GSnapshots.push_back(make_unique<SnapshotBuffer>());

	GStartUs = NowUs();
	GRunning.store(true);
	for (int i = 0; i < GConfig.threads; ++i)
		GWorkers.emplace_back(WorkerMain, i, GConfig.threads);
}

double BotEngine::ElapsedSec()
{
	return (NowUs() - GStartUs) / 1e6;
}

void BotEngine::UpdateRamp()
{
	GAllowed.store(static_cast<int>(min<double>(GConfig.bots, ElapsedSec() * GConfig.rampRate)) + 1);
}

void BotEngine::TakeSamples(vector<uint32_t>& pingUs, vector<uint32_t>& loginUs)
{
	for (auto& sb : GSamples)
	{
		lock_guard<mutex> lock(sb->m);
		pingUs.insert(pingUs.end(), sb->pingUs.begin(), sb->pingUs.end());
		loginUs.insert(loginUs.end(), sb->loginUs.begin(), sb->loginUs.end());
		sb->pingUs.clear(); sb->loginUs.clear();
	}
}

void BotEngine::TakeEnterSamples(vector<uint32_t>& enterUs)
{
	for (auto& sb : GSamples)
	{
		lock_guard<mutex> lock(sb->m);
		enterUs.insert(enterUs.end(), sb->enterUs.begin(), sb->enterUs.end());
		sb->enterUs.clear();
	}
}

void BotEngine::TakeItemSamples(vector<uint32_t>(&itemUs)[BotCounters::ITEM_ACTS])
{
	for (auto& sb : GSamples)
	{
		lock_guard<mutex> lock(sb->m);
		for (int k = 0; k < BotCounters::ITEM_ACTS; ++k)
		{
			itemUs[k].insert(itemUs[k].end(), sb->itemUs[k].begin(), sb->itemUs[k].end());
			sb->itemUs[k].clear();
		}
	}
}

void BotEngine::GetSnapshot(vector<BotView>& bots, vector<MonsterView>& monsters)
{
	bots.clear();
	monsters.clear();
	unordered_set<int> seen;
	for (auto& sb : GSnapshots)
	{
		lock_guard<mutex> lock(sb->m);
		bots.insert(bots.end(), sb->bots.begin(), sb->bots.end());
		for (const MonsterView& m : sb->monsters)
			if (seen.insert(m.id).second) monsters.push_back(m);
	}
}

void BotEngine::Stop()
{
	GShuttingDown.store(true);
	GRunning.store(false);
	for (auto& t : GWorkers) t.join();
	GWorkers.clear();
	WSACleanup();
}
