# SERVER_INTERNALS

이 문서는 서버 공통 기반(빌드·봇 폴더·잡 큐와 송신·세션·Room 부품·DB·저장·몬스터 AI·종료·설정·로그와 지표)의 구현 상세입니다. 작업할 때 지켜야 할 규칙과 함정은 [Server/CLAUDE.md](../Server/CLAUDE.md)에, 기능별(전역 서비스·Room 이동·인스턴스 던전·파티·아이템·거래·경매·퀘스트·시전) 상세는 각 설계 문서의 "구현 메모" 절([DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md)·[DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md)·[DESIGN_COMBAT_SKILL.md](DESIGN_COMBAT_SKILL.md)·[DESIGN_CONTROL_CAMERA.md](DESIGN_CONTROL_CAMERA.md))에 있습니다.

## 1. 빌드 의존성 (CC4e·CC4f·D-321)

생성된 프로토콜 코드의 위치·`[[nodiscard]]` 처리·손 수정 금지 규칙은 [Server/CLAUDE.md](../Server/CLAUDE.md)에 있습니다. protobuf 라이브러리(36.x — Abseil·utf8_range 포함)와 protoc는 vcpkg가 `Server/vcpkg.json`(+ `vcpkg-configuration.json` 기준선) 버전대로 받아 `Server/vcpkg_installed/`에 둡니다 — 빌드할 때 자동, 연결은 `Directory.Build.props`·`.targets`의 `JHUseProtobuf`(외부 헤더 경고 끔, lib은 이름·`absl_*.lib`로 링크, CC4e·CC4f·D-321). UE도 같은 버전을 `Server/Scripts/Setup/setup_deps.ps1`로 받습니다. GoogleTest(1.18)도 같은 `vcpkg.json`으로 받고 `JHUseGTest` 프로젝트(단위 시험 `Server/Tests/Unit/ServerUnitTests.vcxproj`)만 링크합니다 — 둘 중 하나라도 켜면 `JHUseVcpkg`가 켜집니다. `setup_deps.ps1`은 gtest·gmock을 UE로 복사하지 않습니다(SV10, D-364).

**프로젝트 구성 (SV2, D-367)**: `ServerCore`(lib) ← `GameServerLib`(lib, `Server/GameServer/GameServerLib.vcxproj` — main을 뺀 게임 서버 소스 전부·pch·Detour·생성 코드) ← `GameServer`(exe, `GameServer.cpp`만, pch 미사용)·`ServerUnitTests`(exe). 서버와 단위 시험이 같은 컴파일 결과를 쓰게 하려고 나눴고, 소스 폴더는 그대로입니다. 전역 서비스 6개(`GTimer`·`GDbWorker`·`GRoomManager`·`GLobby`·`GWorld`·`GAuction`)의 정의는 lib 안 `GameGlobals.cpp`(시험에서는 `nullptr` 그대로), main 전용 `GStopWorkers`만 `GameServer.cpp`에 있습니다. "코어 / 콘텐츠 / DB / main" 4층으로 나누지 않은 것은 게임용 DB 작업기(`Db/DatabaseWorker.cpp`)가 결과를 Room·로비·경매 잡 큐로 직접 돌려주고 콘텐츠가 `GDbWorker`를 직접 불러 서로 의존하기 때문입니다(범용 DB 연결·풀은 이미 ServerCore). 정적 lib은 링크에서 참조되지 않는 .obj를 빼므로 **자기 등록식 전역 객체(정적 초기화로만 효과가 나는 것)를 만들지 않습니다** — 패킷 핸들러처럼 main이 부르는 `Init`으로 등록합니다.

**단위 시험·CI (SV10·SV2)**: `Server/Tests/Unit/`에 묶음 하나 = 파일 하나(`<대상>Test.cpp`)로 두고 `ServerUnitTests.vcxproj`·`.filters`에 추가합니다. 게임 코드 시험은 `#include "pch.h"`(GameServer의 pch — include 경로로 찾음)를 gtest보다 먼저, 네트워크 코어만 쓰는 시험은 `CorePch.h`를 먼저 둡니다. protected 상태가 필요하면 시험용 파생 클래스로 넣습니다(`MoveBudgetTest`의 `TestPlayer`). DB·DataManager가 필요한 코드는 단위 시험 대상이 아니고 회귀(`Tests/Integration`)가 맡습니다. GitHub Actions `.github/workflows/server-ci.yml`이 `Jeonghoon`·`main` 푸시(서버·프로토콜·워크플로 경로가 바뀔 때)·`main` PR·수동 실행에서 windows-2022 러너로 vcpkg 받기(바이너리 캐시) → `Server.sln` Release 빌드 → `ServerUnitTests.exe`를 돌리고 XML 결과를 올립니다.

