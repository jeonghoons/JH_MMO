# SERVER_INTERNALS

서버 공통 기반의 규칙 배경과 이유입니다. 작업 때 지킬 규칙·함정은 [Server/CLAUDE.md](../Server/CLAUDE.md)에 한 번만 적고, 여기에는 그 이유와 코드만 봐서는 알 수 없는 약속을 둡니다. 기능별 설계는 각 `DESIGN_*.md`에 있습니다.

## 1. 빌드 구성

- protobuf(36.x, Abseil 포함)·protoc·GoogleTest는 vcpkg가 `Server/vcpkg.json`(+ `vcpkg-configuration.json` 기준선) 버전대로 `Server/vcpkg_installed/`에 받습니다. 연결은 `Directory.Build.props`·`.targets`의 `JHUseProtobuf`·`JHUseGTest`입니다. UE는 `Server/Scripts/Setup/setup_deps.ps1`로 같은 protobuf를 복사하고, gtest·gmock은 UE로 복사하지 않습니다.
- `ServerCore`(lib) ← `GameServerLib`(lib, main을 뺀 게임 서버 전부) ← `GameServer`(exe, main만)·`ServerUnitTests`(exe). 서버와 단위 시험이 같은 컴파일 결과를 쓰게 하려고 나눴습니다. 전역 서비스(`GTimer`·`GDbWorker`·`GRoomManager`·`GLobby`·`GWorld`·`GAuction`)의 정의는 `GameGlobals.cpp`(시험에서는 `nullptr`), main 전용 `GStopWorkers`만 `GameServer.cpp`에 있습니다.
- 게임 서버를 "코어 / 콘텐츠 / DB" 층으로 더 나누지 않는 이유: 게임용 DB 작업기(`Db/DatabaseWorker.cpp`)가 결과를 Room·로비·경매 잡 큐로 직접 돌려주고 콘텐츠가 `GDbWorker`를 직접 불러 서로 의존합니다(범용 DB 연결·풀은 ServerCore에 있음).
- 단위 시험: protected 상태가 필요하면 시험용 파생 클래스로 넣습니다. DB·DataManager가 필요한 코드는 단위 시험 대상이 아니고 회귀(`Tests/Integration`)가 맡습니다. CI(`.github/workflows/server-ci.yml`)는 `Jeonghoon`·`main` 푸시(서버·프로토콜 경로)·`main` PR에서 Release 빌드와 단위 시험을 돌립니다. 회귀·부하는 로컬에서만 돕니다.
- DummyClient는 클라이언트 측이라 ServerCore를 쓰지 않습니다. 기본은 창 없는 부하 모드(5초 CSV·요약), `--view`는 OpenGL 창 모드입니다. 생성 코드를 `GameServer/Protocol/Generated/`에서 직접 컴파일하므로 `GanPackets.bat` 뒤에 따로 복사할 것이 없습니다.

## 2. 잡 큐와 송신

- **포스트 실패 재시도**: 잡 큐는 실행 표시를 CAS로 켠 스레드만 IOCP에 실행을 포스트합니다. 포스트가 실패하면 표시를 되돌리고 타이머로 다시 깨웁니다(`POST_RETRY_MS` 창마다 하나). 표시만 되돌리면 작업 안에서 다음 회차를 예약하는 주기 작업(`Room::Update`·`AuthLobby::CheckAcceptStall`)이 갇혀, 빈 방·조용한 로비가 바깥 Push 전까지 멈추기 때문입니다. 재시도는 큐에 작업을 넣지 않으므로 실패가 이어져도 대기 작업이 늘지 않습니다. main은 워커보다 먼저 `JobQueue::SetPostRetryTimer(GTimer)`를 정합니다. 종료 때 `GTimer->Stop()` 뒤의 재시도 예약은 버려집니다.
- **송신 묶기**: 잡 큐 작업을 실행 중인 스레드의 `Session::Send`는 세션 송신 큐에 넣고 그 잡 큐의 보낼 세션 목록(`_pendingSends`, 중복 방지 `_flushPending`)에 등록됩니다. 잡 큐 밖 스레드의 `Send`는 바로 보냅니다. 목록에 남은 세션은 `_flushPending`이 켜진 채 남아 이후 송신이 멈추므로, 잡 큐를 없앨 때 `CloseSendBatch()`가 필요합니다(호출 뒤 그 큐의 `Send`는 작업 끝에 바로 나감).
- **`ForceClose`가 도착을 보장하지 않는 이유**: 끊을 때 `CancelIoEx`가 진행 중인 송신을 취소하고, 다른 전송이 진행 중이면 큐에만 남은 패킷은 버려집니다.

