#include "pch.h"
#include "Db/DatabaseWorker.h"
#include "Db/DbQueries.h"
#include "Db/PasswordHash.h"
#include "Game/Object/Player.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomSaves.h"
#include "Utils/Metrics.h"
#include "Game/Room/RoomItems.h"
#include "Game/Room/RoomQuest.h"

namespace
{
	// 시험용([Debug] DbSaveFailCount): 서버를 띄운 뒤 처음 몇 번의 플레이어 저장(진행·액티브 칸·퀘스트)을 실패로 만든다.
	bool TakeSaveFail()
	{
		static atomic<int> left{ GServerConfig.dbSaveFailCount };
		return left.load() > 0 && left.fetch_sub(1) > 0;
	}

	// 시험용([Debug] DbReadFail): name 읽기의 row번째 행(1부터)에서 오류를 낼 차례인가. 적힌 항목마다 한 번만 낸다.
	bool TakeReadFail(const char* name, int row)
	{
		static mutex lock;
		static vector<ServerConfig::DbReadFail> left = GServerConfig.dbReadFails;
		if (GServerConfig.dbReadFails.empty()) return false;

		lock_guard guard(lock);
		const auto it = find_if(left.begin(), left.end(), [&](const ServerConfig::DbReadFail& f) { return f.name == name && f.row == row; });
		if (it == left.end()) return false;
		left.erase(it);
		LOG_WARN("DB", "시험용 읽기 오류를 냅니다 ({} {}번째 행)", name, row);
		return true;
	}

	// 실행한 쿼리의 행을 끝까지 읽는다. Next가 false로 끝난 뒤 Failed면 오류로 멈춘 것이라 읽은 행이 일부일 수 있다.
	class RowReader
	{
	public:
		RowReader(DbConnection& dbConn, const char* name) : _dbConn(dbConn), _name(name) {}
		bool Next()
		{
			const FetchResult fetched = TakeReadFail(_name, ++_row) ? FetchResult::Error : _dbConn.Fetch();
			_failed = fetched == FetchResult::Error;
			return fetched == FetchResult::Row;
		}
		bool Failed() const { return _failed; }

	private:
		DbConnection& _dbConn;
		const char* _name;      // [Debug] DbReadFail에 적는 이름
		int _row = 0;
		bool _failed = false;
	};
}

// 연결 문자열은 ServerConfig([Database] ConnectionString 또는 환경변수 JH_DB_CONNECTION)에서 받는다.
DatabaseWorker::DatabaseWorker(HANDLE iocpHandle, int num_connections, const wstring& connectionString) : _iocpHandle(iocpHandle)
{
	_dbConnectionPool = make_unique<DbConnectionPool>();
	if (false == _dbConnectionPool->Connect(num_connections, connectionString.c_str()))
	{
		LOG_ERROR("DB", "DB Connect 오류 !");
		exit(-1);
	}
	LOG_INFO("DB", "DB 서버 Connected");

	// 스키마가 코드와 맞지 않으면 시작하지 않는다(스레드를 만들기 전에 확인 — 시작 실패 시 exit()가 멈추지 않게).
	if (false == CheckSchemaVersion())
		exit(-1);

	// 판매 중인 경매 등록(A4.3)도 스레드를 만들기 전에 읽는다 — 읽지 못한 채 뜨면 목록이 비어, 있는 등록이 검색되지도 만료되지도 않는다.
	{
		DbConnection* dbConn = _dbConnectionPool->Pop();
		const bool read = ReadListings(dbConn, 0, _initialAuctionListings);
		_dbConnectionPool->Push(dbConn);
		if (!read)
		{
			LOG_ERROR("DB", "판매 중인 경매 등록(Auction_Listing)을 읽지 못했습니다.");
			exit(-1);
		}
	}

	for (int i = 0; i < num_connections; ++i) {
		_threads.emplace_back(&DatabaseWorker::Run, this);
	}
}

DatabaseWorker::~DatabaseWorker()
{
	Stop();
}

void DatabaseWorker::Stop()
{
	// 큐에 이미 있는 작업은 모두 실행한 뒤 멈춘다(빈 작업이 큐 끝에 들어가므로). 정상 종료(CC3)는 그 전에 큐가 빌 때까지 기다린다.
	if (_stopping.exchange(true) == false)
	{
		for (size_t i = 0; i < _threads.size(); ++i)
			_dbJobQueue.Push(nullptr);
	}
	for (auto& t : _threads) {
		if (t.joinable()) t.join();
	}
}

bool DatabaseWorker::CheckSchemaVersion()
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	int32_t dbVersion = -1;
	SQLLEN versionLen = 0;
	dbConn->BindCol(1, &dbVersion, &versionLen);
	const bool read = dbConn->Execute(DbQueries::SelectSchemaVersion) && dbConn->Fetch() == FetchResult::Row;
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);

	if (!read)
	{
		LOG_ERROR("DB", "Schema_Version 테이블을 읽을 수 없습니다. Server/Database/migrate.ps1 을 실행해 DB를 버전 {}(으)로 올리세요.", DbQueries::DB_SCHEMA_VERSION);
		return false;
	}
	if (dbVersion != DbQueries::DB_SCHEMA_VERSION)
	{
		LOG_ERROR("DB", "DB 스키마 버전이 서버와 다릅니다 (DB {}, 서버 {}). DB가 낮으면 Server/Database/migrate.ps1 을 실행하고, 높으면 서버 코드를 최신으로 받으세요.",
			dbVersion, DbQueries::DB_SCHEMA_VERSION);
		return false;
	}
	LOG_INFO("DB", "DB 스키마 버전 {}", dbVersion);
	return true;
}

void DatabaseWorker::Run()
{
	while (true)
	{
		shared_ptr<Job> job = nullptr;

		_dbJobQueue.WaitPop(job);

		if (job) {
			// 실행 중 수를 먼저 올려, 큐 길이와 실행 중이 함께 0인 순간 = 남은 DB 작업 없음(CC3 종료 대기)
			Metrics::DbJobsRunning.fetch_add(1);
			// DB 큐 대기·길이 지표(A5.4b): 넣은 시각 → 이 스레드가 꺼낸 시각
			Metrics::DbQueueLen.fetch_sub(1, memory_order_relaxed);
			Metrics::DbJobWaitUs.Add(max<long long>(0, Metrics::NowUs() - job->_enqueueUs));
			const long long startUs = Metrics::NowUs();
			job->Execute();
			_waitEstimate.AddRun(Metrics::NowUs() - startUs);
			Metrics::DbJobsRunning.fetch_sub(1);
		}
		else if (_stopping.load()) {
			return;   // Stop()이 넣은 빈 작업
		}
	}
}