## 2. DummyClient 폴더 구조 (CC4b·D-319)

`DummyClient` (`Server/Tools/DummyClient/`, CC4b·D-319에서 옛 BotEngine·LoadTest·DummyClient를 하나로) — 봇 N명을 서버에 붙이는 시험 클라이언트. **기본은 창 없는 부하 모드**(옛 LoadTest — 5초 CSV `--out`·`.summary.csv`·`[summary]`, 수치 검증·회귀·부하 시험), **`--view`는 OpenGL 창 모드**(옛 DummyClient — 시연, 창을 닫을 때까지). 사용법은 [Docs/TESTING.md](TESTING.md). 폴더: `main.cpp`(모드 선택) · `Bot/`(바깥 API `BotEngine.h`·내부 공용 `BotInternal.h`·워커 `BotWorker.cpp`·이동 `BotMovement.cpp`) · `Network/BotConnection.cpp`(접속·송수신) · `Packet/BotPacketHandler.cpp`(서버 패킷 반영) · `Data/`(`BotData` CSV·`BotNav` .nav·`BotPaths` exe 위치 기준 경로) · `Stats/`(창 없는 모드 보고 `LoadReport`·서버 CPU `ServerProcSampler`) · `Viewer/`(창). 봇은 클라이언트 측이라 ServerCore를 쓰지 않습니다(DECISIONS 2026-10-30). 프로토콜은 `Server/GameServer/Protocol/Generated/`의 생성 코드를 직접 컴파일하므로 `GanPackets.bat` 뒤에 따로 복사할 것이 없습니다. 새 패킷을 봇이 받아야 하면 `Packet/BotPacketHandler.cpp`의 `HandlePacket`, 보내야 하면 `Bot/BotWorker.cpp`의 `WorkerMain`에 추가합니다.

## 3. Job·JobQueue와 송신 묶기 (P1b, D-206·D-207)

- **Job/JobQueue 패턴** (`Job.h`, `JobQueue.h`): 서버의 동시성 모델입니다. 여러 IOCP 워커 스레드에서 안전하게 접근해야 하는 객체(실제로는 `Room`)는 `JobQueue`를 소유하고, 그 큐에서 실행되는 `Job` 안에서만 자기 상태를 변경합니다(`Room::PushJob` / `Room::ReserveJob`). 실행 표시 `_isProcessing`을 CAS로 켠 스레드만 IOCP에 실행을 포스트합니다. **포스트가 실패하면 표시를 되돌리고 다시 깨웁니다**(SV2, D-367): 첫 깨우기 `RegisterJobs`가 실패하면 `OnRegisterFailed`가 연속 실패 수를 올리고 → 이벤트 소유 해제 → 표시 해제 → Error 로그(연속 1번째·50번마다) → `POST_RETRY_MS`(100ms) 뒤 재시도를 겁니다. 재시도는 큐에 작업을 넣지 않고 타이머 스레드에서 `RetryRegister`(남은 작업이 있으면 포스트만 다시)를 부르는 `Timer::ReserveCall`이라, 실패가 이어져도 대기 작업이 늘지 않습니다. 재시도는 100ms 창마다 하나(`_retryAtMs`), 타이머는 main이 워커보다 먼저 `JobQueue::SetPostRetryTimer(GTimer)`로 정합니다(약한 참조, 지정이 없으면 다음 Push까지). 회복은 실패 뒤 처음 큐를 소유한 워커(실행 루프 회차 시작)가 `OnRegisterRecovered`로 알립니다(Info). 표시를 되돌리기만 하면 작업 안에서 다음 회차를 예약하는 주기 작업(`Room::Update`·`AuthLobby::CheckAcceptStall`)이 갇혀 빈 방·조용한 로비가 바깥 Push 전까지 멈추므로 재시도가 필요합니다. 종료 때 `GTimer->Stop()` 뒤의 재시도 예약은 실행되지 않고 Timer가 사라질 때 버려집니다. 실행 중 재포스트(조각 상한)가 실패하면 그 워커가 이어서 처리합니다. 포스트는 `virtual PostJobEvent()` 하나로 해서 시험이 실패를 흉내 냅니다(`Tests/Unit/JobQueueTest.cpp` — 관문 상한 3초, A가 포스트를 쥔 동안 B가 들어오고 A가 실패하는 순서, 실패가 이어지는 동안 대기 작업 수 유지).
- **송신 묶기 (P1b, D-206·D-207)**: 잡 큐(Room·로비)의 작업을 실행 중인 스레드에서 부른 `Session::Send`는 바로 `WSASend`하지 않고 세션 송신 큐에 넣은 뒤 그 잡 큐의 "보낼 세션 목록"(`JobQueue::_pendingSends`, `Session::_flushPending`으로 중복 방지)에 자동 등록됩니다(`JobQueue::Current()` — 잡 큐 밖 스레드의 `Send`는 지금처럼 바로 보냄). **주의**: ① 지연 송신과 `ForceClose`는 규칙이 [Server/CLAUDE.md](../Server/CLAUDE.md)에 있습니다. ② **잡 큐(Room)를 없앨 때는 먼저 그 큐의 보낼 세션 목록을 모두 내보내야 합니다** — 목록에 남은 세션은 `_flushPending`이 켜진 채 남아 이후 송신이 조용히 멈춥니다(2026-11-19 리뷰). 닫기 절차는 `JobQueue::CloseSendBatch()`(그 큐의 작업 안에서 호출 — 간격 0·깨우기 해제 뒤 목록 전부 내보냄, 이후 그 큐의 `Send`는 작업 끝에 바로 나감)이고 `Room::Close`가 부릅니다([DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md) §6-7 "Room 닫기"). 잡 큐를 가진 다른 객체를 없애는 코드를 넣으면 같은 호출이 필요합니다. 지표는 `[metrics]`의 `sendCalls/s`·`bufsPerSend`·`sendPath`·`flushGap`·`sendWake`·`jobWait`(설명 [Docs/TESTING.md](TESTING.md) "부하 테스트 하니스").

