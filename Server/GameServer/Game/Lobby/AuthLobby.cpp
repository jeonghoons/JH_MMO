#include "pch.h"
#include "Game/Lobby/AuthLobby.h"
#include "Network/Session.h"
#include "Network/ServerService.h"
#include "Game/Object/Player.h"
#include "Db/DatabaseWorker.h"
#include "Utils/Metrics.h"

extern shared_ptr<DatabaseWorker> GDbWorker;

namespace
{
    // 더미 봇 외형(A5.1, D-294): 모든 더미가 DB의 공용 dummy 캐릭터 하나라 체형·장비가 같으므로, 메모리에서만 무작위로 바꾼다(DB에는 쓰지 않음 —
    // 더미는 장착·아이템 요청이 거부되고 진행 상황도 저장하지 않는다). 시드는 세션 id라 같은 순서로 들어오면 같은 차림이 된다.
    // 후보는 ItemTable에서 슬롯·무기 종류로 모은다(하드코딩 없음).
    void DressDummy(Player& player, int seed)
    {
        static const struct Candidates
        {
            vector<int> armor[5];         // Head~Boots
            vector<int> weapon[3];        // Sword, Bow, TwoHandSword
            vector<int> offhand;
            Candidates()
            {
                for (const auto& [itemId, d] : DataManager::GetItemTable())
                {
                    const int slot = static_cast<int>(d.slot);
                    if (slot >= static_cast<int>(ItemSlot::Head) && slot <= static_cast<int>(ItemSlot::Boots)) armor[slot - 1].push_back(itemId);
                    else if (d.slot == ItemSlot::Offhand) offhand.push_back(itemId);
                    else if (d.slot == ItemSlot::Weapon)
                    {
                        if (d.weaponType == WeaponType::Sword) weapon[0].push_back(itemId);
                        else if (d.weaponType == WeaponType::Bow) weapon[1].push_back(itemId);
                        else if (d.weaponType == WeaponType::TwoHandSword) weapon[2].push_back(itemId);
                    }
                }
            }
        } candidates;

        mt19937 rng(static_cast<uint32_t>(seed) * 2654435761u + 12345u);
        auto pick = [&rng](const vector<int>& list) { return list.empty() ? 0 : list[uniform_int_distribution<size_t>(0, list.size() - 1)(rng)]; };
        auto chance = [&rng](int percent) { return static_cast<int>(rng() % 100) < percent; };

        player.SetPlayerType(chance(50) ? Protocol::PLAYER_TYPE_FEMALE : Protocol::PLAYER_TYPE_MALE);

        // 방어구 5칸: 칸마다 티어 무작위, 약 15%는 빈칸
        for (int i = 0; i < 5; ++i)
            player.SetEquippedItem(static_cast<Protocol::EquipPart>(i + 1), chance(15) ? 0 : pick(candidates.armor[i]));

        // 무기: 한손검·활·양손검 1/3씩. 방패는 한손검일 때만 50%
        const int weaponKind = static_cast<int>(rng() % 3);
        player.SetEquippedItem(Protocol::EQUIP_PART_WEAPON, pick(candidates.weapon[weaponKind]));
        player.SetEquippedItem(Protocol::EQUIP_PART_OFFHAND, (weaponKind == 0 && chance(50)) ? pick(candidates.offhand) : 0);

        player.RecalcStat();
        player.GetStat().FillHpMp();

        const auto& eq = player.GetInfo().equip_items();
        LOG_DEBUG("Lobby", "더미 {} 외형: 체형 {} 장비 {},{},{},{},{},{},{}", seed, static_cast<int>(player.GetInfo().player_type()),
            eq.Get(0), eq.Get(1), eq.Get(2), eq.Get(3), eq.Get(4), eq.Get(5), eq.Get(6));
    }
}

AuthLobby::AuthLobby(HANDLE iocpHandle) : _jobQueue(make_shared<JobQueue>(iocpHandle))
{
}

AuthLobby::~AuthLobby() = default;

