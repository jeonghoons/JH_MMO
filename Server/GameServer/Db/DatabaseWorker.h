#pragma once
#include "Data/ServerData.h"
#include "Db/DbConnectionPool.h"
#include "Db/DbWaitEstimate.h"
#include <concurrent_queue.h>
#include "Utils/ConcurrentQueue.h"
#include "Job/Job.h"

class DatabaseWorker : public enable_shared_from_this<DatabaseWorker>
{
public:
	DatabaseWorker(HANDLE iocpHandle, int num_connections, const wstring& connectionString);
	~DatabaseWorker();
	// DB 스레드를 멈추고 기다린다(CC3). 큐에 남은 작업은 실행한 뒤 멈춘다. 두 번 불러도 된다.
	void Stop();
	
public:
	void Run();

	template<typename... Arguments>
	void PushDbJob(void(DatabaseWorker::* memFunc)(Arguments...), Arguments... args)
	{
		shared_ptr<Job> job = make_shared<Job>(shared_from_this(), memFunc, std::forward<Arguments>(args)...);
		// DB 큐 대기·길이 지표(A5.4b) — Run이 꺼낼 때 대기 시간을 잰다
		job->_enqueueUs = chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now().time_since_epoch()).count();
		OnJobPushed();
		_dbJobQueue.Push(job);
	}

	// 플레이어의 새 요청을 줄에 넣어도 되는가. 예상 대기가 ServerConfig MaxQueueWaitMs를 넘으면 false — 부른 쪽이 "잠시 뒤에 다시"로 거부한다.
	// 이미 받은 일의 뒷부분(저장·합의된 거래·캐릭터 조회·복구 읽기·추방 기록)은 이 함수를 보지 않고 넣는다. 어느 스레드에서 불러도 된다.
	bool AcceptsNewRequest() const;

	// 로그인(SV1): 인증 행을 읽고 연결을 돌려준 뒤 비밀번호 해시를 검증한다. 결과는 로비 AuthLobby::OnAuthDone(accountKey·attempt는 로비가
	// 준 그대로 돌려줌 — 진행 표시·실패 잠금). 맞으면 로비가 LoadPlayer를 낸다. 더미 봇은 accountKey 빈 값·attempt 0.
	void TryLogin(shared_ptr<GameSession> session, string recvId, string recvPw, string accountKey, uint64_t attempt);
	// 캐릭터·아이템·퀘스트를 읽어 AuthLobby::OnLoginSuccess로 보낸다(실패면 OnLoginFailed). 비밀번호는 보지 않는다 —
	// 인증이 끝난 뒤(TryLogin)와 중복 접속 대기가 끝난 뒤(AuthLobby::RemoveOnline) 부른다.
	// loadId = 로비가 낸 조회 번호(AuthLobby::StartLoad, 더미 0) — 그대로 OnLoginSuccess·OnLoadFailed에 넘긴다. 로비만 부른다.
	void LoadPlayer(shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId);
	// 로그인에 성공한 계정의 해시를 지금 반복 횟수로 다시 저장한다(TryLogin 안에서만 — D-374 전 계정을 차례로 바꿈). 실패하면 경고만.
	void RehashPassword(int64_t accountUID, const string& password, int32_t oldIterations);
	void TrySignUP(shared_ptr<GameSession> session, string recvId, string recvPw, int playerType);


	// 아이템 작업 하나를 한 트랜잭션으로 실행한다(A3.3, D-153). 끝나면 room 잡(RoomItems::OnItemOpDone)으로 작업과 결과를 돌려준다.
	// 플레이어당 동시에 하나만 보내므로(Player::itemOp) 같은 플레이어의 작업 순서가 뒤바뀌지 않는다.
	void ExecItemOp(shared_ptr<class Room> room, shared_ptr<class Player> player, DB_ItemOp op);

	// ---- 경매장(A4.3) ----
	// 등록·구매·취소 한 건을 한 트랜잭션으로 실행한다. ExecItemOp와 같되 결과를 경매 서비스(AuctionService::OnOpDone)로 돌려준다
	// — 서비스가 목록을 갱신한 뒤 RoomItems::OnItemOpDone으로 넘긴다.
	void ExecAuctionOp(shared_ptr<class Room> room, shared_ptr<class Player> player, DB_ItemOp op);
	// 기간이 지난 등록 묶음을 한 트랜잭션으로 만료 처리한다(아이템은 판매자 수령함으로). 결과는 AuctionService::OnExpireDone.
	void ExecAuctionExpire(vector<int64_t> listingIds);
	// 수령함을 오래된 것부터 limit건 읽는다(더 있는지 알려고 한 건 더 읽는다). 결과는 AuctionService::OnMailRead.
	void ReadMail(shared_ptr<GameSession> session, int64_t playerUID, int limit);
	// 등록 하나의 State를 읽는다(실패한 구매·취소·만료 뒤 목록을 DB에 맞출 때). 결과는 AuctionService::OnListingVerified.
	void ReadListingState(int64_t listingId);
	// 한 판매자의 판매 중인 등록을 읽는다(결과를 알 수 없는 등록 뒤). 결과는 AuctionService::OnSellerRead.
	void ReadSellerListings(int64_t sellerUID);
	// 서버 시작 때(생성자, DB 스레드를 만들기 전) 읽어 둔 판매 중인 등록 전체. 한 번만 가져간다(AuctionService::Init).
	vector<DB_AuctionListing> TakeInitialAuctionListings() { return std::move(_initialAuctionListings); }

	// 진행 상황(레벨·경험치·HP)을 저장한다(A2.5). 끝나면 room 잡(RoomSaves::OnProgressSaved)으로 저장한 값과 함께 돌아간다.
	// 플레이어당 동시에 하나만 보낸다(RoomSaves::RequestProgressSave).
	void SavePlayerProgress(shared_ptr<class Room> room, shared_ptr<class Player> player, int64_t playerUID, DB_PlayerProgress progress, long long requestUs);
	// 액티브 칸 배치 5칸을 저장한다(A3.6). 끝나면 room 잡(RoomSaves::OnQuickSlotsSaved)으로 저장한 값과 함께 돌아간다.
	// 플레이어당 동시에 하나만 보낸다(RoomSaves::RequestQuickSlotSave).
	void SaveQuickSlots(shared_ptr<class Room> room, shared_ptr<class Player> player, int64_t playerUID, QuickSlotArray slots);
	// 퀘스트 처치 진행을 저장한다(Q1, D-261). 끝나면 room 잡(RoomQuest::OnQuestSaved)으로 저장한 값과 함께 돌아간다.
	// 플레이어당 동시에 하나만 보낸다(RoomQuest::RequestQuestSave). 진행 중이 아닌 퀘스트·더 작은 값은 DB가 건너뛴다(성공으로 본다).
	void SaveQuestProgress(shared_ptr<class Room> room, shared_ptr<class Player> player, int64_t playerUID, QuestProgressList progress);
	// 추방 기록 한 줄을 남긴다(Player_Kick_Log). 결과를 돌려주지 않는다 — 실패하면 오류 로그만. 부르는 곳은 Player::SaveKickLog.
	void SaveKickLog(int64_t accountUID, int64_t playerUID, KickLogReason reason, string detail);