## 4. 이동 묶음 (P2, D-306·D-307)

- **이동 묶음 (P2, D-306·D-307)**: 다른 사람에게 보이는 일반 이동(플레이어 `PlayerMove` 통과, 몬스터 `FollowPath`·`StopMove`·`SyncTargetId`)은 `BroadcastAOI`가 아니라 **`Room::QueueMove`**로 보냅니다 — Room이 대상 id만 표시해 두고 `[Network] MoveBatchMs`(33, 0 = 묶지 않고 바로 `SC_MOVE_OBJECT`) 뒤 `FlushMoveBatch`가 대상마다 `MoveEntry`를 한 번 직렬화해(`PacketSerializer::AppendMoveEntry` — repeated 필드라 이어 붙인 바이트가 곧 패킷 본문) 시야 안 수신자별 `SC_MOVE_BATCH` 하나(약 4KB에서 끊음)로 보냅니다. 같은 간격 안에서 대상은 마지막 상태만 갑니다. **`BroadcastAOI`는 그 대상의 대기 이동을 먼저 따로 보낸 뒤 방송합니다**(공격·순간이동·피해가 앞선 이동보다 먼저 닿지 않게 — 지표 `early`). 본인 위치 보정(`reject`)·`SC_TELEPORT`·`SC_REVIVE`·시야 진입 `SC_ADD_OBJECT`는 지금처럼 바로 갑니다. **다른 사람에게 보일 이동을 새로 보내는 곳은 `QueueMove`를 쓰고, 클라이언트가 이동 패킷에서 새 필드를 읽게 되면 `MoveEntry`에도 넣습니다**(지금 클라이언트는 id·위치·`target_id`만 읽음). 지표 `[metrics] moveBatch(packets/entries/early per s)`.

## 5. 세션과 연결 정리 (A5.0, D-220·D-221)

