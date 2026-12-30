#include "pch.h"
#include "Data/ServerConfig.h"
#include "Utils/ConfigFile.h"
#include "Utils/ServerPaths.h"
#include <filesystem>
#include <cstdlib>
#include <cerrno>
#include <climits>

ServerConfig GServerConfig;

namespace
{
	namespace fs = std::filesystem;

	const char* LOCAL_CONFIG_NAME = "ServerConfig.local.ini";

	bool ParseInt(const std::string& text, int minValue, int maxValue, int& out)
	{
		if (text.empty()) return false;
		char* end = nullptr;
		errno = 0;
		const long v = std::strtol(text.c_str(), &end, 10);
		if (*end != '\0' || errno == ERANGE || v < minValue || v > maxValue) return false;
		out = (int)v;
		return true;
	}

	bool ParseLogLevel(const std::string& text, LogLevel& out)
	{
		if (text == "Debug") { out = LogLevel::Debug; return true; }
		if (text == "Info") { out = LogLevel::Info; return true; }
		if (text == "Warn") { out = LogLevel::Warn; return true; }
		if (text == "Error") { out = LogLevel::Error; return true; }
		return false;
	}

	const char* LogLevelName(LogLevel level)
	{
		switch (level)
		{
		case LogLevel::Debug: return "Debug";
		case LogLevel::Info: return "Info";
		case LogLevel::Warn: return "Warn";
		case LogLevel::Error: return "Error";
		}
		return "?";
	}

	bool IsValidIPv4(const std::string& ip)
	{
		IN_ADDR addr;
		return ::inet_pton(AF_INET, ip.c_str(), &addr) == 1;
	}