bool DatabaseWorker::AcceptsNewRequest() const
{
	const int limitMs = GServerConfig.dbMaxQueueWaitMs;
	const int queued = Metrics::DbQueueLen.load(memory_order_relaxed);
	if (limitMs <= 0 || queued <= 0) return true;

	shared_ptr<Job> oldest;
	_dbJobQueue.TryPeek(oldest);   // 비었거나 Stop()의 빈 작업이면 nullptr
	const long long oldestWaitUs = oldest ? Metrics::NowUs() - oldest->_enqueueUs : 0;
	const long long waitUs = _waitEstimate.WaitUs(queued, Metrics::DbJobsRunning.load(), GServerConfig.dbConnections, oldestWaitUs);
	if (waitUs < limitMs * 1000LL) return true;

	Metrics::DbTryLater.fetch_add(1);
	return false;
}

void DatabaseWorker::OnJobPushed()
{
	const int len = Metrics::DbQueueLen.fetch_add(1, memory_order_relaxed) + 1;
	int prev = Metrics::DbQueueMax.load(memory_order_relaxed);
	while (len > prev && !Metrics::DbQueueMax.compare_exchange_weak(prev, len, memory_order_relaxed)) {}
}


void DatabaseWorker::TryLogin(shared_ptr<GameSession> session, string recvId, string recvPw, string accountKey, uint64_t attempt)
{
	// 로그인 인증 DB 실행 시간(A5.4b) — 인증 조회·해시 검증까지, 함수를 나갈 때 기록. SV1부터 캐릭터 읽기(LoadPlayer)는 로비가 따로 내므로 빠진다
	struct ExecTimer
	{
		long long startUs = Metrics::NowUs();
		~ExecTimer() { Metrics::LoginDbExecUs.Add(Metrics::NowUs() - startUs); }
	} execTimer;

	// 1단계: 인증 행 하나를 읽고 연결을 바로 돌려준다 — 해시 계산(약 10ms) 동안 DB 연결을 잡고 있지 않는다(SV1).
	// ID는 핸들러가 규칙(영문·숫자·밑줄, 16자 이하)을 검사했으므로 버퍼 50에 종료 문자까지 들어간다.
	int32_t found = 0;
	int64_t accountUID = 0;
	WCHAR saltHex[PasswordHash::SALT_BYTES * 2 + 1] = {};
	WCHAR hashHex[PasswordHash::HASH_BYTES * 2 + 1] = {};
	int32_t iterations = 0;
	int32_t banned = 0;
	bool fetched = false;
	{
		DbConnection* dbConn = _dbConnectionPool->Pop();
		dbConn->Unbind();

		WCHAR loginId[50] = {};
		MultiByteToWideChar(CP_UTF8, 0, recvId.c_str(), -1, loginId, _countof(loginId));
		SQLLEN loginIdLen = 0;
		SQLLEN len[6] = {};
		// 바인딩이 하나라도 실패하면 조회 오류로 본다(Found가 초기값 0인 채 NO_ACCOUNT로 잘못 나가지 않게 — SV1 사후 검토)
		const bool bound = dbConn->BindParam(1, loginId, &loginIdLen) &&
			dbConn->BindCol(1, &found, &len[0]) &&
			dbConn->BindCol(2, &accountUID, &len[1]) &&
			dbConn->BindCol(3, saltHex, sizeof(saltHex), &len[2]) &&
			dbConn->BindCol(4, hashHex, sizeof(hashHex), &len[3]) &&
			dbConn->BindCol(5, &iterations, &len[4]) &&
			dbConn->BindCol(6, &banned, &len[5]);

		fetched = bound && dbConn->Execute(DbQueries::SelectAuth) && dbConn->Fetch() == FetchResult::Row;
		dbConn->Unbind();
		_dbConnectionPool->Push(dbConn);
	}

	// 2단계: 해시 검증(DB 스레드, 연결 없이)
	Protocol::LoginResult result = Protocol::LOGIN_RESULT_SERVER_ERROR;
	if (false == fetched)
	{
		LOG_ERROR("DB", "인증 조회 실패 (ID {})", recvId);
	}
	else if (found == 0)
	{
		result = Protocol::LOGIN_RESULT_NO_ACCOUNT;
	}
	else
	{
		PasswordHash::Record stored;
		stored.iterations = iterations;
		const string salt = Utils::WStringToUTF8(saltHex);
		const string hash = Utils::WStringToUTF8(hashHex);
		if (false == PasswordHash::FromHex(salt, stored.salt.data(), stored.salt.size()) ||
			false == PasswordHash::FromHex(hash, stored.hash.data(), stored.hash.size()) ||
			iterations < PasswordHash::MIN_ITERATIONS || iterations > PasswordHash::MAX_ITERATIONS)
		{
			LOG_ERROR("DB", "AccountId {} 의 비밀번호 해시 형식이 틀렸습니다 (salt {}자, hash {}자, 반복 {})", accountUID, salt.size(), hash.size(), iterations);
		}
		else
		{
			switch (PasswordHash::Verify(recvPw, stored))
			{
			case PasswordHash::VerifyResult::Match:		result = Protocol::LOGIN_RESULT_SUCCESS; break;
			case PasswordHash::VerifyResult::Mismatch:	result = Protocol::LOGIN_RESULT_WRONG_PASSWORD; break;
			case PasswordHash::VerifyResult::Error:		LOG_ERROR("DB", "AccountId {} 비밀번호 해시 계산 실패", accountUID); break;   // SERVER_ERROR — 실패 횟수에 넣지 않음
			}
		}
	}

	// 반복 횟수가 지금 값과 다른 계정(D-374 전에 만든 1만 회 계정)은 맞은 비밀번호로 새로 해시해 저장한다. 실패해도 로그인은 그대로 진행(다음 로그인에 다시 시도).
	if (result == Protocol::LOGIN_RESULT_SUCCESS && iterations != PasswordHash::ITERATIONS)
		RehashPassword(accountUID, recvPw, iterations);

	// 정지된 계정은 비밀번호가 맞은 사람에게만 알린다(아이디만 넣어 정지 여부를 알아내지 못하게).
	if (result == Protocol::LOGIN_RESULT_SUCCESS && banned != 0)
		result = Protocol::LOGIN_RESULT_BANNED;

	// 인증 결과를 로비로 보낸다(진행 표시 해제·실패 집계, 실패면 응답). 성공이면 로비가 캐릭터 조회를 낸다(AuthLobby::StartLoad) —
	// 어느 조회가 입장을 정할지 로비가 알도록 캐릭터 조회는 언제나 로비가 낸다.
	GLobby->PushJob(&AuthLobby::OnAuthDone, session, std::move(accountKey), attempt, result, accountUID);
}