## 3. 이동 묶음

- `QueueMove`는 대상 id만 표시해 두고 `[Network] MoveBatchMs`(0 = 묶지 않고 바로 `SC_MOVE_OBJECT`) 뒤 대상마다 `MoveEntry`를 한 번 직렬화해 수신자별 `SC_MOVE_BATCH` 하나로 보냅니다. 같은 간격 안에서 대상은 마지막 상태만 갑니다.
- `BroadcastAOI`가 그 대상의 대기 이동을 먼저 보내는 이유: 공격·순간이동·피해가 앞선 이동보다 먼저 닿지 않게 하려는 것입니다(지표 `moveBatch` `early`).
- 본인 위치 보정(`reject`)·`SC_TELEPORT`·`SC_REVIVE`·시야 진입 `SC_ADD_OBJECT`는 묶지 않고 바로 갑니다. 지금 클라이언트는 이동 패킷에서 id·위치·`target_id`만 읽습니다.
- 이동 높이: z는 서기 높이(`CanMove`가 준 바닥 + `ServerStandUpCm`)에서 `ServerHeightToleranceCm` 밖일 때만 보정 없이 조용히 바로잡고, 제자리 패킷은 높이를 받지 않습니다. 결과는 `[metrics]`의 `move(...)` 칸으로 봅니다.

## 4. 세션과 연결

- **`CancelIoEx`가 필요한 이유**: 걸려 있던 `WSARecv`·`WSASend`가 세션 참조를 쥐고 있어, 취소하지 않으면 받지 않는 클라이언트의 세션·소켓·송신 큐가 남습니다.
- 서버가 스스로 끊는 조건은 둘입니다. ① 유휴 타임아웃: 무엇이든 받으면 마지막 수신 시각을 갱신하고, 로비 예약 잡이 `IdleTimeoutSec`(0 = 끔) 동안 수신이 없던 세션을 끊습니다(로그인 전 연결 포함, 대상은 락 안에서 모으고 락 밖에서 끊음 — `Disconnect`가 쓰기 락을 잡기 때문). UE는 송신 워커가 5초마다 `CS_PING`, 봇은 방에 들어간 뒤 `--ping-interval`마다 보냅니다. ② 송신 큐 상한 `SendQueueLimit`(핑은 보내면서 받지 않는 클라이언트 대비).
- 지표 `sessions`는 `Disconnect` 순간 줄어드므로, 끊긴 세션이 실제로 사라졌는지는 `sessionObjs`(바닥은 1 — Listener가 다음 접속용을 미리 만듦)·핸들 수·`sendQ`로 봅니다.
- **수신 버퍼**: `RecvBuffer::CleanCheck`는 남은 길이를 위치를 바꾸기 전에 구하고 남은 데이터를 맨 앞으로 옮깁니다(정리 뒤 `FreeSize() == 크기 - DataSize()`). 순서가 바뀌면 TCP 조각 수신 때 처리한 바이트가 다시 데이터로 세어져 연결이 끊깁니다.
- **접속 받기**: AcceptEx는 한 번에 하나만 걸고, 걸려 있지 않은 동안의 연결은 OS 대기열에서 기다립니다. 세션 생성 실패·AcceptEx 오류는 즉시 3번 다시 하고, 그래도 안 되면 멈춤 상태로 두고 로비가 1초마다 다시 겁니다. 받기 전에 상대가 끊은 연결(`WSAECONNRESET`)은 실패로 세지 않습니다. 지표 `acceptFails`는 0이 정상입니다.

## 5. Room 부품