bool AuthLobby::TryBeginAuth(GameSession& session)
{
    if (session.authInFlight || false == GDbWorker->AcceptsNewRequest()) return false;
    session.authInFlight = true;
    return true;
}

void AuthLobby::BeginLogin(shared_ptr<GameSession> session, string accountId, string accountPw, bool isDummy)
{
    // 받은 요청은 연결이 이미 끊겼어도 끝까지 판정하고 센다 — 보내자마자 끊어 실패 집계를 피하지 못하게(응답은 보낼 곳이 없어 새는 정보 없음).
    if (isDummy)
    {
        if (session->IsConnected() == false) return;
        if (false == TryBeginAuth(*session)) { OnLoginFailed(session, Protocol::LOGIN_RESULT_BUSY); return; }
        GDbWorker->PushDbJob(&DatabaseWorker::TryLogin, session, std::move(accountId), std::move(accountPw), string(), uint64_t{ 0 });
        return;
    }

    // 받지 않은 시도는 비밀번호를 보지 않으므로 실패로도 세지 않는다. 계정 표(TryBegin)보다 먼저 봐야 그 계정이 진행 중으로 남지 않는다.
    if (false == TryBeginAuth(*session))
    {
        OnLoginFailed(session, Protocol::LOGIN_RESULT_BUSY);
        return;
    }

    string key = AccountRules::AccountKey(accountId);
    uint64_t attempt = 0;
    switch (_loginGuard.TryBegin(key, ::GetTickCount64(), attempt))
    {
    case LoginGuardTable::BeginResult::Locked:
        session->authInFlight = false;
        OnLoginFailed(session, Protocol::LOGIN_RESULT_LOCKED);
        return;
    case LoginGuardTable::BeginResult::Busy:
        session->authInFlight = false;
        OnLoginFailed(session, Protocol::LOGIN_RESULT_BUSY);
        return;
    case LoginGuardTable::BeginResult::Ok:
        break;
    }
    GDbWorker->PushDbJob(&DatabaseWorker::TryLogin, session, std::move(accountId), std::move(accountPw), std::move(key), attempt);
}

void AuthLobby::OnAuthDone(shared_ptr<GameSession> session, string accountKey, uint64_t attempt, Protocol::LoginResult result, int64_t accountUID)
{
    session->authInFlight = false;

    // 연결 여부를 보기 전에 집계한다 — 응답을 못 받고 끊긴 시도도 틀린 비밀번호면 센다(끊고 다시 시도해 잠금을 피하지 못하게).
    bool counted = true;
    if (attempt != 0)
    {
        const AccountData& rules = DataManager::GetAccount();
        const LoginGuardTable::Outcome outcome =
            result == Protocol::LOGIN_RESULT_SUCCESS ? LoginGuardTable::Outcome::Success :
            result == Protocol::LOGIN_RESULT_WRONG_PASSWORD ? LoginGuardTable::Outcome::WrongPassword :
            LoginGuardTable::Outcome::Other;
        const uint64_t nowMs = ::GetTickCount64();
        counted = _loginGuard.Finish(accountKey, attempt, outcome, nowMs, rules.loginFailLimit, static_cast<uint64_t>(rules.loginLockSec) * 1000);
        if (counted && outcome == LoginGuardTable::Outcome::WrongPassword && _loginGuard.IsLocked(accountKey, nowMs))
        {
            LOG_WARN("Lobby", "계정 {} 비밀번호 {}회 연속 틀림: {}초 동안 로그인을 잠급니다", accountKey, rules.loginFailLimit, rules.loginLockSec);
        }
    }

    if (result != Protocol::LOGIN_RESULT_SUCCESS)
    {
        OnLoginFailed(session, result);
        return;
    }

    // 더미 봇(전원이 한 캐릭터)은 입장 판정 없이 바로 읽는다
    if (attempt == 0)
    {
        GDbWorker->PushDbJob(&DatabaseWorker::LoadPlayer, session, accountUID, uint64_t{ 0 });
        return;
    }
    // 집계가 받아들인 완료(중복·늦은 완료 아님)이고 아직 입장할 수 있는 연결일 때만 캐릭터 조회를 낸다 —
    // 이미 끊긴 새 연결이 살아 있는 대기자의 유효한 조회를 빼앗지 않게.
    if (false == counted || session->IsConnected() == false) return;
    if (session->GetPlayer() != nullptr)
    {
        OnLoginFailed(session, Protocol::LOGIN_RESULT_ALREADY_LOGGED_IN);
        return;
    }
    StartLoad(session, accountUID);
}

