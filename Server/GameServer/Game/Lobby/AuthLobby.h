#pragma once
#include "Data/ServerData.h"
#include "Game/Lobby/AccountRules.h"
#include "Job/JobQueue.h"
#include "Job/Timer.h"

extern shared_ptr<Timer> GTimer;

class AuthLobby : public enable_shared_from_this<AuthLobby>
{
public:
	AuthLobby(HANDLE iocpHandle);
	~AuthLobby();

	template<typename... Arguments>
	void PushJob(void(AuthLobby::* memFunc)(Arguments...), Arguments... args)
	{
		_jobQueue->Push(shared_from_this(), memFunc, std::forward<Arguments>(args)...);
	}

	template<typename... Arguments>
	void ReserveJob(DWORD milliseconds, void(AuthLobby::* memFunc)(Arguments...), Arguments... args)
	{
		GTimer->Reserve(milliseconds, _jobQueue, shared_from_this(), memFunc, std::forward<Arguments>(args)...);
	}

public:
	// 로그인 시작(SV1, D-372 — 핸들러가 입력 규칙을 검사한 뒤 부름): 계정 키로 실패 잠금(LOCKED)·진행 중(BUSY)을 보고, 통과하면 시도 번호를 붙여
	// DB 인증(DatabaseWorker::TryLogin)을 넣는다. 같은 계정의 비밀번호 확인은 한 번에 1건이다.
	// 더미 봇(서버가 [Debug] AllowDummyLogin일 때 치환한 공용 계정)은 전원이 한 계정이라 잠금·진행 표를 건너뛴다.
	void BeginLogin(shared_ptr<GameSession> session, string accountId, string accountPw, bool isDummy);
	// 인증 결과(DB 스레드가 보냄): 시도 번호가 맞으면 진행 표시를 풀고 틀린 비밀번호를 센다(연결이 끊겼어도 센다). 실패면 응답한다.
	// 성공이면 로비가 캐릭터 조회를 낸다(StartLoad) — 캐릭터 조회는 언제나 로비가 내서, 계정마다 어느 조회가 입장을 정할지 로비가 안다.
	void OnAuthDone(shared_ptr<GameSession> session, string accountKey, uint64_t attempt, Protocol::LoginResult result, int64_t accountUID);
	// 캐릭터 조회 결과(DatabaseWorker::LoadPlayer). loadId = 로비가 낸 조회 번호(더미 0). readStartUs = DB 스레드가 읽기 시작한 시각.
	// 그 계정의 지금 유효한 조회(_currentLoad)가 아니면 입장하지 않는다. 유효한 조회라도 이전 접속 저장이 끝나기 전에 읽었으면 다시 읽는다.
	void OnLoginSuccess(shared_ptr<GameSession> session, DB_PlayerInfo info, DB_PlayerData data, uint64_t loadId, long long readStartUs);
	// 캐릭터 조회 실패. 판정은 OnLoginSuccess와 같다(유효한 조회의 실패만 SERVER_ERROR로 응답).
	void OnLoadFailed(shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId, long long readStartUs);
	void OnLoginFailed(shared_ptr<GameSession> session, Protocol::LoginResult result);
	// 가입 시작(핸들러가 입력 규칙을 검사한 뒤 부름): 이 연결의 진행 중 1건과 DB 줄 밀림을 보고 DatabaseWorker::TrySignUP을 넣는다.
	void BeginSignUp(shared_ptr<GameSession> session, string accountId, string accountPw, int playerType);
	// 가입 DB 작업이 끝났다: 진행 표시를 풀고 응답한다. TrySignUP이 끝나는 모든 길이 이 함수로 온다.
	void OnSignUpDone(shared_ptr<GameSession> session, bool success, bool idTaken);
	// 가입 결과 응답. tryLater = 밀림·진행 중이라 받지 않음.
	void OnSignUpResult(shared_ptr<GameSession> session, bool success, bool idTaken, bool tryLater);