void DatabaseWorker::RehashPassword(int64_t accountUID, const string& password, int32_t oldIterations)
{
	PasswordHash::Record record;
	if (false == PasswordHash::Make(password, record))
	{
		LOG_WARN("DB", "AccountId {} 비밀번호 다시 해시 실패(salt 생성) — 기존 해시 유지", accountUID);
		return;
	}
	const wstring saltHex = Utils::UTF8ToWString(PasswordHash::ToHex(record.salt.data(), record.salt.size()));
	const wstring hashHex = Utils::UTF8ToWString(PasswordHash::ToHex(record.hash.data(), record.hash.size()));
	int32_t newIter = record.iterations;
	int32_t oldIter = oldIterations;
	int64_t account = accountUID;
	SQLLEN saltLen = 0, hashLen = 0, newLen = 0, accLen = 0, oldLen = 0;

	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();
	const bool ok = dbConn->BindParam(1, saltHex.c_str(), &saltLen) &&
		dbConn->BindParam(2, hashHex.c_str(), &hashLen) &&
		dbConn->BindParam(3, &newIter, &newLen) &&
		dbConn->BindParam(4, &account, &accLen) &&
		dbConn->BindParam(5, &oldIter, &oldLen) &&
		dbConn->Execute(DbQueries::UpdatePasswordHash);
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);
	if (false == ok)
		LOG_WARN("DB", "AccountId {} 비밀번호 다시 해시 저장 실패 — 기존 해시 유지", accountUID);
}

void DatabaseWorker::LoadPlayer(shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId)
{
	const long long readStartUs = JobQueue::NowUs();   // 로비가 "이전 접속 저장 전에 읽었나"를 판단(AuthLobby::OnLoginSuccess)
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	SQLLEN accountLen = 0;
	dbConn->BindParam(1, &accountUID, &accountLen);

	DB_PlayerInfo outPlayerInfo = {};
	DB_PlayerData outPlayerData = {};
	DB_ItemRow outItem;
	SQLLEN len[16 + QUICK_SLOT_COUNT] = { 0 };

	dbConn->BindCol(1, &outPlayerInfo.playerUID, &len[0]);
	dbConn->BindCol(2, &outPlayerInfo.accountUID, &len[1]);
	dbConn->BindCol(3, outPlayerInfo.playerName, sizeof(outPlayerInfo.playerName), &len[2]);
	dbConn->BindCol(4, &outPlayerInfo.playerType, &len[3]);

	dbConn->BindCol(5, &outPlayerData.level, &len[4]);
	dbConn->BindCol(6, &outPlayerData.exp, &len[5]);
	dbConn->BindCol(7, &outPlayerData.hp, &len[6]);
	dbConn->BindCol(8, &outPlayerData.gold, &len[7]);

	dbConn->BindCol(9, &outItem.itemDbId, &len[8]);
	dbConn->BindCol(10, &outItem.itemId, &len[9]);
	dbConn->BindCol(11, &outItem.count, &len[10]);
	dbConn->BindCol(12, &outItem.location, &len[11]);
	dbConn->BindCol(13, &outItem.equipSlot, &len[12]);
	dbConn->BindCol(14, &outItem.bagSlot, &len[13]);
	dbConn->BindCol(15, &outPlayerData.neverSaved, &len[14]);
	for (int i = 0; i < QUICK_SLOT_COUNT; ++i)
		dbConn->BindCol(16 + i, &outPlayerData.quickSlots[i], &len[15 + i]);
	dbConn->BindCol(16 + QUICK_SLOT_COUNT, &outPlayerData.hasMail, &len[15 + QUICK_SLOT_COUNT]);

	if (dbConn->Execute(DbQueries::SelectPlayer))
	{
		bool hasRow = false;
		RowReader rows(*dbConn, "Player");
		while (rows.Next())
		{
			hasRow = true;
			// 아이템이 없는 캐릭터는 LEFT JOIN의 빈 행(ItemDbId 0) 하나가 온다.
			if (outItem.itemDbId != 0)
				outPlayerData.items.push_back(outItem);
		}
		outPlayerData.playerUID = outPlayerInfo.playerUID;

		if (rows.Failed())
		{
			// 일부만 읽은 아이템으로 들이면 로그인 보정이 그 상태를 DB에 저장한다
			LOG_ERROR("DB", "캐릭터·아이템을 끝까지 읽지 못해 로그인을 거부합니다 (AccountId {})", accountUID);
			GLobby->PushJob(&AuthLobby::OnLoadFailed, session, accountUID, loadId, readStartUs);
		}
		else if (false == hasRow)
		{
			// 계정은 있는데 캐릭터가 없다(가입은 한 트랜잭션이라 정상이면 생기지 않음)
			LOG_ERROR("DB", "AccountId {} 의 캐릭터(Player_Info)가 없어 로그인을 거부합니다", accountUID);
			GLobby->PushJob(&AuthLobby::OnLoadFailed, session, accountUID, loadId, readStartUs);
		}
		// 받은 퀘스트(Q1): 같은 연결로 한 번 더 읽는다. 읽지 못하면 로그인을 받지 않는다
		// (퀘스트 없이 들이면 완료한 퀘스트를 다시 받을 수 있는 것처럼 보이고 처치 진행이 0에서 다시 쌓인다).
		else if (false == ReadPlayerQuests(dbConn, outPlayerData.playerUID, outPlayerData.quests))
		{
			LOG_ERROR("DB", "퀘스트(Player_Quest)를 읽지 못해 로그인을 거부합니다 (PlayerId {})", outPlayerData.playerUID);
			GLobby->PushJob(&AuthLobby::OnLoadFailed, session, accountUID, loadId, readStartUs);
		}
		else
		{
			GLobby->PushJob(&AuthLobby::OnLoginSuccess, session, outPlayerInfo, outPlayerData, loadId, readStartUs);
		}
	}
	else
	{
		GLobby->PushJob(&AuthLobby::OnLoadFailed, session, accountUID, loadId, readStartUs);
	}
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);
}