void AuthLobby::OnLoginSuccess(shared_ptr<GameSession> session, DB_PlayerInfo info, DB_PlayerData data, uint64_t loadId, long long readStartUs)
{
    const int64_t accountUID = info.accountUID;
    // 입장 판정(SV1): 그 계정의 유효한 조회 결과만 입장·응답을 정한다 — 늦게 돌아온 옛 조회가 새 접속을 끊거나 실패 응답을 섞지 않게.
    if (false == IsCurrentLoad(session, accountUID, loadId)) return;

    // 여기부터 이 조회로 끝나는 곳(입장하지 못함)은 유효한 조회를 지운다
    auto finish = [&]() { EndLoad(accountUID, session->GetId(), loadId); };
    auto fail = [&](Protocol::LoginResult r) { finish(); OnLoginFailed(session, r); };

    if (session->IsConnected() == false)
    {
        finish();
        return;
    }

    // 같은 연결이 이미 들어와 있다(인증 뒤 조회 전에 다른 경로로 입장한 경우 — 정상이면 생기지 않음)
    if (session->GetPlayer() != nullptr)
    {
        fail(Protocol::LOGIN_RESULT_ALREADY_LOGGED_IN);
        return;
    }

    // 체형은 MALE/FEMALE뿐이다(옛 4·5는 MC3.3 마이그레이션에서 1로 바꿨다). 다른 값이면 DB가 잘못된 것이다.
    if (info.playerType != Protocol::PLAYER_TYPE_MALE && info.playerType != Protocol::PLAYER_TYPE_FEMALE)
    {
        LOG_ERROR("Lobby", "PlayerId {} 의 PlayerType {} 은 체형이 아닙니다 (migrations/0002_2026-11-07_mc33_equip.sql 실행 여부 확인)", info.playerUID, info.playerType);
        fail(Protocol::LOGIN_RESULT_SERVER_ERROR);
        return;
    }

    // 중복 접속 차단(A2.7, D-158): 이 캐릭터가 접속 목록에 있으면 기존 접속을 끊고, 그 접속의 마지막 저장이 끝날 때까지 기다린다.
    // 방금 읽은 DB 값은 그 저장 전의 값일 수 있으므로 버리고, 목록에서 빠진 뒤 DB 조회부터 다시 한다(RemoveOnline).
    wstring playerName(info.playerName);
    const bool isDummy = (playerName == L"dummy");   // 더미 봇은 전원이 한 캐릭터라 제외
    // 일반 로그인으로 dummy 계정을 직접 넣어도 우회가 되므로 여기서도 막는다(A5.1, D-291)
    if (isDummy && false == GServerConfig.allowDummyLogin)
    {
        fail(Protocol::LOGIN_RESULT_NO_ACCOUNT);
        return;
    }
    if (false == isDummy)
    {
        const auto it = _online.find(info.playerUID);
        if (it != _online.end())
        {
            HoldLogin(info.playerUID, it->second, session, accountUID, loadId);   // 유효한 조회는 남겨 둔다(저장이 끝나면 RemoveOnline이 다시 읽음)
            return;
        }
        // 이전 접속의 마지막 저장이 끝나기 전에 읽은 값이면 입장시키지 않고 다시 읽는다(저장 전 HP·경험치로 들어가 그 값이 다시 저장되지 않게).
        // 새 조회가 이 계정의 유효한 조회가 되므로, 이 조회의 다른 결과는 오지 않고 다음 결과 한 건이 최종이다.
        if (loadId != 0 && ReadBeforeClose(accountUID, readStartUs))
        {
            LOG_DEBUG("Lobby", "PlayerId {} 이전 접속 저장 전에 읽은 값이라 세션 {} 의 캐릭터를 다시 읽습니다", info.playerUID, session->GetId());
            StartLoad(session, accountUID);
            return;
        }
        _closedAtUs.erase(accountUID);
    }
    finish();   // 이 조회로 입장한다

    int objectId = session->GetId();
    shared_ptr<Player> player = make_shared<Player>(session, (Protocol::PlayerType)info.playerType);

    player->SetId(objectId);
    // PlayerUID·장비(MC3.3)·레벨·HP(A2.5). DB 레벨이 PlayerStatTable에 없으면 거부한다.
    if (false == player->InitFromDb(info, data))
    {
        OnLoginFailed(session, Protocol::LOGIN_RESULT_SERVER_ERROR);
        return;
    }

    player->SetName(playerName);
    player->isDummy = isDummy;
    // 부하 시험 계정(A5.2, D-297): 이름이 [Debug] BotAccountPrefix로 시작하면 배치만 더미처럼(DummyRoom). 외형·아이템·저장은 DB 그대로
    if (false == isDummy && false == GServerConfig.botAccountPrefix.empty())
    {
        const wstring prefix(GServerConfig.botAccountPrefix.begin(), GServerConfig.botAccountPrefix.end());
        player->isLoadBot = playerName.rfind(prefix, 0) == 0;
    }
    if (isDummy)
        DressDummy(*player, objectId);

    if (false == isDummy)
    {
        OnlineEntry entry;
        entry.sessionId = session->GetId();
        entry.accountUID = info.accountUID;
        entry.session = session;
        _online.emplace(info.playerUID, std::move(entry));
    }

    // 접속자 명부 등록·채널 배정(DG3a). 플레이어를 세션에 넣기 전에 서비스 큐에 넣어야 한다 — 이 플레이어의 입장 요청·정리 신호는
    // 세션에 플레이어가 보인 뒤에만 서비스 큐에 들어가므로, 등록이 항상 그보다 먼저 실행된다.
    GWorld->PushJob(&WorldService::RegisterPlayer, player);

    session->SetPlayer(player);

    Protocol::SC_LOGIN_INFO_PACKET logInPacket;
    logInPacket.mutable_object_info()->CopyFrom(player->GetInfo());
    logInPacket.set_result(Protocol::LOGIN_RESULT_SUCCESS);
    logInPacket.set_map_name(GServerConfig.mapName);   // 클라이언트가 열 레벨(D-185)
    uint16_t dateSize = static_cast<uint16_t>(logInPacket.ByteSizeLong());
    uint16_t packetSize = sizeof(PacketHeader) + dateSize;

    shared_ptr<SendBuffer> sendBuffer = make_shared<SendBuffer>(packetSize);

    PacketHeader* header = reinterpret_cast<PacketHeader*>(sendBuffer->Buffer());
    header->size = packetSize;
    header->id = Protocol::SC_LOGIN;

    // 크기는 위에서 ByteSizeLong으로 맞췄고 proto3에는 필수 필드가 없어 실패하지 않는다 — 36.x의 [[nodiscard]]에 맞춰 반환값을 버림을 밝힌다(CC4f)
    (void)logInPacket.SerializeToArray(&header[1], dateSize);
    sendBuffer->Commit(packetSize);

    session->Send(sendBuffer);

    // 로그인 처리량 지표(A5.4b): 이 로비 잡의 큐 대기, CS_LOGIN 받음 → 여기(SC_LOGIN 보냄)
    {
        const long long nowUs = Metrics::NowUs();
        if (const Job* job = JobQueue::CurrentJob())
            Metrics::LoginLobbyWaitUs.Add(max<long long>(0, nowUs - job->_enqueueUs));
        const long long recvUs = session->loginRecvUs.exchange(0, memory_order_relaxed);
        if (recvUs != 0)
            Metrics::LoginTotalUs.Add(max<long long>(0, nowUs - recvUs));
    }

    LOG_DEBUG("Lobby", "[{}] - 로그인 성공 및 객체 생성 완료", Utils::WStringToUTF8(playerName));

    // 위의 IsConnected 확인 뒤에 끊겼다면 OnDisconnected는 _currPlayer를 못 보고 지나갔을 수 있다.
    // _currPlayer를 넣은 뒤에 한 번 더 확인해, 어느 쪽이든 한 번은 정리(접속 목록에서 빼는 신호)가 되게 한다.
    if (session->IsConnected() == false)
        session->HandlePlayerGone();
}