	// 연결 문자열의 PWD=...; 값을 ***로 바꾼다 (대소문자 무시)
	std::string MaskSecrets(const std::string& conn)
	{
		std::string lower = conn;
		std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });

		std::string result = conn;
		for (const char* key : { "pwd=", "password=" })
		{
			size_t pos = 0;
			while ((pos = lower.find(key, pos)) != std::string::npos)
			{
				const size_t valueBegin = pos + strlen(key);
				size_t valueEnd = lower.find(';', valueBegin);
				if (valueEnd == std::string::npos) valueEnd = lower.size();
				result.replace(valueBegin, valueEnd - valueBegin, std::string(valueEnd - valueBegin, '*'));
				pos = valueEnd;
			}
		}
		return result;
	}

	// 파일 하나의 값을 덮어쓴다. 모르는 키나 잘못된 값이면 false
	bool ApplyFile(ServerConfig& cfg, const ConfigFile& file, std::string& err)
	{
		for (const ConfigEntry& e : file.Entries())
		{
			const std::string where = file.Path() + " line " + std::to_string(e.line) + ": ";
			const std::string name = e.section + "." + e.key;
			const std::string& from = file.Path();

			if (name == "Network.BindIp")
			{
				if (!IsValidIPv4(e.value)) { err = where + "BindIp is not an IPv4 address: '" + e.value + "'"; return false; }
				cfg.bindIp = e.value; cfg.bindIpFrom = from;
			}
			else if (name == "Network.Port")
			{
				if (!ParseInt(e.value, 1, 65535, cfg.port)) { err = where + "Port must be 1~65535: '" + e.value + "'"; return false; }
				cfg.portFrom = from;
			}
			else if (name == "Network.WorkerThreads")
			{
				if (!ParseInt(e.value, 0, 256, cfg.workerThreads)) { err = where + "WorkerThreads must be 0~256: '" + e.value + "'"; return false; }
				cfg.workerThreadsFrom = from;
			}
			else if (name == "Network.SendFlushIntervalMs")
			{
				if (!ParseInt(e.value, 0, 200, cfg.sendFlushIntervalMs)) { err = where + "SendFlushIntervalMs must be 0~200: '" + e.value + "'"; return false; }
				cfg.sendFlushIntervalMsFrom = from;
			}
			else if (name == "Network.MoveBatchMs")
			{
				if (!ParseInt(e.value, 0, 200, cfg.moveBatchMs)) { err = where + "MoveBatchMs must be 0~200: '" + e.value + "'"; return false; }
				cfg.moveBatchMsFrom = from;
			}
			else if (name == "Network.TimerResolutionMs")
			{
				if (!ParseInt(e.value, 0, 16, cfg.timerResolutionMs)) { err = where + "TimerResolutionMs must be 0~16: '" + e.value + "'"; return false; }
				cfg.timerResolutionMsFrom = from;
			}
			else if (name == "Network.AttackEarlyToleranceMs")
			{
				if (!ParseInt(e.value, 0, 500, cfg.attackEarlyToleranceMs)) { err = where + "AttackEarlyToleranceMs must be 0~500: '" + e.value + "'"; return false; }
				cfg.attackEarlyToleranceMsFrom = from;
			}
			else if (name == "Network.IdleTimeoutSec")
			{
				if (!ParseInt(e.value, 0, 86400, cfg.idleTimeoutSec)) { err = where + "IdleTimeoutSec must be 0~86400: '" + e.value + "'"; return false; }
				cfg.idleTimeoutSecFrom = from;
			}
			else if (name == "Network.SendQueueLimit")
			{
				if (!ParseInt(e.value, 0, 1000000, cfg.sendQueueLimit)) { err = where + "SendQueueLimit must be 0~1000000: '" + e.value + "'"; return false; }
				cfg.sendQueueLimitFrom = from;
			}
			else if (name == "Network.TcpNoDelay")
			{
				if (e.value == "true" || e.value == "1") cfg.tcpNoDelay = true;
				else if (e.value == "false" || e.value == "0") cfg.tcpNoDelay = false;
				else { err = where + "TcpNoDelay must be true/false: '" + e.value + "'"; return false; }
				cfg.tcpNoDelayFrom = from;
			}
			else if (name == "Network.LoginWaitTimeoutSec")
			{
				if (!ParseInt(e.value, 1, 600, cfg.loginWaitTimeoutSec)) { err = where + "LoginWaitTimeoutSec must be 1~600: '" + e.value + "'"; return false; }
				cfg.loginWaitTimeoutSecFrom = from;
			}
			else if (name == "Network.ShutdownWaitSec")
			{
				if (!ParseInt(e.value, 1, 600, cfg.shutdownWaitSec)) { err = where + "ShutdownWaitSec must be 1~600: '" + e.value + "'"; return false; }
				cfg.shutdownWaitSecFrom = from;
			}
			else if (name == "Network.LoginCloseForceSec")
			{
				if (!ParseInt(e.value, 1, 3600, cfg.loginCloseForceSec)) { err = where + "LoginCloseForceSec must be 1~3600: '" + e.value + "'"; return false; }
				cfg.loginCloseForceSecFrom = from;
			}
			else if (name == "Security.RecvPacketsPerSec")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.recvPacketsPerSec)) { err = where + "RecvPacketsPerSec must be 0~100000: '" + e.value + "'"; return false; }
				cfg.recvPacketsPerSecFrom = from;
			}
			else if (name == "Security.RecvBurstPackets")
			{
				if (!ParseInt(e.value, 1, 1000000, cfg.recvBurstPackets)) { err = where + "RecvBurstPackets must be 1~1000000: '" + e.value + "'"; return false; }
				cfg.recvBurstPacketsFrom = from;
			}
			else if (name == "Security.MoveScoreSpeed")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.moveScoreSpeed)) { err = where + "MoveScoreSpeed must be 0~100000: '" + e.value + "'"; return false; }
				cfg.moveScoreSpeedFrom = from;
			}
			else if (name == "Security.MoveScoreLock")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.moveScoreLock)) { err = where + "MoveScoreLock must be 0~100000: '" + e.value + "'"; return false; }
				cfg.moveScoreLockFrom = from;
			}
			else if (name == "Security.MoveScoreTerrain")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.moveScoreTerrain)) { err = where + "MoveScoreTerrain must be 0~100000: '" + e.value + "'"; return false; }
				cfg.moveScoreTerrainFrom = from;
			}
			else if (name == "Security.MoveScoreInvalid")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.moveScoreInvalid)) { err = where + "MoveScoreInvalid must be 0~100000: '" + e.value + "'"; return false; }
				cfg.moveScoreInvalidFrom = from;
			}
			else if (name == "Security.MoveScoreDecayPerSec")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.moveScoreDecayPerSec)) { err = where + "MoveScoreDecayPerSec must be 0~100000: '" + e.value + "'"; return false; }
				cfg.moveScoreDecayPerSecFrom = from;
			}
			else if (name == "Security.MoveSuspectScore")
			{
				if (!ParseInt(e.value, 1, 1000000, cfg.moveSuspectScore)) { err = where + "MoveSuspectScore must be 1~1000000: '" + e.value + "'"; return false; }
				cfg.moveSuspectScoreFrom = from;
			}
			else if (name == "Security.MoveKickScore")
			{
				if (!ParseInt(e.value, 1, 1000000, cfg.moveKickScore)) { err = where + "MoveKickScore must be 1~1000000: '" + e.value + "'"; return false; }
				cfg.moveKickScoreFrom = from;
			}
			else if (name == "Security.MoveScoreMaxTickLateMs")
			{
				if (!ParseInt(e.value, 0, 60000, cfg.moveScoreMaxTickLateMs)) { err = where + "MoveScoreMaxTickLateMs must be 0~60000: '" + e.value + "'"; return false; }
				cfg.moveScoreMaxTickLateMsFrom = from;
			}
			else if (name == "Security.MoveKick")
			{
				if (e.value == "true" || e.value == "1") cfg.moveKick = true;
				else if (e.value == "false" || e.value == "0") cfg.moveKick = false;
				else { err = where + "MoveKick must be true/false: '" + e.value + "'"; return false; }
				cfg.moveKickFrom = from;
			}
			else if (name == "Database.ConnectionString")
			{
				if (e.value.empty()) { err = where + "ConnectionString is empty"; return false; }
				cfg.dbConnectionString = e.value; cfg.dbConnectionStringFrom = from;
			}
			else if (name == "Database.Connections")
			{
				if (!ParseInt(e.value, 1, 64, cfg.dbConnections)) { err = where + "Connections must be 1~64: '" + e.value + "'"; return false; }
				cfg.dbConnectionsFrom = from;
			}
			else if (name == "Database.PlayerSaveIntervalSec")
			{
				if (!ParseInt(e.value, 1, 3600, cfg.playerSaveIntervalSec)) { err = where + "PlayerSaveIntervalSec must be 1~3600: '" + e.value + "'"; return false; }
				cfg.playerSaveIntervalSecFrom = from;
			}
			else if (name == "Database.LeaveSaveRetrySec")
			{
				if (!ParseInt(e.value, 1, 600, cfg.leaveSaveRetrySec)) { err = where + "LeaveSaveRetrySec must be 1~600: '" + e.value + "'"; return false; }
				cfg.leaveSaveRetrySecFrom = from;
			}
			else if (name == "Database.MaxQueueWaitMs")
			{
				if (!ParseInt(e.value, 0, 60000, cfg.dbMaxQueueWaitMs)) { err = where + "MaxQueueWaitMs must be 0~60000: '" + e.value + "'"; return false; }
				cfg.dbMaxQueueWaitMsFrom = from;
			}
			else if (name == "Database.AuctionDbMaxInFlight")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.auctionDbMaxInFlight)) { err = where + "AuctionDbMaxInFlight must be 0~100000: '" + e.value + "'"; return false; }
				cfg.auctionDbMaxInFlightFrom = from;
			}
			else if (name == "Log.Level")
			{
				if (!ParseLogLevel(e.value, cfg.logLevel)) { err = where + "Level must be Debug/Info/Warn/Error: '" + e.value + "'"; return false; }
				cfg.logLevelFrom = from;
			}
			else if (name == "Log.Dir")
			{
				cfg.logDir = e.value; cfg.logDirFrom = from;
			}
			else if (name == "Paths.DataRoot" || name == "Paths.DataTable" || name == "Paths.SavedDir")
			{
				if (e.value.empty()) { err = where + name.substr(6) + " must not be empty"; return false; }
				if (name == "Paths.DataRoot") { cfg.dataRoot = e.value; cfg.dataRootFrom = from; }
				else if (name == "Paths.DataTable") { cfg.dataTable = e.value; cfg.dataTableFrom = from; }
				else { cfg.savedDir = e.value; cfg.savedDirFrom = from; }
			}
			else if (name == "World.MapName")
			{
				// 파일 이름으로 쓰이므로 영문·숫자·밑줄만 받는다.
				bool ok = !e.value.empty() && e.value.size() <= 64;
				for (char c : e.value)
					if (!(isalnum(static_cast<unsigned char>(c)) || c == '_')) ok = false;
				if (!ok) { err = where + "MapName must be 1~64 chars of [A-Za-z0-9_]: '" + e.value + "'"; return false; }
				cfg.mapName = e.value; cfg.mapNameFrom = from;
			}
			else if (name == "Debug.DummySpawnZone")
			{
				cfg.dummyZones.clear();
				size_t begin = 0;
				while (begin < e.value.size())
				{
					size_t end = e.value.find(';', begin);
					if (end == std::string::npos) end = e.value.size();
					const std::string item = e.value.substr(begin, end - begin);
					begin = end + 1;

					ServerConfig::DummyZone z;
					char extra = 0;
					const int n = sscanf_s(item.c_str(), "%f,%f,%f,%d%c", &z.x, &z.y, &z.r, &z.count, &extra, 1);
					if ((n != 3 && n != 4) || !(z.r > 0.f) || z.count < 0)
					{
						err = where + "DummySpawnZone must be empty or x,y,r[,n];... (cm, r > 0, n >= 0): '" + item + "'";
						return false;
					}
					cfg.dummyZones.push_back(z);
				}
				cfg.dummySpawnZoneFrom = from;
			}
			else if (name == "Debug.ViewAudit")
			{
				if (e.value == "true" || e.value == "1") cfg.viewAudit = true;
				else if (e.value == "false" || e.value == "0" || e.value.empty()) cfg.viewAudit = false;
				else { err = where + "ViewAudit must be true/false: '" + e.value + "'"; return false; }
				cfg.viewAuditFrom = from;
			}
			else if (name == "Debug.PortalNoRange")
			{
				if (e.value == "true" || e.value == "1") cfg.portalNoRange = true;
				else if (e.value == "false" || e.value == "0" || e.value.empty()) cfg.portalNoRange = false;
				else { err = where + "PortalNoRange must be true/false: '" + e.value + "'"; return false; }
				cfg.portalNoRangeFrom = from;
			}
			else if (name == "Debug.DevCommands")
			{
				if (e.value == "true" || e.value == "1") cfg.devCommands = true;
				else if (e.value == "false" || e.value == "0" || e.value.empty()) cfg.devCommands = false;
				else { err = where + "DevCommands must be true/false: '" + e.value + "'"; return false; }
				cfg.devCommandsFrom = from;
			}
			else if (name == "Debug.DbItemFailEvery")
			{
				if (!ParseInt(e.value, 0, 1000000, cfg.dbItemFailEvery)) { err = where + "DbItemFailEvery must be 0~1000000: '" + e.value + "'"; return false; }
				cfg.dbItemFailEveryFrom = from;
			}
			else if (name == "Debug.DbSaveFailCount")
			{
				if (!ParseInt(e.value, 0, 1000000, cfg.dbSaveFailCount)) { err = where + "DbSaveFailCount must be 0~1000000: '" + e.value + "'"; return false; }
				cfg.dbSaveFailCountFrom = from;
			}
			else if (name == "Debug.DbReadFail")
			{
				cfg.dbReadFails.clear();
				size_t begin = 0;
				while (begin < e.value.size())
				{
					size_t end = e.value.find(',', begin);
					if (end == std::string::npos) end = e.value.size();
					const std::string item = e.value.substr(begin, end - begin);
					begin = end + 1;

					ServerConfig::DbReadFail fail;
					const size_t colon = item.find(':');
					if (colon == 0 || colon == std::string::npos || !ParseInt(item.substr(colon + 1), 1, 1000000, fail.row))
					{
						err = where + "DbReadFail must be empty or name:row,... (row >= 1): '" + item + "'";
						return false;
					}
					fail.name = item.substr(0, colon);
					cfg.dbReadFails.push_back(fail);
				}
				cfg.dbReadFailFrom = from;
			}
			else if (name == "World.MoveWaitTimeoutMs")
			{
				if (!ParseInt(e.value, 100, 600000, cfg.moveWaitTimeoutMs)) { err = where + "MoveWaitTimeoutMs must be 100~600000: '" + e.value + "'"; return false; }
				cfg.moveWaitTimeoutMsFrom = from;
			}
			else if (name == "World.MaxDungeonInstances")
			{
				if (!ParseInt(e.value, 0, 100000, cfg.maxDungeonInstances)) { err = where + "MaxDungeonInstances must be 0~100000: '" + e.value + "'"; return false; }
				cfg.maxDungeonInstancesFrom = from;
			}
			else if (name == "World.LoadTimeoutSec")
			{
				if (!ParseInt(e.value, 1, 3600, cfg.loadTimeoutSec)) { err = where + "LoadTimeoutSec must be 1~3600: '" + e.value + "'"; return false; }
				cfg.loadTimeoutSecFrom = from;
			}
			else if (name == "Debug.DummyRoom")
			{
				if (e.value != "town" && e.value != "field" && e.value != "split" && e.value != "spread") { err = where + "DummyRoom must be town, field, split or spread: '" + e.value + "'"; return false; }
				cfg.dummyRoom = e.value;
				cfg.dummyRoomFrom = from;
			}
			else if (name == "Debug.DummyTownPercent")
			{
				if (!ParseInt(e.value, 0, 100, cfg.dummyTownPercent)) { err = where + "DummyTownPercent must be 0~100: '" + e.value + "'"; return false; }
				cfg.dummyTownPercentFrom = from;
			}
			else if (name == "Debug.AllowDummyLogin")
			{
				if (e.value == "true" || e.value == "1") cfg.allowDummyLogin = true;
				else if (e.value == "false" || e.value == "0" || e.value.empty()) cfg.allowDummyLogin = false;
				else { err = where + "AllowDummyLogin must be true/false: '" + e.value + "'"; return false; }
				cfg.allowDummyLoginFrom = from;
			}
			else if (name == "Debug.BotAccountPrefix")
			{
				if (e.value.size() > 16) { err = where + "BotAccountPrefix must be 16 characters or fewer: '" + e.value + "'"; return false; }
				cfg.botAccountPrefix = e.value;
				cfg.botAccountPrefixFrom = from;
			}
			else if (name == "Debug.MoveHandoffDelayMs")
			{
				if (!ParseInt(e.value, 0, 60000, cfg.moveHandoffDelayMs)) { err = where + "MoveHandoffDelayMs must be 0~60000: '" + e.value + "'"; return false; }
				cfg.moveHandoffDelayMsFrom = from;
			}
			else if (name == "Debug.DbSaveDelayMs")
			{
				if (!ParseInt(e.value, 0, 60000, cfg.dbSaveDelayMs)) { err = where + "DbSaveDelayMs must be 0~60000: '" + e.value + "'"; return false; }
				cfg.dbSaveDelayMsFrom = from;
			}
			else
			{
				err = where + "unknown key '" + name + "'";
				return false;
			}
		}
		return true;
	}

	bool LoadFile(ServerConfig& cfg, const std::string& path, std::string& err)
	{
		ConfigFile file;
		if (!file.Load(path, err)) return false;
		return ApplyFile(cfg, file, err);
	}
}