bool DatabaseWorker::ReadPlayerQuests(DbConnection* dbConn, int64_t playerUID, vector<DB_QuestRow>& out)
{
	// 앞 조회(SelectPlayer)의 바인딩·커서를 정리하고 같은 연결을 다시 쓴다.
	dbConn->Unbind();

	SQLLEN paramLen = 0;
	dbConn->BindParam(1, &playerUID, &paramLen);

	DB_QuestRow row;
	SQLLEN colLen[3] = { 0 };
	dbConn->BindCol(1, &row.questId, &colLen[0]);
	dbConn->BindCol(2, &row.state, &colLen[1]);
	dbConn->BindCol(3, &row.progress, &colLen[2]);

	bool read = dbConn->Execute(DbQueries::SelectPlayerQuests);
	if (read)
	{
		RowReader rows(*dbConn, "PlayerQuests");
		while (rows.Next())
			out.push_back(row);
		read = !rows.Failed();
	}
	dbConn->Unbind();
	return read;
}

void DatabaseWorker::TrySignUP(shared_ptr<GameSession> session, string recvId, string recvPw, int playerType)
{
	// 해시를 먼저 만든다(연결을 잡기 전 — SV1). 실패하면 가입하지 않는다.
	PasswordHash::Record record;
	if (false == PasswordHash::Make(recvPw, record))
	{
		LOG_ERROR("DB", "비밀번호 해시를 만들지 못해 가입을 거부합니다 (ID {})", recvId);
		GLobby->PushJob(&AuthLobby::OnSignUpDone, session, false, false);
		return;
	}
	const wstring saltHex = Utils::UTF8ToWString(PasswordHash::ToHex(record.salt.data(), record.salt.size()));
	const wstring hashHex = Utils::UTF8ToWString(PasswordHash::ToHex(record.hash.data(), record.hash.size()));

	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	// ID는 핸들러가 규칙(영문·숫자·밑줄, 16자 이하)을 검사했다.
	WCHAR loginId[50] = {};
	MultiByteToWideChar(CP_UTF8, 0, recvId.c_str(), -1, loginId, _countof(loginId));
	SQLLEN idLen = 0;
	dbConn->BindParam(1, loginId, &idLen);

	SQLLEN saltLen = 0, hashLen = 0, iterLen = 0;
	dbConn->BindParam(2, saltHex.c_str(), &saltLen);
	dbConn->BindParam(3, hashHex.c_str(), &hashLen);
	int32_t iterations = record.iterations;
	dbConn->BindParam(4, &iterations, &iterLen);

	dbConn->BindParam(5, loginId, &idLen); // 닉네임을 ID와 동일하게 설정

	int32_t cType = (int32_t)playerType;
	SQLLEN typeLen = 0;
	dbConn->BindParam(6, &cType, &typeLen);

	// 시작 레벨과 그 레벨의 최대 HP(PlayerStatTable, 로더가 시작 레벨 행을 보장)를 저장한다. SQL에 수치를 쓰지 않는다.
	int32_t startLevel = PLAYER_START_LEVEL;
	SQLLEN levelLen = 0;
	dbConn->BindParam(7, &startLevel, &levelLen);

	const StatData* startStat = DataManager::GetPlayerStatData(PLAYER_START_LEVEL);
	int32_t startHp = startStat ? startStat->maxHp : 1;
	SQLLEN hpLen = 0;
	dbConn->BindParam(8, &startHp, &hpLen);

	// 커밋 뒤의 상태 행(1)을 읽어야 성공이고, 2면 이미 있는 ID다(BuildSignUp 주석).
	int32_t state = 0;
	SQLLEN stateLen = 0;
	dbConn->BindCol(1, &state, &stateLen);

	// 기본 장비(ItemTable.Starter)를 같은 트랜잭션에서 지급한다.
	vector<pair<int, int>> starterItems;
	for (const ItemData* item : DataManager::GetStarterItems())
		starterItems.emplace_back(static_cast<int>(item->slot), item->itemId);
	const wstring query = DbQueries::BuildSignUp(starterItems);

	const bool read = dbConn->Execute(query.c_str()) && dbConn->Fetch() == FetchResult::Row;
	const bool success = read && state == 1;
	const bool idTaken = read && state == 2;
	if (success)
	{
		LOG_DEBUG("DB", "회원가입 및 캐릭터 자동생성 성공 - ID : {}", recvId);
	}
	else
	{
		LOG_DEBUG("DB", "{} - ID : {}", idTaken ? "중복 아이디" : "가입 오류", recvId);
	}
	GLobby->PushJob(&AuthLobby::OnSignUpDone, session, success, idTaken);

	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);
}


void DatabaseWorker::ExecItemOp(shared_ptr<Room> room, shared_ptr<Player> player, DB_ItemOp op)
{
	DB_ItemOpResult result = RunItemOp(op);
	room->PushJob(&RoomItems::OnItemOpDone, player, op, result);
}

void DatabaseWorker::ExecAuctionOp(shared_ptr<Room> room, shared_ptr<Player> player, DB_ItemOp op)
{
	DB_ItemOpResult result = RunItemOp(op);
	GAuction->PushJob(&AuctionService::OnOpDone, room, player, op, result);
}