| 부품 | 맡는 일 |
|---|---|
| `RoomCombat` | 시전·판정·지연 피해·장판·투사체·조준(판정 도형은 `CombatProcessor`) |
| `RoomDrops` / `RoomNpcs` | 바닥 드랍 / 마을 NPC의 생성·제거·시야 |
| `RoomGrowth` | 경험치 분배·반영, HP/MP 회복 |
| `RoomSaves` | 진행·액티브 칸 저장, `NotifyClosedIfDone`, `CheckDbResultOwner` |
| `RoomItems` | 아이템 요청 공통(`CheckItemRequest`·`StartItemOp`·`OnItemOpDone`)과 장착·지급·칸·줍기·버리기·사용 |
| `RoomTrade` | 1:1 거래, `IsItemInTrade`·`CancelTradeOf` |
| `RoomShop` / `RoomAuction` / `RoomQuest` | 상점 / 경매 / 퀘스트 요청과 각자의 `Apply*Result` |
| `RoomTransfer` | Room 간 이동·로딩 대기·포털·부활·내보내기·던전 상태·시작 지점 |

- 부품 잡의 owner는 Room의 참조 카운트를 함께 쓰는 별칭 `shared_ptr`이라 수명·닫힘 검사 규칙은 Room 함수와 같습니다. 부품은 Room의 friend라 `_room._players`처럼 목록을 바로 읽습니다.
- 부품을 추가할 때 `Room.h`의 `Part<RoomXxx>()` 특수화가 빠지면 그 부품 함수를 `PushJob`에 넣는 곳에서 링크 오류가 납니다.

## 6. DB

- 기본 연결은 Windows 통합 인증(`ODBC Driver 17`, `.\SQLEXPRESS`, DB `GameServer`)이라 비밀번호가 없습니다. 로컬 실행에는 SQL Server Express·ODBC Driver 17·`GameServer` DB가 필요합니다.
- **마이그레이션**: `schema.sql`은 새 DB 생성용(최신 버전 행 포함), `migrations/NNNN_<날짜>_<내용>.sql`은 기존 DB 변경입니다. 파일 규칙: 4자리 순번, 한 트랜잭션, 다시 실행해도 안전하게 `IF NOT EXISTS`, 끝에서 자기 `Schema_Version` 행 INSERT, `USE` 문 없음. `migrate.ps1`은 기본으로 백업 뒤 남은 것을 순번대로 적용하고(`-Status`·`-SkipBackup`), 같은 순번의 `NNNN_*.py`가 있으면 SQL보다 먼저 실행합니다. 저장 프로시저는 쓰지 않습니다.
- **비밀번호**: DB에는 salt·PBKDF2-HMAC-SHA256 해시·반복 횟수만 둡니다. 해시는 평문을 DB에 두지 않기 위한 것이고 잠금은 온라인 반복 시도 대비입니다. 반복 횟수를 낮게 둔 이유는 해시 계산이 DB 스레드를 붙잡아 로그인 처리량이 크게 떨어지기 때문입니다(유출 대비 강도는 거의 없음). 횟수가 다른 계정은 로그인 성공 때 새 salt·횟수로 다시 저장합니다. 해시 전환 전 백업(`.bak`)에는 평문이 남으므로 공유하지 않습니다.
- **로그인 흐름의 약속**
  - `SelectAuth`는 계정이 없어도 상태 행 하나를 돌려줍니다(`Fetch`가 끝과 오류를 구분하지 못함). 해시 검증은 DB 연결을 반납한 뒤 합니다.
  - 로비는 시도 번호가 같을 때만 집계합니다. 받은 요청을 연결이 끊겨도 끝까지 집계하는 이유는, 보내고 끊어서 잠금을 피하지 못하게 하려는 것입니다. 없는 ID·서버 오류는 실패 기록이 없으면 항목을 지웁니다(표가 무한히 자라지 않게).
  - 캐릭터 조회는 조회마다 새 번호를 붙이고, 계정의 가장 새 조회(`_currentLoad`)와 연결의 가장 새 조회(`_sessionLoad`)가 **모두** 이 번호일 때만 입장·오류를 정합니다. 세션 쪽만 맞으면 `BUSY` 한 번, 나머지는 조용히 버립니다. DB 스레드가 여럿이라 결과 순서가 바뀌어도 한 로그인에 응답은 한 번입니다.
  - 중복 접속 대기자는 비밀번호를 들지 않고 대기 조회 번호만 둡니다. 이전 접속의 저장 완료 시각보다 먼저 시작한 조회의 결과는 다시 읽습니다(옛 HP·경험치로 들어가 다시 저장되지 않게).
  - 알려진 한계: 잠금은 메모리라 재시작하면 풀림, 저장이 `LoginCloseForceSec` 안에 끝나지 않아 강제로 뺀 경우 그 시각은 실제 저장 완료가 아님, 완료 순서가 뒤바뀌는 경우는 단위 시험이 없음.
  - 가입은 DB 연결을 잡기 전에 해시를 만들고, 계정·캐릭터 INSERT를 한 트랜잭션으로 한 뒤 상태 행을 읽었을 때만 성공입니다.
