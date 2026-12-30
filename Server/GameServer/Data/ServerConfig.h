#pragma once
#include <string>

// 서버 운영 설정(포트, DB 연결, 스레드 수, 로그 레벨). 게임 수치는 여기 두지 않고 DataTable(ServerData)에 둔다.
// 우선순위(뒤가 앞을 덮어씀): 코드 기본값 → ServerConfig.ini → ServerConfig.local.ini(있으면) → 환경변수 → 명령줄.
//   설정 파일: --config <경로>, 없으면 <Server 루트>/Data/Config/ServerConfig.ini (없으면 시작 중단). 루트 = exe 폴더의 두 단계 위(Utils/ServerPaths, CC4d·D-320)
//   [Paths]의 상대 경로는 작업 폴더가 아니라 Server 루트 기준이다. Load가 끝나면 dataRoot·dataTable·savedDir·logDir를 절대 경로로 바꿔 둔다.
//   환경변수: JH_DB_CONNECTION (DB 연결 문자열 — 비밀번호가 필요한 환경은 파일 대신 여기로 준다)
//   명령줄:   --port <n>, --roll-drops <kills>(시험용 — DataTable을 읽고 드랍 롤 빈도만 로그에 남긴 뒤 종료, A3.2)
// 값이 틀리거나 모르는 키가 있으면 Load가 false를 돌려주고 서버는 시작하지 않는다.

struct ServerConfig
{
	// [Network]
	std::string bindIp = "127.0.0.1";
	int port = 8888;
	int workerThreads = 0;          // 0이면 CPU 코어 수 / 2
	// 송신 묶기(P1b, D-206): 방 작업에서 한 세션에 보내는 WSASend 사이의 최소 간격(ms). 0이면 작업이 끝날 때마다 바로 보낸다
	int sendFlushIntervalMs = 10;
	// 이동 묶음(P2, D-307): 다른 대상의 일반 이동을 이 간격(ms)마다 수신자별 SC_MOVE_BATCH 하나로 보낸다. 0이면 묶지 않고 바로 보낸다
	int moveBatchMs = 33;
	std::string moveBatchMsFrom = "default";
	// Windows 타이머 해상도(ms, timeBeginPeriod). 0이면 건드리지 않는다(시스템 기본 약 15.6ms — 예약 작업이 그만큼 늦게 깰 수 있다)
	int timerResolutionMs = 1;
	std::string timerResolutionMsFrom = "default";
	// 공격 허용 오차(CP1, D-213): 앞 동작·스킬 쿨타임이 이 시간(ms) 이하로 남았을 때 온 공격 요청을 받는다. 0이면 끔(정확히 판정)
	int attackEarlyToleranceMs = 100;
	std::string attackEarlyToleranceMsFrom = "default";
	// 중복 접속 차단(A2.7, D-158)
	int loginWaitTimeoutSec = 10;   // 같은 캐릭터의 이전 접속 정리(퇴장·마지막 저장)를 기다리는 시간. 넘으면 LOGIN_RESULT_BUSY
	int shutdownWaitSec = 40;       // 정상 종료(CC3): 전원의 마지막 저장·DB 작업을 기다리는 상한. 넘으면 ERROR 로그를 남기고 스레드를 멈춘다
	int loginCloseForceSec = 40;    // 정리가 끝났다는 신호가 이 시간 안에 오지 않으면 오류 로그를 남기고 접속 목록에서 강제로 뺀다
	// 연결 정리(A5.0)
	int idleTimeoutSec = 60;        // 이 시간 동안 아무것도 받지 못한 연결을 끊는다(D-220). 0이면 끔. 클라이언트는 5초마다 CS_PING을 보낸다
	int sendQueueLimit = 4000;      // 세션 하나의 송신 큐에 쌓일 수 있는 패킷 수(D-221). 넘으면 끊는다. 0이면 끔
	std::string idleTimeoutSecFrom = "default", sendQueueLimitFrom = "default";
	// 받아들인 소켓의 TCP_NODELAY(A5.4a 비교용). 기본 끔(Nagle 켜짐 — 지금까지의 측정과 같음)
	bool tcpNoDelay = false;
	std::string tcpNoDelayFrom = "default";