DB_ItemOpResult DatabaseWorker::RunItemOp(DB_ItemOp& op)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	// 공통 파라미터: 1 PlayerId, 2 Fail(시험용 강제 롤백)
	int64_t playerUID = op.playerUID;
	int32_t forceFail = op.forceFail ? 1 : 0;
	SQLLEN paramLen[10] = { 0 };
	// 줍기 고정 쿼리의 파라미터(없는 것은 0). Execute가 끝날 때까지 살아 있어야 한다.
	int64_t fillDbId = 0;
	int32_t fillExpect = 0, fillAdd = 0, newCount = 0, newSlot = -1;
	wstring tradeMoves;   // 거래 쿼리의 옮길 목록(위와 같은 이유로 여기에 둔다)
	dbConn->BindParam(1, &playerUID, &paramLen[0]);
	dbConn->BindParam(2, &forceFail, &paramLen[1]);

	wstring built;
	const wchar_t* query = nullptr;
	const char* kindName = "";
	switch (op.kind)
	{
	case ItemOpKind::Equip:
		kindName = "Equip";
		dbConn->BindParam(3, &op.equipPart, &paramLen[2]);
		dbConn->BindParam(4, &op.newDbId, &paramLen[3]);
		dbConn->BindParam(5, &op.oldDbId, &paramLen[4]);
		dbConn->BindParam(6, &op.offhandDbId, &paramLen[5]);
		dbConn->BindParam(7, &op.newSlot, &paramLen[6]);
		dbConn->BindParam(8, &op.oldSlot, &paramLen[7]);
		dbConn->BindParam(9, &op.offhandSlot, &paramLen[8]);
		query = DbQueries::ItemEquip.c_str();
		break;
	case ItemOpKind::Move:
		kindName = "Move";
		dbConn->BindParam(3, &op.moveDbId, &paramLen[2]);
		dbConn->BindParam(4, &op.moveFrom, &paramLen[3]);
		dbConn->BindParam(5, &op.moveTo, &paramLen[4]);
		dbConn->BindParam(6, &op.moveOtherDbId, &paramLen[5]);
		query = DbQueries::ItemMove.c_str();
		break;
	case ItemOpKind::Pickup:
	case ItemOpKind::ShopBuy:   // 상점 구매는 줍기와 같은 계획·쿼리다(goldDelta가 음수, L4)
		kindName = op.kind == ItemOpKind::ShopBuy ? "ShopBuy" : "Pickup";
		if (op.fills.size() > 1 || op.newCounts.size() > 1)
		{
			// 스택 둘 이상·새 행 둘 이상(드묾)은 지급과 같은 조립식 쿼리로 한다.
			built = DbQueries::BuildItemGive(op);
			query = built.c_str();
			break;
		}
		if (!op.fills.empty()) { fillDbId = op.fills[0].itemDbId; fillExpect = op.fills[0].expectCount; fillAdd = op.fills[0].add; }
		if (!op.newCounts.empty()) { newCount = op.newCounts[0]; newSlot = op.newSlots[0]; }
		dbConn->BindParam(3, &op.itemId, &paramLen[2]);
		dbConn->BindParam(4, &fillDbId, &paramLen[3]);
		dbConn->BindParam(5, &fillExpect, &paramLen[4]);
		dbConn->BindParam(6, &fillAdd, &paramLen[5]);
		dbConn->BindParam(7, &newCount, &paramLen[6]);
		dbConn->BindParam(8, &newSlot, &paramLen[7]);
		dbConn->BindParam(9, &op.goldDelta, &paramLen[8]);
		dbConn->BindParam(10, &op.goldMax, &paramLen[9]);
		query = DbQueries::ItemPickup.c_str();
		break;
	case ItemOpKind::Discard:
		kindName = "Discard";
		dbConn->BindParam(3, &op.discardDbId, &paramLen[2]);
		dbConn->BindParam(4, &op.discardSlot, &paramLen[3]);
		dbConn->BindParam(5, &op.discardCount, &paramLen[4]);
		query = DbQueries::ItemDiscard.c_str();
		break;
	case ItemOpKind::ShopSell:
		kindName = "ShopSell";
		dbConn->BindParam(3, &op.sellDbId, &paramLen[2]);
		dbConn->BindParam(4, &op.sellExpectCount, &paramLen[3]);
		dbConn->BindParam(5, &op.sellCount, &paramLen[4]);
		dbConn->BindParam(6, &op.goldDelta, &paramLen[5]);
		dbConn->BindParam(7, &op.goldMax, &paramLen[6]);
		query = DbQueries::ItemShopSell.c_str();
		break;
	case ItemOpKind::Use:
		kindName = "Use";
		dbConn->BindParam(3, &op.useDbId, &paramLen[2]);
		dbConn->BindParam(4, &op.useExpectCount, &paramLen[3]);
		query = DbQueries::ItemUse.c_str();
		break;
	case ItemOpKind::Trade:
		kindName = "Trade";
		tradeMoves = DbQueries::TradeMovesJson(op);
		dbConn->BindParam(3, &op.tradeOtherUID, &paramLen[2]);
		dbConn->BindParam(4, &op.tradeGoldA, &paramLen[3]);
		dbConn->BindParam(5, &op.tradeGoldB, &paramLen[4]);
		dbConn->BindParam(6, &op.goldMax, &paramLen[5]);
		dbConn->BindParam(7, tradeMoves.c_str(), DbQueries::TRADE_MOVES_MAX_CHARS, &paramLen[6]);
		query = DbQueries::ItemTrade.c_str();
		break;
	case ItemOpKind::Give:
		kindName = "Give";
		built = DbQueries::BuildItemGive(op);
		query = built.c_str();
		break;
	case ItemOpKind::LoginFix:
		kindName = "LoginFix";
		built = DbQueries::BuildItemLoginFix(op);
		query = built.c_str();
		break;
	case ItemOpKind::AuctionRegister:
		kindName = "AuctionRegister";
		dbConn->BindParam(3, &op.auctionDbId, &paramLen[2]);
		dbConn->BindParam(4, &op.auctionExpectCount, &paramLen[3]);
		dbConn->BindParam(5, &op.auctionCount, &paramLen[4]);
		dbConn->BindParam(6, &op.auctionSlot, &paramLen[5]);
		dbConn->BindParam(7, &op.itemId, &paramLen[6]);
		dbConn->BindParam(8, &op.auctionUnitPrice, &paramLen[7]);
		dbConn->BindParam(9, &op.auctionDurationSec, &paramLen[8]);
		query = DbQueries::AuctionRegister.c_str();
		break;
	case ItemOpKind::AuctionBuy:
		kindName = "AuctionBuy";
		dbConn->BindParam(3, &op.listingId, &paramLen[2]);
		dbConn->BindParam(4, &op.auctionBuyCount, &paramLen[3]);
		query = DbQueries::AuctionBuy.c_str();
		break;
	case ItemOpKind::AuctionCancel:
		kindName = "AuctionCancel";
		dbConn->BindParam(3, &op.listingId, &paramLen[2]);
		query = DbQueries::AuctionCancel.c_str();
		break;
	case ItemOpKind::MailClaim:
	{
		// 받을 수 없는 사유(없는 우편·칸 없음·골드 상한)는 쿼리가 판단해 AuctionResult 값으로 돌려준다. 값만 넣어 한 번 만든다.
		static const wstring mailClaimQuery = DbQueries::BuildMailClaim(
			Protocol::AUCTION_RESULT_NO_MAIL, Protocol::AUCTION_RESULT_INVENTORY_FULL, Protocol::AUCTION_RESULT_GOLD_FULL);
		kindName = "MailClaim";
		dbConn->BindParam(3, &op.mailId, &paramLen[2]);
		dbConn->BindParam(4, &op.claimSlot, &paramLen[3]);
		dbConn->BindParam(5, &op.goldMax, &paramLen[4]);
		query = mailClaimQuery.c_str();
		break;
	}
	case ItemOpKind::QuestAccept:
		kindName = "QuestAccept";
		dbConn->BindParam(3, &op.questId, &paramLen[2]);
		query = DbQueries::QuestAccept.c_str();
		break;
	case ItemOpKind::QuestComplete:
		kindName = "QuestComplete";
		built = DbQueries::BuildQuestComplete(op);
		query = built.c_str();
		break;
	}

	const long long startUs = Metrics::NowUs();
	DB_ItemOpResult result = RunItemQuery(dbConn, query, kindName, playerUID, op.forceFail);
	Metrics::ItemOpExecUsByKind[static_cast<int>(op.kind)].Add(Metrics::NowUs() - startUs);
	_dbConnectionPool->Push(dbConn);
	return result;
}