- **플레이어 저장**: Room 잡이 요청하고 `DatabaseWorker`가 실행한 뒤 결과를 Room 잡으로 돌려줍니다. 플레이어당 동시 1건이고 진행 중 요청은 합칩니다. 저장 시점은 주기(`PlayerSaveIntervalSec`)와 방 퇴장이고, 더미 봇은 저장하지 않습니다.

## 7. 정상 종료 순서

main 스레드가 차례로 합니다: ① 리슨 소켓 닫기 ② 남은 세션에 사유 없는 `SC_KICK`을 보내고 송신이 끝나기를(최대 1초) 기다린 뒤 끊기 ③ "접속 해제 = 마지막 저장" 경로가 끝나기를 원자 지표(세션·명부·아이템 작업·저장·DB 큐·경매 DB 작업)가 두 번 연속 0이 될 때까지 대기(상한 `ShutdownWaitSec`) ④ 지표 보고 → `Timer::Stop`(남은 예약 버림) → `DatabaseWorker::Stop`(남은 작업 실행 뒤) → IOCP 워커 join → 로그 닫기.
- 창 닫기는 Windows가 처리기를 약 5초만 기다려 보장이 없습니다. 종료 중 두 번째 Ctrl+C는 기다리지 않고 바로 끝냅니다(마지막 주기 저장 이후 진행은 잃음). 시험 스크립트는 `Tests/env.sh`의 `stop_server_quit`(표준 입력 `quit`)로 끕니다.

## 8. 설정

- 우선순위(뒤가 앞을 덮음): 코드 기본값 → `Server/Data/Config/ServerConfig.ini`(커밋, exe 위치 기준) → 같은 폴더 `ServerConfig.local.ini`(커밋 안 함) → 환경변수 `JH_DB_CONNECTION` → 명령줄 `--config <경로>`·`--port <n>`. 설정 파일이 없거나 잘못되면 줄 번호와 이유를 찍고 멈춥니다.
- `[World] MapName`은 맵 리소스 파일 이름(= `WorldTable.MapName`)이고 로그인 응답 `map_name`으로 클라이언트에 알립니다. 맵 데이터는 `[Paths] DataRoot`/`Map/<레벨>/`.
- 다른 PC에서 봇을 붙이려면 `BindIp=0.0.0.0`. `[Network] TcpNoDelay`는 비교용 키(기본 false)입니다.

## 9. 로그·지표

- 게임 스레드는 레벨 확인 → 포맷 → 큐에 넣기만 하고, 전용 스레드가 콘솔과 로그 파일(기본 `Server/Saved/Logs/`)에 씁니다.
- `metrics.csv`(`[Paths] SavedDir`)의 `run_id`는 로그 파일 이름의 시작 시각입니다. 열이 바뀌면 서버가 옛 파일을 `metrics_old_<run_id>.csv`로 옮깁니다.
- 틱 지연이 크면 `tickSplit`(타이머 늦음·큐 대기·넣을 때 앞에 쌓인 작업 수·직전 틱 이후 받은 이동 수)부터 봅니다. 로그인 지연은 `loginMs`(CS_LOGIN → SC_LOGIN 전체)와 `dbWait`(모든 DB 작업의 큐 대기)로 봅니다 — 몰린 로그인은 DB 큐에서 기다립니다.