	// [Security] 받는 패킷 수 상한 — 연결마다 초당 recvPacketsPerSec개, 한꺼번에는 recvBurstPackets개까지(RecvLimiter). 넘으면 기록하고 끊는다. 초당 0이면 끔
	int recvPacketsPerSec = 60;
	int recvBurstPackets = 3600;
	// [Security] 이동 의심 점수(MoveWatch): 거부된 이동의 종류별 점수, 초당 내려가는 점수, 의심으로 표시하는 점수, 추방하는 점수
	int moveScoreSpeed = 10;
	int moveScoreLock = 10;
	int moveScoreTerrain = 1;
	int moveScoreInvalid = 100;
	int moveScoreDecayPerSec = 1;
	int moveSuspectScore = 100;
	int moveKickScore = 300;
	bool moveKick = true;            // false면 추방 기준을 넘어도 기록만 한다
	int moveScoreMaxTickLateMs = 500; // Room 틱이 이보다 늦으면 서버가 밀리는 중이라 보고 점수를 올리지 않는다
	std::string recvPacketsPerSecFrom = "default", recvBurstPacketsFrom = "default";
	std::string moveScoreSpeedFrom = "default", moveScoreLockFrom = "default", moveScoreTerrainFrom = "default", moveScoreInvalidFrom = "default";
	std::string moveScoreDecayPerSecFrom = "default", moveSuspectScoreFrom = "default", moveKickScoreFrom = "default", moveKickFrom = "default";
	std::string moveScoreMaxTickLateMsFrom = "default";

	// [Database]
	std::string dbConnectionString = "Driver={ODBC Driver 17 for SQL Server};Server=.\\SQLEXPRESS;Database=GameServer;Trusted_Connection=Yes;";
	int dbConnections = 4;
	int leaveSaveRetrySec = 30;     // 접속을 끊고 나간 플레이어의 마지막 저장이 실패하면 1초마다 다시 시도하는 시간. loginCloseForceSec보다 짧아야 한다
	int playerSaveIntervalSec = 60; // 진행 상황(레벨·경험치·HP) 주기 저장 간격(A2.5). 값이 달라진 플레이어만 저장한다
	// 새 요청이 DB 줄에서 이보다(ms) 오래 기다릴 것 같으면 받지 않고 "잠시 뒤에 다시"로 거부한다(DatabaseWorker::AcceptsNewRequest). 0이면 끔
	int dbMaxQueueWaitMs = 1000;
	std::string dbMaxQueueWaitMsFrom = "default";
	// 경매 혼잡 기준(D-235): 경매 종류의 DB 작업(등록·구매·취소·수령·수령함 읽기·만료 묶음)이 이 수를 넘게 진행 중이면
	// 새 요청을 AUCTION_RESULT_TRY_LATER로 거부한다. 0이면 끔. 값은 PL1·A5.4 측정으로 조정한다
	int auctionDbMaxInFlight = 16;
	std::string auctionDbMaxInFlightFrom = "default";

	// [Log] — Logger(ServerCore Utils/Logger)에 넘긴다
	LogLevel logLevel = LogLevel::Info;
	std::string logDir = "Logs";    // 비우면 파일에 쓰지 않는다(콘솔만). 상대 경로면 savedDir 아래

	// [Paths] (CC4d, D-320) — 상대 경로는 Server 루트 기준
	std::string dataRoot = "Data";                  // 런타임 데이터: Map/<레벨>/<레벨>_Geo.nav·<레벨>_Logic.json
	std::string dataTable = "../Common/DataTable";  // 게임 수치 CSV(환경변수 JH_DATA_DIR가 있으면 그쪽이 먼저)
	std::string savedDir = "Saved";                 // 지워도 되는 출력: 로그(Log.Dir)·metrics.csv

	// [World] — 이 서버 프로세스가 띄우는 레벨(D-172). 맵 리소스 폴더·파일 이름(<DataRoot>/Map/<이름>/<이름>_Geo.nav·_Logic.json)이자 WorldTable.MapName
	std::string mapName = "Continent01";
	// Room 이동(DG3b, D-216) 전에 끝나지 않은 일(DB 작업·저장)을 기다리는 최대 시간. 넘으면 이동을 취소하고 MOVE_RESULT_TIMEOUT
	int moveWaitTimeoutMs = 5000;
	// 던전 인스턴스 수의 서버 전체 상한(DG3c, D-218). 넘으면 새 인스턴스를 만들지 않고 MOVE_RESULT_DUNGEON_FULL
	int maxDungeonInstances = 250;
	// 다른 레벨로 옮긴 플레이어가 레벨을 열고 CS_ENTER_ROOM을 보낼 때까지 기다리는 최대 시간(초). 넘으면 접속을 끊는다
	int loadTimeoutSec = 60;