- **연결 정리 (A5.0, D-220·D-221)**: `Session::Disconnect`는 세션당 한 번만 동작하고 `OnDisconnected` → 세션 목록에서 빼기 → **`shutdown(SD_BOTH)` + `CancelIoEx`** 순서입니다(감사 F4 — 걸려 있던 `WSARecv`·`WSASend`가 세션 참조를 쥐고 있어, 취소하지 않으면 받지 않는 클라이언트의 세션·소켓·송신 큐가 남음). 서버가 스스로 끊는 조건 둘: ① **유휴 타임아웃** — 무엇이든 받으면 `Session::_lastRecvMs`를 갱신하고(`ProcessRecv`), `AuthLobby::CheckIdleSessions`(로비 예약 잡, 5초마다 자기 재예약)가 `ServerService::CloseIdleSessions`로 `[Network] IdleTimeoutSec`(60초, 0 = 끔) 동안 수신이 없던 세션을 끊습니다(로그인 전 연결 포함, 대상을 락 안에서 모으고 락 밖에서 끊음 — `Disconnect`가 `ReleaseSession`의 쓰기 락을 잡음). UE 클라이언트는 5초마다 `CS_PING`(하트비트), 봇은 방에 들어간 뒤 `--ping-interval`(1초)마다 보냅니다 — **클라이언트가 한동안 아무것도 보내지 않는 절차(긴 로딩 등)를 만들면 이 시간보다 짧은지 확인합니다.** ② **송신 큐 상한** — `Session::Send`가 큐에 넣은 뒤 쌓인 수가 `[Network] SendQueueLimit`(4000, 0 = 끔)을 넘으면 WARN 로그를 남기고 끊습니다(핑은 보내면서 받지 않는 클라이언트). 지표 `[metrics] conn(sessionObjs/handles idleKick/sendqKick)`: `sessions`는 `Disconnect` 순간 줄어들므로 끊긴 세션이 실제로 사라졌는지는 `sessionObjs`(살아 있는 `Session` 객체 수 — 바닥은 1, Listener가 다음 접속용을 하나 미리 만듦)·프로세스 핸들 수·`sendQ(total)`로 봅니다.
- **세션 & 패킷**: 규칙은 [Server/CLAUDE.md](../Server/CLAUDE.md).
- **수신 버퍼 (SV10, D-364)**: `RecvBuffer::CleanCheck`는 남은 길이를 **위치를 바꾸기 전에** 구하고, 남은 데이터를 맨 앞으로 `memmove`합니다(정리 뒤 `FreeSize() == 크기 - DataSize()`). 옛 코드는 읽기 위치를 먼저 0으로 해서 쓰기 위치가 줄지 않았고, 패킷을 처리한 뒤 잘린 패킷이 남으면(TCP 조각 수신) 처리한 바이트가 다시 데이터로 세어져 연결이 끊겼습니다. 시험은 단위 `RecvBufferTest`와 회귀 `net` 묶음(조각 수신 5경우).
- **접속 받기 (SV10, D-364)**: AcceptEx는 한 번에 하나만 걸고, 걸려 있지 않은 동안 들어온 연결은 OS 대기열에서 기다립니다. `Listener::RegisterAccept`는 반복문입니다 — 세션 생성 실패·AcceptEx 오류는 즉시 3번 다시 하고, 그래도 안 되면 **멈춤**(`_acceptStalled`, Error 로그 1번) 뒤 `AuthLobby::CheckAcceptStall`(1초마다 항상)이 `ServerService::RetryAcceptIfStalled`로 다시 겁니다. 받기 전에 상대가 끊은 연결(`WSAECONNRESET`)은 세지 않고 바로 다시 겁니다(한 번에 64회 상한). 받기 이벤트 `_acceptOver`를 만지는 권리와 리슨 핸들의 락(`_listenLock` — `Close()`와 핸들을 쓰는 호출·실패 계수·멈춤 상태를 직렬화)은 `Listener.h` 머리 주석에 있습니다. 지표 `[metrics] acceptFails`(누적, 0이 정상 — 회귀 `net`이 0을 봄). 시험은 단위 `ListenerTest`(멈춤·재개·종료 겹침 9개).

## 6. Room 부품 상세 (CC8, D-329)

Room 부품의 기본 구조(상속 없는 클래스·`Room& _room`·`unique_ptr` 접근자·잡 스레드에서만 동작)는 [Server/CLAUDE.md](../Server/CLAUDE.md) "Room 부품 지도"에 있고, 여기는 잡 넣기와 수명을 적습니다. 잡은 부품 함수를 그대로 넣습니다: `room->PushJob(&RoomTrade::TradeRequest, ...)` — `PushJob`·`ReserveJob`·`ReserveJobAlways`가 `Part<T>()`로 부품을 찾고, 부품 작업의 owner는 Room의 참조 카운트를 함께 쓰는 별칭 `shared_ptr`이라 수명·닫힘 검사 규칙은 Room 함수와 같습니다. 부품은 Room의 목록을 `_room._players`처럼 읽고(Room이 부품을 friend로 둠), 부품끼리는 서로의 public 함수만 부릅니다.

부품 표(부품별로 맡는 일과 옛 `Room::` 함수)는 [Server/CLAUDE.md](../Server/CLAUDE.md) "Room 부품 지도"에 있습니다.