void AuthLobby::HoldLogin(int64_t playerUID, OnlineEntry& entry, shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId)
{
    // 대기 중인 연결이 다시 인증했다: 계속 기다린다. 대기 번호를 이 조회로 바꾼다.
    if (entry.waiter == session)
    {
        entry.waiterAccountUID = accountUID;
        entry.waiterLoadId = loadId;
        return;
    }

    // 대기는 캐릭터당 1건. 먼저 기다리던 쪽을 거부하고(아직 응답을 기다리면 — 아니면 옛 계정 항목만 정리) 나중에 온 쪽을 대기시킨다.
    if (entry.waiter != nullptr)
    {
        if (IsWaiterPending(entry))
        {
            Metrics::LoginBusy.fetch_add(1);
            OnLoginFailed(entry.waiter, Protocol::LOGIN_RESULT_BUSY);
        }
        EndLoad(entry.waiterAccountUID, entry.waiter->GetId(), entry.waiterLoadId);
    }

    if (false == entry.closing)
    {
        entry.closing = true;
        Metrics::LoginKicks.fetch_add(1);

        // 기존 접속을 끊는다. 이미 끊겨서 저장만 남은 접속(빠른 재접속)이면 보낼 곳이 없다.
        shared_ptr<GameSession> old = entry.session.lock();
        if (old != nullptr && old->IsConnected())
        {
            Protocol::SC_KICK_PACKET kick;
            kick.set_reason(Protocol::KICK_REASON_DUPLICATE_LOGIN);
            old->Send(PacketSerializer::MakeSendBuffer(kick, Protocol::SC_KICK));
            old->ForceClose(L"Kick: duplicate login");
        }
        LOG_DEBUG("Lobby", "PlayerId {} 중복 접속: 세션 {} 을 끊고 세션 {} 의 로그인을 대기시킵니다", playerUID, entry.sessionId, session->GetId());

        // 안전장치: 끝났다는 신호가 오지 않아도 이 시간이 지나면 목록에서 뺀다.
        ReserveJob(static_cast<DWORD>(GServerConfig.loginCloseForceSec) * 1000, &AuthLobby::OnCloseForce, playerUID, entry.sessionId);
    }

    entry.waiter = session;
    entry.waiterAccountUID = accountUID;
    entry.waiterLoadId = loadId;
    entry.waitSerial = ++_waitSerial;
    ReserveJob(static_cast<DWORD>(GServerConfig.loginWaitTimeoutSec) * 1000, &AuthLobby::OnLoginWaitTimeout, playerUID, entry.waitSerial);
}