	// 끊긴 플레이어의 퇴장 처리와 진행 중이던 DB 작업이 모두 끝났다(A2.7). 접속 목록에서 빼고, 기다리던 로그인이 있으면 DB 조회부터 다시 한다.
	// sessionId가 목록 항목과 같을 때만 뺀다 — 신호가 두 번 오거나 늦게 와도 새 접속의 항목을 지우지 않는다.
	// 보내는 곳: GameSession::HandlePlayerGone(방에 들어가기 전), RoomSaves::NotifyClosedIfDone(그 밖 전부).
	void OnPlayerClosed(int64_t playerUID, int sessionId);

	// 유휴 세션 검사(A5.0, D-220)를 시작한다: IDLE_CHECK_INTERVAL_MS마다 [Network] IdleTimeoutSec 동안 수신이 없던 연결을 끊는다.
	// 서버 시작 때 한 번 부른다. IdleTimeoutSec이 0이면 아무것도 하지 않는다.
	void StartIdleCheck(weak_ptr<class ServerService> service);

	// 접속 받기 멈춤 검사(SV10)를 시작한다: ACCEPT_STALL_CHECK_INTERVAL_MS마다 받기가 멈춰 있으면 다시 건다(ServerService::RetryAcceptIfStalled).
	// 서버 시작 때 한 번 부른다. 유휴 검사와 달리 설정과 상관없이 항상 돈다.
	void StartAcceptStallCheck(weak_ptr<class ServerService> service);

private:
	// 새 인증·가입을 DB에 넣어도 되는가(이 연결의 진행 중 1건, DB 줄 밀림). true면 진행 표시를 켠 것이라, 끝난 곳(OnAuthDone·OnSignUpDone)이 반드시 푼다.
	bool TryBeginAuth(GameSession& session);

	// 접속 중 캐릭터 목록(A2.7, D-158). 로비 잡 안에서만 읽고 쓴다. 더미 봇(전원이 한 캐릭터)은 넣지 않는다.
	struct OnlineEntry
	{
		int sessionId = 0;               // 이 캐릭터로 로그인한 세션 (세션 id는 Listener::SESSION_ID_LAST까지 차례로 주고 1로 돌아가므로 접속 중에는 겹치지 않는다)
		int64_t accountUID = 0;          // 이 캐릭터의 계정(계정당 캐릭터 1개) — 목록에서 빠진 시각을 계정으로 남긴다
		weak_ptr<GameSession> session;
		bool closing = false;            // 새 로그인이 와서 끊었고, 퇴장·마지막 저장이 끝나기를 기다리는 중

		// 대기 중인 로그인 (캐릭터당 1건). 인증은 끝났으므로 비밀번호는 두지 않고, 대기가 끝나면 계정 번호로 캐릭터만 다시 읽는다(SV1).
		shared_ptr<GameSession> waiter;
		int64_t waiterAccountUID = 0;
		uint64_t waiterLoadId = 0;       // 대기자를 여기 세운 조회 번호 — 그 세션의 마지막 조회가 아직 이것이면 응답할 로그인이 남아 있다
		uint64_t waitSerial = 0;         // 시간 초과 잡이 자기 대기인지 확인하는 번호
	};

	// 목록에 있는 캐릭터로 새 로그인이 왔다: 기존 접속을 끊고(처음 한 번) 이 로그인을 대기시킨다.
	void HoldLogin(int64_t playerUID, OnlineEntry& entry, shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId);
	// 목록에서 빼고, 대기 중인 로그인이 있으면 캐릭터 읽기부터 다시 실행한다.
	void RemoveOnline(int64_t playerUID);

	// 예약 잡: 실행될 때 아직 같은 대기·같은 접속인지 다시 확인한다.
	void OnLoginWaitTimeout(int64_t playerUID, uint64_t waitSerial);
	void OnCloseForce(int64_t playerUID, int sessionId);