부품 `RoomXxx`를 추가할 때 고칠 곳(1~7은 `Room.h` 접근자 위 주석과 같고, 8은 프로젝트 파일):
1. `Room.h` 위의 전방 선언 `class RoomXxx;`
2. 접근자 `RoomXxx& GetXxx() { return *_xxxPart; }`
3. 멤버 `unique_ptr<RoomXxx> _xxxPart`
4. `friend class RoomXxx;`(부품이 Room의 private 목록을 만짐)
5. 클래스 아래의 `Part<RoomXxx>()` 특수화 — 빠지면 그 부품 함수를 `PushJob`·`ReserveJob`에 넣는 곳에서 링크 오류
6. Room 생성자에서 부품 만들기(부품 생성자는 `Room&` 저장만 — Room이 만들어지는 중이라 `shared_from_this` 불가)
7. 부품이 오브젝트 목록을 가지면 `Room::Close`에서 비우기(닫힌 Room에 오브젝트를 만드는 함수는 닫힘 검사 — Server/CLAUDE.md "월드·Room·던전")
8. `GameServerLib.vcxproj`·`.filters`에 `.h`·`.cpp` 추가(같은 파일 이름을 두 프로젝트에 만들지 않음, SV2부터 `GameServer.vcxproj`에는 main만)

## 7. DB 연결·스키마·마이그레이션 (A2.5, D-150)

- **영속성(Persistence)**: 연결 문자열은 `ServerConfig.ini`의 `[Database] ConnectionString`(기본 `Driver={ODBC Driver 17 for SQL Server};Server=.\SQLEXPRESS;Database=GameServer;Trusted_Connection=Yes;`)에서 읽습니다 — Windows 통합 인증이라 비밀번호는 없고, 비밀번호가 필요한 DB는 파일 대신 환경변수 `JH_DB_CONNECTION`으로 줍니다(아래 §11 "서버 설정"). 로컬에서 서버를 실행하려면 SQL Server Express(기본 인스턴스명 `SQLEXPRESS`)와 ODBC Driver 17이 설치돼 있고 `GameServer` DB가 있어야 합니다.
- **DB 스키마·SQL 관리 (A2.5, D-150)**: 스키마는 `Server/Database/`에서 관리합니다. `schema.sql` = 새 DB 생성용(최신 버전 행까지 포함), `migrations/NNNN_<날짜>_<내용>.sql` = 기존 DB를 바꾸는 변경(4자리 순번, 한 트랜잭션, 다시 실행해도 안전하게 `IF NOT EXISTS`, 파일 끝에서 자기 `Schema_Version` 행 INSERT, `USE` 문 없음), `migrate.ps1` = 실행기(`-Status`로 상태만 보기, 기본은 `BACKUP DATABASE` 후 남은 것을 순번대로 적용, `-Server`·`-Database`·`-SkipBackup`). 서버는 마이그레이션을 실행하지 않고, 시작할 때 DB의 `MAX(Schema_Version.Version)`이 `DbQueries::DB_SCHEMA_VERSION`과 다르면 오류를 남기고 시작하지 않습니다(`DatabaseWorker::CheckSchemaVersion`). **테이블·열을 바꿀 때는 마이그레이션 파일 + `schema.sql` + `DB_SCHEMA_VERSION` 증가를 한 커밋에서 함께 합니다.** 서버가 실행하는 SQL 문자열은 전부 `Server/GameServer/Db/DbQueries.h`에 둡니다(저장 프로시저 없음, `DatabaseWorker`는 바인딩·실행·결과 전달만). 값은 `?` 파라미터로 넘기고 쿼리에 직접 넣는 것은 서버가 검증한 정수뿐입니다.