void AuthLobby::StartIdleCheck(weak_ptr<ServerService> service)
{
    if (GServerConfig.idleTimeoutSec <= 0) return;

    _service = std::move(service);
    ReserveJob(IDLE_CHECK_INTERVAL_MS, &AuthLobby::CheckIdleSessions);
}

void AuthLobby::CheckIdleSessions()
{
    // 끊긴 세션은 평소의 Disconnect 경로(GameSession::OnDisconnected → 방 퇴장·저장 → 접속 목록 정리)를 그대로 탄다.
    if (shared_ptr<ServerService> service = _service.lock())
        service->CloseIdleSessions(static_cast<long long>(GServerConfig.idleTimeoutSec) * 1000);

    ReserveJob(IDLE_CHECK_INTERVAL_MS, &AuthLobby::CheckIdleSessions);
}

void AuthLobby::StartAcceptStallCheck(weak_ptr<ServerService> service)
{
    _service = std::move(service);
    ReserveJob(ACCEPT_STALL_CHECK_INTERVAL_MS, &AuthLobby::CheckAcceptStall);
}

void AuthLobby::CheckAcceptStall()
{
    // 멈춤이 아니면 원자 변수 한 번 읽고 끝난다. lock한 shared_ptr이 호출 동안 서비스와 그 Listener를 살려 둔다.
    if (shared_ptr<ServerService> service = _service.lock())
        service->RetryAcceptIfStalled();

    ReserveJob(ACCEPT_STALL_CHECK_INTERVAL_MS, &AuthLobby::CheckAcceptStall);
}