int ServerConfig::ResolvedWorkerThreads() const
{
	if (workerThreads > 0) return workerThreads;
	return std::max(1, (int)thread::hardware_concurrency() / 2);
}

bool ServerConfig::Load(int argc, char* argv[], std::string& err)
{
	// 명령줄을 먼저 훑어 설정 파일 경로를 알아내고, 덮어쓸 값은 마지막에 적용한다.
	std::string configPath = (ServerPaths::Root() / "Data" / "Config" / "ServerConfig.ini").string();
	std::string cliPort, cliRollDrops;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (a == "--config" || a == "--port")
		{
			if (i + 1 >= argc) { err = "command line: " + a + " needs a value"; return false; }
			(a == "--config" ? configPath : cliPort) = argv[++i];
		}
		else if (a == "--roll-drops")
		{
			if (i + 1 >= argc) { err = "command line: " + a + " needs a value"; return false; }
			cliRollDrops = argv[++i];
		}
		else
		{
			err = "command line: unknown argument '" + a + "' (use --config <path>, --port <n>, --roll-drops <kills>)";
			return false;
		}
	}

	// 1) 설정 파일 (필수)
	if (!fs::exists(configPath))
	{
		err = configPath + ": config file not found (default = <Server 루트>/Data/Config/ServerConfig.ini, 루트 = " + ServerPaths::Root().string() + ")";
		return false;
	}
	if (!LoadFile(*this, configPath, err)) return false;

	// 2) 같은 폴더의 개인 PC용 덮어쓰기 파일 (선택, 커밋하지 않음)
	const fs::path localPath = fs::path(configPath).parent_path() / LOCAL_CONFIG_NAME;
	if (fs::exists(localPath))
	{
		if (!LoadFile(*this, localPath.string(), err)) return false;
	}
	if (loginCloseForceSec <= leaveSaveRetrySec)
	{
		// 다시 시도하는 마지막 저장이 끝나기 전에 로그인을 허용하면 옛 값으로 들어온다.
		err = configPath + ": LoginCloseForceSec (" + std::to_string(loginCloseForceSec) + ") must be greater than LeaveSaveRetrySec (" + std::to_string(leaveSaveRetrySec) + ")";
		return false;
	}

	// 3) 환경변수
	char* env = nullptr;
	size_t envLen = 0;
	if (_dupenv_s(&env, &envLen, "JH_DB_CONNECTION") == 0 && env != nullptr)
	{
		const std::string value = env;
		free(env);
		if (value.empty()) { err = "env JH_DB_CONNECTION is empty"; return false; }
		dbConnectionString = value;
		dbConnectionStringFrom = "env JH_DB_CONNECTION";
	}

	// 4) 명령줄
	if (!cliPort.empty())
	{
		if (!ParseInt(cliPort, 1, 65535, port)) { err = "command line: --port must be 1~65535: '" + cliPort + "'"; return false; }
		portFrom = "cli --port";
	}
	if (!cliRollDrops.empty())
	{
		if (!ParseInt(cliRollDrops, 1, 10000000, rollDropsKills)) { err = "command line: --roll-drops must be 1~10000000: '" + cliRollDrops + "'"; return false; }
	}

	// 5) 경로를 절대 경로로(작업 폴더와 무관하게 — CC4d, D-320). 로그 폴더가 상대면 SavedDir 아래
	dataRoot = ServerPaths::Resolve(dataRoot).string();
	dataTable = ServerPaths::Resolve(dataTable).string();
	savedDir = ServerPaths::Resolve(savedDir).string();
	if (!logDir.empty()) logDir = ServerPaths::ResolveFrom(fs::path(savedDir), logDir).string();
	return true;
}