private:
	// DB 큐에 작업을 넣을 때 큐 길이 지표를 올린다(A5.4b — Metrics::DbQueueLen/DbQueueMax).
	void OnJobPushed();
	// DB의 Schema_Version이 DbQueries::DB_SCHEMA_VERSION과 같은지 확인한다. 다르면 이유를 로그에 남기고 false.
	bool CheckSchemaVersion();
	// 아이템 작업 하나를 실행하고 결과를 돌려준다(바인딩 → 실행 → 결과 행 읽기). ExecItemOp·ExecAuctionOp가 쓴다.
	DB_ItemOpResult RunItemOp(DB_ItemOp& op);
	// 아이템 트랜잭션 틀(DbQueries::ItemOpHead/ItemOpTail)의 쿼리를 실행하고 결과 행(Ok, Kind, V)을 읽는다.
	// 파라미터는 부르는 쪽이 미리 바인딩한다. 연결은 돌려놓지 않는다(부르는 쪽이 Push).
	DB_ItemOpResult RunItemQuery(DbConnection* dbConn, const wchar_t* query, const char* kindName, int64_t playerUID, bool forceFail);
	// 로그인의 두 번째 조회(Q1): 그 캐릭터의 Player_Quest 행을 읽는다. 끝까지 읽지 못하면 false(로그인을 거부한다).
	bool ReadPlayerQuests(DbConnection* dbConn, int64_t playerUID, vector<DB_QuestRow>& out);
	// 판매 중인 등록을 읽는다. sellerUID가 0이면 전부, 아니면 그 판매자 것만. 끝까지 읽지 못하면 false.
	bool ReadListings(DbConnection* dbConn, int64_t sellerUID, vector<DB_AuctionListing>& out);

private:
	ConcurrentQ<shared_ptr<Job>> _dbJobQueue;
	DbWaitEstimate _waitEstimate;
	atomic<bool> _stopping = false;
	vector<thread> _threads;
	unique_ptr<DbConnectionPool> _dbConnectionPool;
	vector<DB_AuctionListing> _initialAuctionListings;   // 생성자가 읽어 둔 판매 중인 경매 등록(A4.3)

	HANDLE						_iocpHandle;
};