void AuthLobby::OnPlayerClosed(int64_t playerUID, int sessionId)
{
    const auto it = _online.find(playerUID);
    if (it == _online.end() || it->second.sessionId != sessionId) return;   // 이미 뺐거나 새 접속의 항목

    RemoveOnline(playerUID);
}

void AuthLobby::RemoveOnline(int64_t playerUID)
{
    const auto it = _online.find(playerUID);
    if (it == _online.end()) return;

    const bool waiterPending = IsWaiterPending(it->second);   // 대기자를 꺼내기 전에 본다
    shared_ptr<GameSession> waiter = std::move(it->second.waiter);
    const int64_t waiterAccountUID = it->second.waiterAccountUID;
    const uint64_t waiterLoadId = it->second.waiterLoadId;
    const int64_t accountUID = it->second.accountUID;
    _online.erase(it);

    // 마지막 저장이 끝난 시각: 이보다 먼저 시작한 이 계정의 조회로는 입장하지 않는다(OnLoginSuccess). 오래된 항목은 여기서 정리한다
    // (조회 하나가 몇 분씩 걸리지 않으므로 5분 지난 기록은 필요 없음).
    const long long nowUs = JobQueue::NowUs();
    if (_closedAtUs.size() >= 1024)
        std::erase_if(_closedAtUs, [nowUs](const auto& kv) { return nowUs - kv.second > 300'000'000LL; });
    _closedAtUs[accountUID] = nowUs;

    if (waiter == nullptr) return;
    // 그 세션이 대기 뒤 다시 인증해 더 새 조회가 응답하는(또는 이미 응답한) 경우: 응답하지 않고 대기 번호의 계정 항목만 정리한다
    // (다른 계정으로 넘어갔으면 옛 계정의 유효한 조회를 지울 결과가 더 오지 않는다. 번호가 같을 때만 지우므로 새 조회는 남음)
    if (false == waiterPending)
    {
        EndLoad(waiterAccountUID, waiter->GetId(), waiterLoadId);
        return;
    }

    // 기다리던 로그인: 그 조회가 아직 이 계정의 유효한 조회면 저장이 끝났으므로 캐릭터를 다시 읽는다(인증은 끝났으므로 해시·실패 집계 없음).
    // 대기 중에 다른 연결이 더 새로 인증했으면 대기자는 밀려난 것이다 — BUSY.
    const auto cur = _currentLoad.find(waiterAccountUID);
    const bool waiterIsCurrent = cur != _currentLoad.end() && cur->second.loadId == waiterLoadId;
    if (waiter->IsConnected() == false)
    {
        EndLoad(waiterAccountUID, waiter->GetId(), waiterLoadId);
    }
    else if (waiterIsCurrent)
    {
        LOG_DEBUG("Lobby", "PlayerId {} 이전 접속 정리 끝: 세션 {} 의 로그인을 다시 진행합니다", playerUID, waiter->GetId());
        StartLoad(waiter, waiterAccountUID);
    }
    else
    {
        Metrics::LoginBusy.fetch_add(1);
        OnLoginFailed(waiter, Protocol::LOGIN_RESULT_BUSY);
        EndLoad(waiterAccountUID, waiter->GetId(), waiterLoadId);
    }
}