- **로그인·가입 절차 (SV1, D-372)**: DB에는 비밀번호 대신 `PasswordSalt`(무작위 16바이트, 16진 32자)·`PasswordHash`(PBKDF2-HMAC-SHA256 32바이트, 16진 64자)·`PasswordIter`(반복 횟수)만 있습니다. 서버는 로그인 때마다 받은 비밀번호로 같은 계산을 다시 해 결과를 상수 시간으로 비교합니다(`Db/PasswordHash`).
  1. 수신 스레드(`Handle_CS_LOGIN`): 더미 치환 → 입력 규칙(`AccountRules`, `AccountTable`) 위반이면 `INVALID_INPUT` → 이미 로그인한 연결이면 `ALREADY_LOGGED_IN` → 로비 잡 `AuthLobby::BeginLogin`.
  2. 로비(`BeginLogin`): 계정 키(ASCII 소문자)로 `LoginGuardTable::TryBegin` — 잠겨 있으면 `LOCKED`, 같은 계정이 확인 중이면 `BUSY`(DB·해시 전에 거부). 통과하면 시도 번호(전역 증가)를 받아 DB 잡 `TryLogin`. 더미는 표를 건너뜁니다.
  3. DB 스레드(`TryLogin`): `SelectAuth`(계정이 없어도 상태 행 하나 — `Fetch`가 끝과 오류를 구분하지 못하므로) → **연결을 반납한 뒤** 해시 검증 → 로비 잡 `OnAuthDone`(결과 집계). 캐릭터 조회는 DB 스레드가 바로 하지 않고 로비가 냅니다(5).
  4. 로비(`OnAuthDone`): 시도 번호가 같을 때만 집계 — 틀림이면 실패 +1(`LoginFailLimit`째에 `LoginLockSec` 잠금), 맞음이면 항목 삭제, 없는 ID·서버 오류는 실패 기록이 없으면 삭제(표가 무한히 자라지 않음). **받은 요청은 연결이 끊겨도 끝까지 판정·집계합니다**(응답만 못 보냄 — 보내고 끊어서 잠금을 피하지 못하게).
  5. 입장 판정(`AuthLobby::StartLoad`·`IsCurrentLoad`): 인증 성공이면 로비가 **조회마다 새 번호**를 붙여 `LoadPlayer`(캐릭터·퀘스트 읽기)를 내고, 결과는 `OnLoginSuccess`/`OnLoadFailed`로 돌아옵니다. 표 둘로 판정합니다 — `_currentLoad`(계정 → 가장 새 조회)와 `_sessionLoad`(세션 → 그 연결의 가장 새 조회). **두 표가 모두 이 번호일 때만** 입장·`SERVER_ERROR`를 정하고, 세션 쪽만 맞으면(다른 연결이 더 새로 인증해 밀려남) `BUSY` 한 번, 그 밖(같은 연결의 더 새 조회가 있음·이미 응답·이미 입장)은 조용히 버립니다. DB 스레드가 여러 개라 결과 순서가 바뀌어도 한 로그인에 응답은 한 번입니다.
  - 중복 접속(`HoldLogin`): 대기자는 비밀번호를 들지 않고 대기 조회 번호(`waiterLoadId`)만 둡니다. 이전 접속의 저장이 끝나면(`RemoveOnline`) 그 번호가 아직 그 연결의 가장 새 조회일 때만(`IsWaiterPending`) 다시 조회하거나(계정에서도 가장 새 조회일 때) `BUSY`를 보냅니다. 대기 뒤 같은 연결이 다시 인증했으면 그 조회가 응답하므로 대기만 풉니다.
  - 저장 전 값 차단: `RemoveOnline`이 계정별 저장 완료 시각(`_closedAtUs`)을 남기고, 그보다 먼저 시작한 조회(`readStartUs`)의 결과는 성공·실패 모두 새 번호로 다시 읽습니다 — 옛 HP·경험치로 들어가 그 값이 다시 저장되지 않게. 알려진 한계: `OnCloseForce`(저장이 `LoginCloseForceSec` 안에 끝나지 않은 사고)로 뺀 경우 그 시각은 실제 저장 완료가 아니고, 1,024건 이상일 때 5분 지난 기록은 지웁니다.
  - 회귀: `login` 묶음 `dup`(기존 접속 킥 후 끊김, 대기자 `SUCCESS` 정확히 1회). 완료 순서를 뒤바꾸는 경우는 로비 단위 시험이 없어(전역 DB 작업자·세션에 묶임) Codex 정적 검토로만 확인했습니다.
  - 가입(`TrySignUP`): DB 연결을 잡기 전에 salt 생성 + 해시 → 계정·캐릭터 INSERT 한 트랜잭션 → 상태 행(`SELECT 1`)을 읽었을 때만 성공.
  - 해시는 평문을 DB에 두지 않기 위한 것이고, 잠금은 온라인 반복 시도 대비입니다. 반복 횟수는 1회입니다(D-374 — 1만 회는 해시가 DB 스레드를 붙잡아 로그인 처리량이 초당 약 1,600명 → 200명으로 떨어짐). 반복 횟수가 지금 값과 다른 계정은 로그인에 성공할 때 `RehashPassword`가 새 salt·횟수로 다시 저장합니다(`PasswordIter`가 읽은 값일 때만, 실패하면 경고만). 알려진 한계: 유출 대비 강도는 거의 없음(현업 권고 60만 회), 잠금은 메모리라 서버를 다시 켜면 풀림.