void ServerConfig::Print() const
{
	LOG_INFO("Config", "Network.BindIp            = {}  ({})", bindIp, bindIpFrom);
	LOG_INFO("Config", "Network.Port              = {}  ({})", port, portFrom);
	LOG_INFO("Config", "Network.WorkerThreads     = {} -> {}  ({})", workerThreads, ResolvedWorkerThreads(), workerThreadsFrom);
	LOG_INFO("Config", "Network.SendFlushIntervalMs = {}  ({})", sendFlushIntervalMs, sendFlushIntervalMsFrom);
	LOG_INFO("Config", "Network.MoveBatchMs       = {}  ({})", moveBatchMs, moveBatchMsFrom);
	LOG_INFO("Config", "Network.TimerResolutionMs = {}  ({})", timerResolutionMs, timerResolutionMsFrom);
	LOG_INFO("Config", "Network.AttackEarlyToleranceMs = {}  ({})", attackEarlyToleranceMs, attackEarlyToleranceMsFrom);
	LOG_INFO("Config", "Network.LoginWaitTimeoutSec = {}  ({})", loginWaitTimeoutSec, loginWaitTimeoutSecFrom);
	LOG_INFO("Config", "Network.LoginCloseForceSec = {}  ({})", loginCloseForceSec, loginCloseForceSecFrom);
	LOG_INFO("Config", "Network.ShutdownWaitSec   = {}  ({})", shutdownWaitSec, shutdownWaitSecFrom);
	LOG_INFO("Config", "Network.IdleTimeoutSec    = {}  ({})", idleTimeoutSec, idleTimeoutSecFrom);
	LOG_INFO("Config", "Network.SendQueueLimit    = {}  ({})", sendQueueLimit, sendQueueLimitFrom);
	LOG_INFO("Config", "Network.TcpNoDelay        = {}  ({})", tcpNoDelay, tcpNoDelayFrom);
	LOG_INFO("Config", "Security.RecvPacketsPerSec = {}  ({})", recvPacketsPerSec, recvPacketsPerSecFrom);
	LOG_INFO("Config", "Security.RecvBurstPackets = {}  ({})", recvBurstPackets, recvBurstPacketsFrom);
	LOG_INFO("Config", "Security.MoveScoreSpeed = {}  ({})", moveScoreSpeed, moveScoreSpeedFrom);
	LOG_INFO("Config", "Security.MoveScoreLock = {}  ({})", moveScoreLock, moveScoreLockFrom);
	LOG_INFO("Config", "Security.MoveScoreTerrain = {}  ({})", moveScoreTerrain, moveScoreTerrainFrom);
	LOG_INFO("Config", "Security.MoveScoreInvalid = {}  ({})", moveScoreInvalid, moveScoreInvalidFrom);
	LOG_INFO("Config", "Security.MoveScoreDecayPerSec = {}  ({})", moveScoreDecayPerSec, moveScoreDecayPerSecFrom);
	LOG_INFO("Config", "Security.MoveSuspectScore = {}  ({})", moveSuspectScore, moveSuspectScoreFrom);
	LOG_INFO("Config", "Security.MoveKickScore = {}  ({})", moveKickScore, moveKickScoreFrom);
	LOG_INFO("Config", "Security.MoveScoreMaxTickLateMs = {}  ({})", moveScoreMaxTickLateMs, moveScoreMaxTickLateMsFrom);
	LOG_INFO("Config", "Security.MoveKick = {}  ({})", moveKick, moveKickFrom);
	LOG_INFO("Config", "Database.ConnectionString = {}  ({})", MaskSecrets(dbConnectionString), dbConnectionStringFrom);
	LOG_INFO("Config", "Database.Connections      = {}  ({})", dbConnections, dbConnectionsFrom);
	LOG_INFO("Config", "Database.LeaveSaveRetrySec = {}  ({})", leaveSaveRetrySec, leaveSaveRetrySecFrom);
	LOG_INFO("Config", "Database.PlayerSaveIntervalSec = {}  ({})", playerSaveIntervalSec, playerSaveIntervalSecFrom);
	LOG_INFO("Config", "Database.MaxQueueWaitMs   = {}  ({})", dbMaxQueueWaitMs, dbMaxQueueWaitMsFrom);
	LOG_INFO("Config", "Database.AuctionDbMaxInFlight = {}  ({})", auctionDbMaxInFlight, auctionDbMaxInFlightFrom);
	LOG_INFO("Config", "Log.Level                 = {}  ({})", LogLevelName(logLevel), logLevelFrom);
	LOG_INFO("Config", "Log.Dir                   = {}  ({})", logDir.empty() ? "(파일 출력 안 함)" : logDir, logDirFrom);
	LOG_INFO("Config", "Paths.Root(exe 기준)      = {}", ServerPaths::Root().string());
	LOG_INFO("Config", "Paths.DataRoot            = {}  ({})", dataRoot, dataRootFrom);
	LOG_INFO("Config", "Paths.DataTable           = {}  ({})", dataTable, dataTableFrom);
	LOG_INFO("Config", "Paths.SavedDir            = {}  ({})", savedDir, savedDirFrom);
	LOG_INFO("Config", "World.MapName             = {}  ({})", mapName, mapNameFrom);
	if (dummyZones.empty())
		LOG_INFO("Config", "Debug.DummySpawnZone      = (끔: 맵 전체 무작위)  ({})", dummySpawnZoneFrom);
	for (const DummyZone& z : dummyZones)
		LOG_INFO("Config", "Debug.DummySpawnZone      = {},{},{} x {}  ({})", z.x, z.y, z.r, z.count == 0 ? std::string("나머지") : std::to_string(z.count), dummySpawnZoneFrom);
	LOG_INFO("Config", "Debug.ViewAudit           = {}  ({})", viewAudit, viewAuditFrom);
	LOG_INFO("Config", "World.MoveWaitTimeoutMs   = {}  ({})", moveWaitTimeoutMs, moveWaitTimeoutMsFrom);
	LOG_INFO("Config", "World.MaxDungeonInstances = {}  ({})", maxDungeonInstances, maxDungeonInstancesFrom);
	LOG_INFO("Config", "World.LoadTimeoutSec      = {}  ({})", loadTimeoutSec, loadTimeoutSecFrom);
	LOG_INFO("Config", "Debug.DummyRoom           = {}  ({})", dummyRoom, dummyRoomFrom);
	LOG_INFO("Config", "Debug.DummyTownPercent    = {}  ({})", dummyTownPercent, dummyTownPercentFrom);
	LOG_INFO("Config", "Debug.AllowDummyLogin     = {}  ({})", allowDummyLogin, allowDummyLoginFrom);
	LOG_INFO("Config", "Debug.BotAccountPrefix    = '{}'  ({})", botAccountPrefix, botAccountPrefixFrom);
	LOG_INFO("Config", "Debug.MoveHandoffDelayMs  = {}  ({})", moveHandoffDelayMs, moveHandoffDelayMsFrom);
	LOG_INFO("Config", "Debug.DbSaveDelayMs       = {}  ({})", dbSaveDelayMs, dbSaveDelayMsFrom);
	LOG_INFO("Config", "Debug.DevCommands         = {}  ({})", devCommands, devCommandsFrom);
	LOG_INFO("Config", "Debug.PortalNoRange       = {}  ({})", portalNoRange, portalNoRangeFrom);
	LOG_INFO("Config", "Debug.DbSaveFailCount     = {}  ({})", dbSaveFailCount, dbSaveFailCountFrom);
	LOG_INFO("Config", "Debug.DbItemFailEvery     = {}  ({})", dbItemFailEvery, dbItemFailEveryFrom);
	if (dbReadFails.empty())
		LOG_INFO("Config", "Debug.DbReadFail          = (끔)  ({})", dbReadFailFrom);
	for (const DbReadFail& f : dbReadFails)
		LOG_INFO("Config", "Debug.DbReadFail          = {} {}번째 행  ({})", f.name, f.row, dbReadFailFrom);
}