	// 예약 잡: 유휴 세션을 끊고 자신을 다시 예약한다.
	void CheckIdleSessions();
	// 예약 잡: 접속 받기가 멈춰 있으면 다시 걸고 자신을 다시 예약한다.
	void CheckAcceptStall();

private:
	static constexpr DWORD IDLE_CHECK_INTERVAL_MS = 5000;
	static constexpr DWORD ACCEPT_STALL_CHECK_INTERVAL_MS = 1000;
	weak_ptr<class ServerService> _service;
	shared_ptr<JobQueue> _jobQueue;
	unordered_map<int64_t, OnlineEntry> _online;
	uint64_t _waitSerial = 0;
	LoginGuardTable _loginGuard;   // 계정별 비밀번호 확인 진행·실패 잠금(SV1). 로비 잡 안에서만
	// ---- 입장 판정(SV1 사후 검토) ----
	// 계정 번호 → 그 계정의 입장을 정할 캐릭터 조회 한 건(가장 최근에 로비가 낸 것). 같은 계정의 다른 조회 결과는 입장·응답을 정하지 않는다.
	// 인증 성공(OnAuthDone)과 이전 접속 저장 완료(RemoveOnline)·저장 전 값 재조회 때 바뀌고, 입장·실패 응답·끊김으로 끝나면 지운다.
	// 중복 접속 대기 중(HoldLogin)에는 남겨 두어, 저장이 끝났을 때 대기자가 아직 그 계정의 최신 로그인인지 본다.
	struct CurrentLoad { uint64_t loadId = 0; int sessionId = 0; };
	unordered_map<int64_t, CurrentLoad> _currentLoad;
	// 세션 id → 그 세션이 마지막으로 낸 조회 번호. 아직 응답하지 않은 로그인만 남는다(응답·입장하면 지움).
	// DB 스레드가 여러 개라 결과 순서가 바뀔 수 있으므로, 세션마다 이 번호의 결과(또는 대기 끝)만 응답해 한 로그인에 응답이 한 번만 가게 한다.
	unordered_map<int, uint64_t> _sessionLoad;
	uint64_t _loadSerial = 0;
	// 계정 번호 → 그 캐릭터의 이전 접속이 목록에서 빠진(마지막 저장이 끝난) 시각. 이보다 먼저 읽기 시작한 조회로는 입장하지 않는다.
	// 입장하면 지우고, 오래된 항목은 RemoveOnline이 정리한다.
	// 알려진 한계: OnCloseForce(저장이 LoginCloseForceSec 안에 끝나지 않은 사고)로 뺀 경우 그 시각은 실제 저장 완료가 아니다(기존 강제 제거 정책).
	unordered_map<int64_t, long long> _closedAtUs;

	// 이 세션으로 그 계정의 캐릭터 조회를 새로 낸다 — 이 조회가 그 계정의 유효한 조회가 된다(앞의 조회 결과는 입장을 정하지 못함).
	void StartLoad(const shared_ptr<GameSession>& session, int64_t accountUID);
	// 조회 결과가 그 계정의 유효한 조회의 것인지. 아니면 여기서 끝낸다: 이미 입장했거나 같은 세션의 더 새 조회가 있으면 조용히 버리고,
	// 다른 세션이 더 새로 인증해 밀려났으면 BUSY를 한 번 보낸다. 더미(loadId 0)는 항상 true.
	bool IsCurrentLoad(const shared_ptr<GameSession>& session, int64_t accountUID, uint64_t loadId);
	// 그 조회의 로그인을 끝낸다(응답·입장·포기): 두 표에서 그 번호일 때만 지운다.
	void EndLoad(int64_t accountUID, int sessionId, uint64_t loadId);
	// 대기자의 로그인이 아직 응답을 기다리는지: 그 세션의 마지막 조회가 대기자를 세운 조회일 때만(재인증 조회가 이미 응답했으면 false)
	bool IsWaiterPending(const OnlineEntry& entry) const;
	// 유효한 조회가 이전 접속 저장 전에 읽기 시작했는지
	bool ReadBeforeClose(int64_t accountUID, long long readStartUs) const;
};