DB_ItemOpResult DatabaseWorker::RunItemQuery(DbConnection* dbConn, const wchar_t* query, const char* kindName, int64_t playerUID, bool forceFail)
{
	// 결과 행: Ok, Kind(0 상태 · 1 새 ItemDbId · 2·3 골드 잔액 · 4~9 경매), V  (DbQueries.h "아이템 트랜잭션")
	int32_t outOk = 0;
	int32_t outKind = 0;
	int64_t outValue = 0;
	SQLLEN colLen[3] = { 0 };
	// 묶지 못한 채 실행하면 커밋됐어도 Ok가 0으로 남아 롤백으로 잘못 본다
	const bool bound = dbConn->BindCol(1, &outOk, &colLen[0]) && dbConn->BindCol(2, &outKind, &colLen[1]) && dbConn->BindCol(3, &outValue, &colLen[2]);

	// 시험용: 실행을 일부러 늦춘다([Debug] DbSaveDelayMs — 결과 도착 전 접속 해제·빠른 재접속 시험)
	if (GServerConfig.dbSaveDelayMs > 0) ::Sleep(GServerConfig.dbSaveDelayMs);

	DB_ItemOpResult result;
	bool sawStatus = false;   // 성공 상태 행(Ok 1, Kind 0)을 읽었다
	bool sawFail = false;
	int64_t errorCode = 0;

	const long long startUs = Metrics::NowUs();
	const bool executed = bound && query != nullptr && dbConn->Execute(query);
	bool readAll = false;   // 결과 행을 오류 없이 끝까지 읽었다
	if (executed)
	{
		// 끝까지 읽는다(중간에 멈추면 배치의 나머지 결과가 연결에 남는다).
		RowReader rows(*dbConn, kindName);
		while (rows.Next())
		{
			if (outOk != 1)
			{
				sawFail = true;
				// Kind 9 = 쿼리가 알려 준 거부 사유(수령: 없는 우편·칸 없음·골드 상한). 그 밖은 오류 번호(0 = 조건 불일치)
				if (outKind == 9) result.auctionResult = static_cast<int32_t>(outValue);
				else errorCode = outValue;
				continue;
			}
			if (outKind == 0) sawStatus = true;
			else if (outKind == 1) result.newDbIds.push_back(outValue);
			else if (outKind == 2) result.gold = outValue;
			else if (outKind == 3) result.gold2 = outValue;
			else if (outKind == 4) result.listingId = outValue;
			else if (outKind == 5) result.claimDbId = outValue;
			else if (outKind == 6) result.claimItemId = static_cast<int32_t>(outValue);
			else if (outKind == 7) result.claimCount = static_cast<int32_t>(outValue);
			else if (outKind == 8) result.expiredIds.push_back(outValue);
			else if (outKind == 10) result.auctionRemain = outValue;
		}
		readAll = !rows.Failed();
	}
	dbConn->Unbind();   // 오류로 멈췄으면 읽지 않은 결과가 남아 있고, 묶은 변수는 이 함수와 함께 사라진다
	const long long endUs = Metrics::NowUs();

	// 성공 상태 행을 읽고 나머지 행도 끝까지 읽었을 때만 성공이다. 중간에 끊기면 새 행 번호·잔액·남은 수량이 빠진다.
	result.committed = sawStatus && !sawFail;
	result.success = result.committed && readAll;
	// 실패 행(Ok 0)을 읽었으면 롤백이 확인된 실패다. 실행 오류·읽기 오류이거나 상태 행이 없으면 COMMIT 여부나 바뀐 값을 알 수 없다.
	result.unknown = !result.success && !sawFail;
	if (!result.success)
	{
		result.newDbIds.clear();
		result.gold = -1;
		result.gold2 = -1;
		result.listingId = 0;
		result.auctionRemain = 0;
		result.claimDbId = 0;
		result.claimItemId = 0;
		result.claimCount = 0;
		result.expiredIds.clear();
		if (forceFail)
			LOG_DEBUG("DB", "아이템 작업 강제 롤백 (PlayerId {}, {})", playerUID, kindName);
		else if (result.auctionResult != 0)
			LOG_DEBUG("DB", "아이템 작업 거부 (PlayerId {}, {}, 사유 {})", playerUID, kindName, result.auctionResult);
		else
			LOG_ERROR("DB", "아이템 작업 실패 (PlayerId {}, {}, 결과 불명 {}, 오류 번호 {} — 결과 불명이 아니고 0이면 조건 불일치로 롤백)", playerUID, kindName, result.unknown, errorCode);
	}
	else
	{
		result.auctionResult = 0;
	}

	Metrics::ItemOpExecUs.Add(endUs - startUs);   // DB 실행 시간
	return result;
}