- **비밀번호 해시 전환 (SV1)**: `migrate.ps1`은 마이그레이션 `NNNN_*.sql` 앞에 같은 순번의 `NNNN_*.py`가 있으면 먼저 실행합니다(실패하면 멈춤). 0012 사전 단계가 평문을 읽어 해시를 채우고 전 행을 다시 계산해 검증한 뒤, 0012 SQL이 검사 → NOT NULL → 평문 열 삭제를 합니다. 반복 횟수는 `PasswordHash.h`의 `ITERATIONS` 한 곳이고 `0012_*.py`·`make_bot_accounts.py`가 이 줄을 읽습니다. **전환 전 백업(`.bak`)에는 평문이 남으므로** 공유하지 않습니다.

## 8. 플레이어 저장 (A2.5, D-151)

- **플레이어 저장 (A2.5, D-151)**: 저장은 Room 잡에서 요청하고 `DatabaseWorker`가 실행한 뒤 결과를 Room 잡으로 돌려줍니다. 진행 상황(`Player::progressSave`, 레벨·경험치·HP, `RoomSaves::RequestProgressSave`)은 `Player::SaveState`(플레이어당 동시 1건, 진행 중 요청은 합침)로 관리하고, `Player::MakeProgressSnapshot()`이 만든 `DB_PlayerProgress`를 `lastSavedProgress`(DB에 있는 값)와 비교해 **다를 때만** 저장하므로 값을 바꾸는 코드에 변경 표시를 넣지 않습니다. 저장 시점은 주기(`RoomSaves::UpdateSaves`, `ServerConfig` `PlayerSaveIntervalSec`)와 방 퇴장이고, 더미 봇(`isDummy`, 전원이 한 행)은 저장하지 않습니다. 저장할 필드를 늘리려면 `DB_PlayerProgress`·`MakeProgressSnapshot`·`DbQueries::UpdatePlayerProgress`·`DatabaseWorker::SavePlayerProgress` 바인딩을 함께 고칩니다. **아이템·골드는 이 스냅숏에 넣지 않습니다**([DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md) "A3.3 구현 메모").

## 9. 몬스터 AI·스폰·안전 구역 (L3, D-193~D-195)

[DESIGN_MONSTER_AI.md](DESIGN_MONSTER_AI.md) "구현 메모"로 옮겼습니다(GP2, 2026-12-06).

## 10. 정상 종료 (CC3, D-330)

신호는 콘솔 Ctrl+C·Ctrl+Break 또는 표준 입력의 `quit` 한 줄(`Utils/Shutdown`, 시험 스크립트는 `Tests/env.sh` `stop_server_quit`)이고, 종료는 main 스레드가 `GameServer.cpp`에서 차례로 합니다: ① 리슨 소켓 닫기(`ServerService::StopAccept`) ② 남은 세션에 사유 없는 `SC_KICK`을 보내고 송신이 끝나기를(최대 1초) 기다린 뒤 끊기 ③ 기존 "접속 해제 = 마지막 저장" 경로가 끝나기를 원자 지표(세션·`WorldRoster`·`ItemOpInFlight`·진행/퀘스트 저장·`DbQueueLen`+`DbJobsRunning`·`AuctionDbInFlight`)가 두 번 연속 0이 될 때까지 대기(상한 `[Network] ShutdownWaitSec`, 넘으면 ERROR) ④ 지표 보고 → `Timer::Stop`(남은 예약 버림) → `DatabaseWorker::Stop`(큐에 남은 작업 실행 뒤) → IOCP 워커(빈 완료 패킷) join → 로그 닫기 → `return 0`.
- 창 닫기는 Windows가 처리기를 약 5초만 기다려 보장이 없습니다. 종료 중 두 번째 Ctrl+C는 기다리지 않고 바로 끝냅니다(멈췄을 때의 탈출구, 마지막 주기 저장 이후 진행은 잃음).

시작 순서 규칙(실패할 수 있는 단계는 스레드보다 먼저)은 [Server/CLAUDE.md](../Server/CLAUDE.md)에 있습니다. 예전에는 `exit()`가 전역 소멸자에서 끝나지 않는 스레드를 join하며 멈췄으나 CC3부터 `Timer`·DB 소멸자가 스레드를 멈춘 뒤 join합니다. 그래도 서버가 뜬 뒤 치명 오류를 끝내는 규칙(`exit()` 금지)은 [Server/CLAUDE.md](../Server/CLAUDE.md)에 있습니다.

## 11. 서버 설정 상세 (ServerConfig.ini, CC4d·D-320)