	// [Debug] — 부하·검증 시험용. 기본은 모두 꺼짐
	// 더미(봇) 로그인을 이 원들 안에 배치(핫존·시야 경계 시험). 비면 맵 전체 무작위.
	// 형식: x,y,r[,n];x,y,r[,n];... — 들어오는 순서대로 앞 구역부터 n명씩 채우고, n이 없는 구역은 나머지 전부
	struct DummyZone { float x = 0, y = 0, r = 0; int count = 0; };   // count 0 = 제한 없음
	std::vector<DummyZone> dummyZones;
	bool viewAudit = false;         // 방마다 1초에 한 번 시야 목록을 실제 거리(WorldTable.ViewRadiusCm/ViewHysteresisCm)와 비교
	// 포털 사용 요청의 거리 검사를 건너뛴다(DG3c 시험 — 원시 소켓 클라이언트가 사냥터 끝의 던전 입구까지 걷지 않고 요청). 그 밖의 검사는 그대로
	bool portalNoRange = false;
	bool devCommands = false;       // 개발용 패킷(CS_DEV_GIVE·CS_DEV_MONSTER)을 받는다(A3.3, D-152). 꺼져 있으면 NOT_ALLOWED
	// DB 읽기를 도중에 한 번씩 실패시킨다: "이름:행,이름:행"(행은 1부터). 이름은 DatabaseWorker의 RowReader에 넘긴 이름(Player·AuctionBuy 등)
	struct DbReadFail { std::string name; int row = 0; };
	std::vector<DbReadFail> dbReadFails;
	int dbSaveFailCount = 0;        // 처음 이 횟수만큼 플레이어 저장(진행·액티브 칸·퀘스트)을 실패로 만든다(퇴장 저장 재시도 시험)
	int dbItemFailEvery = 0;        // 0보다 크면 아이템 트랜잭션을 이 횟수마다 한 번 일부러 롤백한다(DB 실패 시험, D-162)
	// 더미 봇이 처음 들어가는 Room(DG3b): town(기본 — 실제 규칙) / field(사냥터 Room에 바로) / split(들어오는 순서대로 번갈아). 구역으로 나뉜 레벨에서만 뜻이 있다
	std::string dummyRoom = "town";
	int dummyTownPercent = 30;      // DummyRoom=spread일 때 마을 Room에 넣는 비율(%) — 나머지는 사냥터 스폰 지점마다 고르게(A5.1, D-292)
	// 봇의 is_dummy 로그인(공용 dummy 계정 우회)을 받는다(A5.1, D-291). 꺼져 있으면 is_dummy 요청과 dummy 계정 로그인을 모두 거부한다
	bool allowDummyLogin = false;
	// 부하 시험 계정(A5.2, D-297): 비어 있지 않으면 캐릭터 이름이 이 접두어로 시작하는 일반 계정(예: bot_)도 더미처럼 DummyRoom·DummySpawnZone으로 배치한다.
	// 배치만 같고 로그인·아이템·저장은 일반 플레이어와 같은 DB 경로다. 기본은 빈 값(꺼짐)
	std::string botAccountPrefix;
	// Room 이동의 잡 사이(서비스 → 떠나기, 떠나기 → 들어오기)를 이만큼 늦춘다 — 그 구간의 접속 해제·사망·중복 요청 시험용
	int moveHandoffDelayMs = 0;
	int dbSaveDelayMs = 0;          // 아이템 트랜잭션·저장(진행 상황·액티브 칸·퀘스트)·수령함 읽기를 실행하기 전에 이만큼 멈춘다(빠른 재접속·중복 접속 시험, A2.7). DB 작업 스레드를 막으므로 시험에만 쓴다

	// 명령줄 --roll-drops <kills>: 0보다 크면 DataTable 로드 뒤 몬스터마다 그 횟수만큼 드랍을 굴려 빈도를 찍고 종료한다(DB·포트를 열지 않음)
	int rollDropsKills = 0;

	// 값마다 어디서 왔는지(default / 파일 경로 / env / cli). 시작 로그에 함께 출력한다.
	std::string bindIpFrom = "default", portFrom = "default", workerThreadsFrom = "default", sendFlushIntervalMsFrom = "default";
	std::string dbConnectionStringFrom = "default", dbConnectionsFrom = "default", playerSaveIntervalSecFrom = "default", leaveSaveRetrySecFrom = "default", dbSaveFailCountFrom = "default", logLevelFrom = "default", logDirFrom = "default";
	std::string dummySpawnZoneFrom = "default", viewAuditFrom = "default", dbSaveDelayMsFrom = "default";
	std::string loginWaitTimeoutSecFrom = "default", loginCloseForceSecFrom = "default", shutdownWaitSecFrom = "default";
	std::string portalNoRangeFrom = "default";
	std::string devCommandsFrom = "default", dbItemFailEveryFrom = "default", dbReadFailFrom = "default";
	std::string mapNameFrom = "default";
	std::string dataRootFrom = "default", dataTableFrom = "default", savedDirFrom = "default";
	std::string maxDungeonInstancesFrom = "default", loadTimeoutSecFrom = "default";
	std::string moveWaitTimeoutMsFrom = "default", dummyRoomFrom = "default", moveHandoffDelayMsFrom = "default";
	std::string dummyTownPercentFrom = "default", allowDummyLoginFrom = "default", botAccountPrefixFrom = "default";

	// 실제로 쓸 워커 스레드 수 (0이면 CPU 코어 수 / 2, 최소 1)
	int ResolvedWorkerThreads() const;

	// 계층 순서대로 읽고 검증한다. 실패하면 false, err에 사유.
	bool Load(int argc, char* argv[], std::string& err);

	// 적용된 설정과 출처를 출력한다(연결 문자열의 PWD 값은 가린다).
	void Print() const;
};

extern ServerConfig GServerConfig;