void DatabaseWorker::ExecAuctionExpire(vector<int64_t> listingIds)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	// 공통 파라미터(1 PlayerId, 2 Fail)는 틀이 요구하므로 0으로 넣는다. 만료는 요청한 플레이어가 없다.
	int64_t noPlayer = 0;
	int32_t noFail = 0;
	SQLLEN paramLen[2] = { 0 };
	dbConn->BindParam(1, &noPlayer, &paramLen[0]);
	dbConn->BindParam(2, &noFail, &paramLen[1]);

	const wstring query = DbQueries::BuildAuctionExpire(listingIds);
	DB_ItemOpResult result = RunItemQuery(dbConn, query.c_str(), "AuctionExpire", 0, false);
	_dbConnectionPool->Push(dbConn);

	GAuction->PushJob(&AuctionService::OnExpireDone, listingIds, result);
}

bool DatabaseWorker::ReadListings(DbConnection* dbConn, int64_t sellerUID, vector<DB_AuctionListing>& out)
{
	dbConn->Unbind();

	SQLLEN paramLen = 0;
	if (sellerUID != 0)
		dbConn->BindParam(1, &sellerUID, &paramLen);

	DB_AuctionListing row;
	SQLLEN colLen[6] = { 0 };
	dbConn->BindCol(1, &row.listingId, &colLen[0]);
	dbConn->BindCol(2, &row.sellerUID, &colLen[1]);
	dbConn->BindCol(3, &row.itemId, &colLen[2]);
	dbConn->BindCol(4, &row.count, &colLen[3]);
	dbConn->BindCol(5, &row.unitPrice, &colLen[4]);
	dbConn->BindCol(6, &row.remainSec, &colLen[5]);

	bool read = dbConn->Execute(sellerUID != 0 ? DbQueries::SelectSellerListings : DbQueries::SelectActiveListings);
	if (read)
	{
		RowReader rows(*dbConn, sellerUID != 0 ? "SellerListings" : "ActiveListings");
		while (rows.Next())
			out.push_back(row);
		read = !rows.Failed();
	}
	dbConn->Unbind();
	return read;
}

void DatabaseWorker::ReadSellerListings(int64_t sellerUID)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	vector<DB_AuctionListing> rows;
	const bool read = ReadListings(dbConn, sellerUID, rows);
	_dbConnectionPool->Push(dbConn);

	GAuction->PushJob(&AuctionService::OnSellerRead, sellerUID, rows, read);
}

void DatabaseWorker::ReadListingState(int64_t listingId)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	SQLLEN paramLen = 0;
	dbConn->BindParam(1, &listingId, &paramLen);
	int32_t outState = 0;
	int32_t outCount = 0;
	SQLLEN colLen[2] = { 0 };
	dbConn->BindCol(1, &outState, &colLen[0]);
	dbConn->BindCol(2, &outCount, &colLen[1]);

	// -1 = 읽지 못함, 0 = 없는 등록, 그 밖 = Auction_Listing.State. count = 남은 수량(D-281 — 결과를 알 수 없는 부분 구매 뒤 맞춤)
	int state = -1;
	int count = 0;
	if (dbConn->Execute(DbQueries::SelectListingState))
	{
		RowReader rows(*dbConn, "ListingState");
		if (rows.Next()) { state = outState; count = outCount; }
		else if (!rows.Failed()) state = 0;
	}
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);

	GAuction->PushJob(&AuctionService::OnListingVerified, listingId, state, count);
}

void DatabaseWorker::ReadMail(shared_ptr<GameSession> session, int64_t playerUID, int limit)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	SQLLEN paramLen = 0;
	dbConn->BindParam(1, &playerUID, &paramLen);

	DB_MailRow row;
	SQLLEN colLen[6] = { 0 };
	dbConn->BindCol(1, &row.mailId, &colLen[0]);
	dbConn->BindCol(2, &row.kind, &colLen[1]);
	dbConn->BindCol(3, &row.gold, &colLen[2]);
	dbConn->BindCol(4, &row.itemId, &colLen[3]);
	dbConn->BindCol(5, &row.count, &colLen[4]);
	dbConn->BindCol(6, &row.listingId, &colLen[5]);

	// 시험용: 실행을 일부러 늦춘다([Debug] DbSaveDelayMs — 경매 혼잡 기준 시험)
	if (GServerConfig.dbSaveDelayMs > 0) ::Sleep(GServerConfig.dbSaveDelayMs);

	// 보여 줄 수보다 한 건 더 읽어 "더 있음"을 안다.
	vector<DB_MailRow> rows;
	const wstring query = DbQueries::BuildSelectMail(limit + 1);
	bool read = dbConn->Execute(query.c_str());
	if (read)
	{
		RowReader reader(*dbConn, "Mail");
		while (reader.Next())
			rows.push_back(row);
		read = !reader.Failed();
	}
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);

	bool more = false;
	if (static_cast<int>(rows.size()) > limit)
	{
		more = true;
		rows.resize(limit);
	}
	GAuction->PushJob(&AuctionService::OnMailRead, session, playerUID, rows, more, read);
}