void AuthLobby::OnLoadFailed(shared_ptr<GameSession> session, int64_t accountUID, uint64_t loadId, long long readStartUs)
{
    if (false == IsCurrentLoad(session, accountUID, loadId)) return;
    // 저장 전에 시작한 조회의 실패: 저장 뒤 값으로 다시 읽는다(성공과 같은 규칙 — 다음 결과 한 건이 최종)
    if (loadId != 0 && ReadBeforeClose(accountUID, readStartUs) && session->IsConnected() && session->GetPlayer() == nullptr)
    {
        StartLoad(session, accountUID);
        return;
    }
    EndLoad(accountUID, session->GetId(), loadId);
    OnLoginFailed(session, Protocol::LOGIN_RESULT_SERVER_ERROR);
}

void AuthLobby::StartLoad(const shared_ptr<GameSession>& session, int64_t accountUID)
{
    const uint64_t loadId = ++_loadSerial;
    _currentLoad[accountUID] = CurrentLoad{ loadId, session->GetId() };
    _sessionLoad[session->GetId()] = loadId;   // 같은 세션의 앞 조회 결과는 이제 응답하지 않는다
    GDbWorker->PushDbJob(&DatabaseWorker::LoadPlayer, session, accountUID, loadId);
}

bool AuthLobby::IsCurrentLoad(const shared_ptr<GameSession>& session, int64_t accountUID, uint64_t loadId)
{
    if (loadId == 0) return true;   // 더미 봇
    // 입장하려면 이 조회가 계정 쪽에서도(그 계정의 가장 새 로그인) 세션 쪽에서도(그 연결의 가장 새 로그인) 마지막이어야 한다
    const auto cur = _currentLoad.find(accountUID);
    const bool accountCurrent = cur != _currentLoad.end() && cur->second.loadId == loadId;
    const auto s = _sessionLoad.find(session->GetId());
    const bool sessionLatest = s != _sessionLoad.end() && s->second == loadId;
    if (accountCurrent && sessionLatest) return true;

    // 같은 연결이 그 뒤 다른 계정으로 인증했다: 이 계정 쪽 항목도 끝낸다(응답은 그 연결의 새 조회가 함)
    if (accountCurrent) _currentLoad.erase(cur);
    // 이 세션의 마지막 조회가 아니면(더 새 조회가 있거나 이미 응답함) 그쪽이 응답한다 — 조용히 버린다.
    if (false == sessionLatest) return false;
    _sessionLoad.erase(s);
    if (session->GetPlayer() != nullptr) return false;
    // 다른 연결이 더 새로 인증해 이 세션은 밀려났다 — 이 세션의 마지막 조회라 응답은 이 한 번
    LOG_DEBUG("Lobby", "AccountId {} 세션 {} 의 로그인은 더 새 로그인에 밀려 끝냅니다", accountUID, session->GetId());
    Metrics::LoginBusy.fetch_add(1);
    OnLoginFailed(session, Protocol::LOGIN_RESULT_BUSY);
    return false;
}

void AuthLobby::EndLoad(int64_t accountUID, int sessionId, uint64_t loadId)
{
    if (loadId == 0) return;
    const auto cur = _currentLoad.find(accountUID);
    if (cur != _currentLoad.end() && cur->second.loadId == loadId) _currentLoad.erase(cur);
    const auto s = _sessionLoad.find(sessionId);
    if (s != _sessionLoad.end() && s->second == loadId) _sessionLoad.erase(s);
}

bool AuthLobby::IsWaiterPending(const OnlineEntry& entry) const
{
    if (entry.waiter == nullptr) return false;
    const auto s = _sessionLoad.find(entry.waiter->GetId());
    return s != _sessionLoad.end() && s->second == entry.waiterLoadId;
}

bool AuthLobby::ReadBeforeClose(int64_t accountUID, long long readStartUs) const
{
    const auto it = _closedAtUs.find(accountUID);
    return it != _closedAtUs.end() && readStartUs < it->second;
}