운영 값(포트, 바인드 IP, 띄울 레벨 `[World] MapName`(맵 리소스 파일 이름 = `WorldTable.MapName` — 로그인 응답 `map_name`으로 클라이언트에 알림, D-185), 워커 수, 송신·타임아웃·DB·로그 설정 — 전체 키는 `ServerConfig.ini`)은 `Data/ServerConfig`(`GServerConfig`)가 시작할 때 읽습니다. 게임 수치는 여기 두지 않고 DataTable에 둡니다. 우선순위(뒤가 앞을 덮어씀): 코드 기본값 → `Server/Data/Config/ServerConfig.ini`(커밋, **작업 폴더가 아니라 exe 위치의 두 단계 위 = Server 루트 기준** — `Utils/ServerPaths`, CC4d·D-320) → 같은 폴더의 `ServerConfig.local.ini`(있으면, 커밋하지 않음) → 환경변수 `JH_DB_CONNECTION` → 명령줄 `--config <경로>`·`--port <n>`. 설정 파일이 없거나 모르는 키·잘못된 값이 있으면 줄 번호와 이유를 출력하고 시작을 중단합니다. 다른 PC에서 봇을 붙이려면 `BindIp=0.0.0.0`. 부하·시험용 `[Debug]` 키(`DummySpawnZone`·`DummyRoom`·`ViewAudit`·`DbSaveDelayMs`·`MoveHandoffDelayMs`·`DbItemFailEvery`)와 `--roll-drops`는 `load-test` 스킬에 있습니다. 새 키는 `ServerConfig.cpp`의 `ApplyFile`과 `Print`에 추가하고 `ServerConfig.ini`에도 적습니다. INI 파서는 ServerCore `Utils/ConfigFile`(값 뒤 주석은 지원하지 않음).

## 12. 로그·지표 (A5.4a·A5.4b, D-303·D-304)

로그 사용 규칙(`LOG_*` 매크로·레벨 기준·와이드 문자열)은 [Server/CLAUDE.md](../Server/CLAUDE.md) "로그 (Logger)"에 있습니다. 게임 스레드는 레벨 확인 → 포맷 → 큐에 넣기만 하고 전용 스레드가 콘솔과 `Log.Dir`(기본 `Server/Saved/Logs/GameServer_<시작시각>.log` — 상대 경로면 `[Paths] SavedDir` 아래, 커밋 안 됨)에 씁니다.

**지표 (`Utils/Metrics`, ServerCore `Network/NetStats`)**: 5초마다 `[metrics]` 로그 한 줄과 `[Paths] SavedDir`(기본 `Server/Saved/`)의 `metrics.csv` 한 행을 남깁니다. `metrics.csv`의 `run_id` 열은 `Logger::StartStamp()`(로그 파일 이름의 시작 시각)이고, 열을 바꾸면 `Metrics.cpp`의 `CSV_HEADER`와 행 출력을 함께 고칩니다(옛 파일은 서버가 `metrics_old_<run_id>.csv`로 옮김). 열 설명과 측정 자료 보관 규칙은 [Docs/TESTING.md](TESTING.md) "부하 테스트 하니스". 틱 지연 분해 `tickSplit`(A5.4a, D-303): 틱 작업마다 타이머 늦음·큐 대기·넣을 때 앞에 쌓인 작업 수(`Job::_aheadAtPush` — `JobQueue::CurrentJob()`으로 작업 안에서 읽음)·직전 틱 이후 받은 이동 수 — 틱 지연이 크면 이것부터 봅니다. **측정은 전원 계획 "고성능"에서 합니다** — "균형 조정"은 같은 일에 CPU를 약 3배 써서 이동 250명부터 틱 지연 p99가 합격선을 넘습니다(D-303). `[Network] TcpNoDelay`는 비교용 키(기본 false, 켜도 차이 없었음). 로그인 처리량(A5.4b, D-304): `loginRate`(accept·로그인 수/s)·`loginMs`(CS_LOGIN → SC_LOGIN 전체 — `GameSession::loginRecvUs`, `TryLogin` 실행, 로비 잡)·`dbWait`(모든 DB 작업의 큐 대기와 큐 길이 최대 — `DatabaseWorker::PushDbJob`이 `Job::_enqueueUs`를 적고 `Run`이 잼). 한꺼번에 몰린 로그인은 DB 큐(연결 수)에서 기다립니다.

## 13. 데이터 테이블 로더

규약·컬럼·로더 동작은 [DESIGN_DATA.md](DESIGN_DATA.md) "서버 로더"에 있고, 아래는 거기에 없는 것만 적습니다.
- 애셋 참조 컬럼은 서버가 무시합니다.
- 맵은 `[Paths] DataRoot`/`Map/<레벨>/`(`GameMap::LoadMapData`).
- 새 테이블은 `DataManager::Init()`에 같은 방식으로 추가합니다.