void DatabaseWorker::SaveQuickSlots(shared_ptr<Room> room, shared_ptr<Player> player, int64_t playerUID, QuickSlotArray slots)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	// 파라미터: 1~5 칸별 ItemId, 6·7 PlayerId (DbQueries::SaveQuickSlots)
	SQLLEN len[QUICK_SLOT_COUNT + 2] = { 0 };
	for (int i = 0; i < QUICK_SLOT_COUNT; ++i)
		dbConn->BindParam(1 + i, &slots[i], &len[i]);
	dbConn->BindParam(QUICK_SLOT_COUNT + 1, &playerUID, &len[QUICK_SLOT_COUNT]);
	dbConn->BindParam(QUICK_SLOT_COUNT + 2, &playerUID, &len[QUICK_SLOT_COUNT + 1]);

	if (GServerConfig.dbSaveDelayMs > 0) ::Sleep(GServerConfig.dbSaveDelayMs);

	const bool success = !TakeSaveFail() && dbConn->Execute(DbQueries::SaveQuickSlots);
	_dbConnectionPool->Push(dbConn);
	if (!success)
		LOG_ERROR("DB", "액티브 칸 저장 실패 (PlayerId {}, 칸 {} {} {} {} {})", playerUID, slots[0], slots[1], slots[2], slots[3], slots[4]);

	room->PushJob(&RoomSaves::OnQuickSlotsSaved, player, slots, success);
}

void DatabaseWorker::SaveKickLog(int64_t accountUID, int64_t playerUID, KickLogReason reason, string detail)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();
	int32_t paramReason = static_cast<int32_t>(reason);
	const wstring paramDetail = Utils::UTF8ToWString(detail).substr(0, 200);   // Player_Kick_Log.Detail nvarchar(200)
	SQLLEN paramLen[4] = { 0 };
	const bool ok = dbConn->BindParam(1, &accountUID, &paramLen[0]) && dbConn->BindParam(2, &playerUID, &paramLen[1]) &&
		dbConn->BindParam(3, &paramReason, &paramLen[2]) && dbConn->BindParam(4, paramDetail.c_str(), &paramLen[3]) &&
		dbConn->Execute(DbQueries::InsertKickLog);
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);
	if (!ok)
		LOG_ERROR("DB", "추방 기록 저장 실패 (AccountId {}, PlayerId {}, Reason {}, {})", accountUID, playerUID, paramReason, detail);
}

void DatabaseWorker::SaveQuestProgress(shared_ptr<Room> room, shared_ptr<Player> player, int64_t playerUID, QuestProgressList progress)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();

	if (GServerConfig.dbSaveDelayMs > 0) ::Sleep(GServerConfig.dbSaveDelayMs);

	// 퀘스트마다 한 문장(DbQueries::UpdateQuestProgress — 파라미터: 1 Progress, 2 PlayerId, 3 QuestId, 4 Progress).
	// 결과 집합 1행(바뀐 행 수)을 읽었으면 성공이다 — 0행(그 사이 완료됨)도 성공.
	bool success = true;
	for (const auto& [questId, questProgress] : progress)
	{
		dbConn->Unbind();
		int32_t paramQuestId = questId;
		int32_t paramProgress = questProgress;
		int64_t paramPlayerUID = playerUID;
		SQLLEN paramLen[4] = { 0 };
		dbConn->BindParam(1, &paramProgress, &paramLen[0]);
		dbConn->BindParam(2, &paramPlayerUID, &paramLen[1]);
		dbConn->BindParam(3, &paramQuestId, &paramLen[2]);
		dbConn->BindParam(4, &paramProgress, &paramLen[3]);
		int32_t outRows = 0;
		SQLLEN colLen = 0;
		dbConn->BindCol(1, &outRows, &colLen);

		bool saved = false;
		if (!TakeSaveFail() && dbConn->Execute(DbQueries::UpdateQuestProgress))
		{
			// 끝까지 읽는다(결과가 연결에 남지 않게).
			while (dbConn->Fetch() == FetchResult::Row)
				saved = true;
		}
		if (!saved)
		{
			success = false;
			LOG_ERROR("DB", "퀘스트 진행 저장 실패 (PlayerId {}, QuestId {}, Progress {})", playerUID, questId, questProgress);
		}
	}
	dbConn->Unbind();
	_dbConnectionPool->Push(dbConn);

	if (!success)
		Metrics::QuestSaveFailed.fetch_add(1);

	room->PushJob(&RoomQuest::OnQuestSaved, player, progress, success);
}

void DatabaseWorker::SavePlayerProgress(shared_ptr<Room> room, shared_ptr<Player> player, int64_t playerUID, DB_PlayerProgress progress, long long requestUs)
{
	DbConnection* dbConn = _dbConnectionPool->Pop();
	dbConn->Unbind();

	int32_t maxLevel = DataManager::GetPlayerMaxLevel();
	SQLLEN len[5] = { 0 };
	dbConn->BindParam(1, &progress.level, &len[0]);
	dbConn->BindParam(2, &progress.exp, &len[1]);
	dbConn->BindParam(3, &progress.hp, &len[2]);
	dbConn->BindParam(4, &playerUID, &len[3]);
	dbConn->BindParam(5, &maxLevel, &len[4]);
	int32_t changedRows = 0;
	SQLLEN colLen = 0;
	dbConn->BindCol(1, &changedRows, &colLen);

	if (GServerConfig.dbSaveDelayMs > 0) ::Sleep(GServerConfig.dbSaveDelayMs);

	const long long startUs = Metrics::NowUs();
	bool readRow = false;
	if (!TakeSaveFail() && dbConn->Execute(DbQueries::UpdatePlayerProgress))
	{
		// 끝까지 읽는다(결과가 연결에 남지 않게).
		while (dbConn->Fetch() == FetchResult::Row)
			readRow = true;
	}
	dbConn->Unbind();
	const long long endUs = Metrics::NowUs();
	_dbConnectionPool->Push(dbConn);

	Metrics::ProgressSaveExecUs.Add(endUs - startUs);        // DB 실행 시간
	Metrics::ProgressSaveTotalUs.Add(endUs - requestUs);     // 요청(주기·퇴장) → 저장 완료 (큐 대기 포함)
	const ProgressSaveResult result = !readRow ? ProgressSaveResult::Failed : changedRows > 0 ? ProgressSaveResult::Saved : ProgressSaveResult::Behind;
	if (result == ProgressSaveResult::Failed)
	{
		Metrics::ProgressSaveFailed.fetch_add(1);
		LOG_ERROR("DB", "진행 상황 저장 실패 (PlayerId {}, Level {}, Exp {}, Hp {})", playerUID, progress.level, progress.exp, progress.hp);
	}

	room->PushJob(&RoomSaves::OnProgressSaved, player, progress, result);
}