void AuthLobby::OnLoginWaitTimeout(int64_t playerUID, uint64_t waitSerial)
{
    const auto it = _online.find(playerUID);
    if (it == _online.end()) return;

    OnlineEntry& entry = it->second;
    if (entry.waiter == nullptr || entry.waitSerial != waitSerial) return;   // 이미 진행됐거나 다른 대기로 바뀜

    // 목록은 그대로 둔다(이전 접속의 저장이 아직 끝나지 않았다). 클라이언트가 잠시 후 다시 로그인한다.
    // 대기 뒤 다시 인증해 그 조회가 이미 응답했거나 응답할 예정이면 대기만 푼다(응답은 한 번).
    if (false == IsWaiterPending(entry))
    {
        EndLoad(entry.waiterAccountUID, entry.waiter->GetId(), entry.waiterLoadId);   // 응답 없이 옛 계정 항목만 정리(RemoveOnline과 같음)
        entry.waiter = nullptr;
        entry.waiterAccountUID = 0;
        entry.waiterLoadId = 0;
        return;
    }
    LOG_WARN("Lobby", "PlayerId {} 로그인 대기 {}초 초과: 세션 {} 에 BUSY 응답 (이전 세션 {} 정리 중)",
        playerUID, GServerConfig.loginWaitTimeoutSec, entry.waiter->GetId(), entry.sessionId);
    Metrics::LoginBusy.fetch_add(1);
    OnLoginFailed(entry.waiter, Protocol::LOGIN_RESULT_BUSY);
    EndLoad(entry.waiterAccountUID, entry.waiter->GetId(), entry.waiterLoadId);
    entry.waiter = nullptr;
    entry.waiterAccountUID = 0;
    entry.waiterLoadId = 0;
}

void AuthLobby::OnCloseForce(int64_t playerUID, int sessionId)
{
    const auto it = _online.find(playerUID);
    if (it == _online.end() || it->second.sessionId != sessionId || false == it->second.closing) return;

    // 여기 오면 끝났다는 신호를 내는 경로가 하나 빠진 것이다(또는 DB가 이 시간 넘게 멈춤).
    LOG_ERROR("Lobby", "PlayerId {} 의 이전 접속(세션 {})이 {}초 안에 정리되지 않아 접속 목록에서 강제로 뺍니다",
        playerUID, sessionId, GServerConfig.loginCloseForceSec);
    Metrics::LoginCloseForced.fetch_add(1);
    RemoveOnline(playerUID);
}

void AuthLobby::OnLoginFailed(shared_ptr<GameSession> session, Protocol::LoginResult result)
{
	if (session->IsConnected() == false) return;

	
	LOG_DEBUG("Lobby", "Login Failed: {}", Protocol::LoginResult_Name(result));

	// 실패도 응답해야 클라이언트가 로그인 화면에서 결과를 보여줄 수 있다.
	Protocol::SC_LOGIN_INFO_PACKET pkt;
	pkt.set_result(result);
	session->Send(PacketSerializer::MakeSendBuffer(pkt, Protocol::SC_LOGIN));
}

void AuthLobby::BeginSignUp(shared_ptr<GameSession> session, string accountId, string accountPw, int playerType)
{
	if (false == TryBeginAuth(*session))
	{
		OnSignUpResult(session, false, false, true);
		return;
	}
	GDbWorker->PushDbJob(&DatabaseWorker::TrySignUP, session, std::move(accountId), std::move(accountPw), playerType);
}

void AuthLobby::OnSignUpDone(shared_ptr<GameSession> session, bool success, bool idTaken)
{
	session->authInFlight = false;
	OnSignUpResult(session, success, idTaken, false);
}

void AuthLobby::OnSignUpResult(shared_ptr<GameSession> session, bool success, bool idTaken, bool tryLater)
{
	if (session->IsConnected() == false) return;

	Protocol::SC_SIGNUP_PACKET pkt;
	pkt.set_result(success);
	pkt.set_id_taken(idTaken);
	pkt.set_try_later(tryLater);
	session->Send(PacketSerializer::MakeSendBuffer(pkt, Protocol::SC_SIGNUP));
}
