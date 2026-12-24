# 서버 구조

서버의 공통 기반인 빌드 구성, 잡 큐와 Room, 송신과 연결, 저장과 DB, 정상 종료, 설정, 로그를 다룹니다. 지킬 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

## 빌드 구성

- 공통 빌드 설정은 `Directory.Build.props/.targets` 한 곳에 둡니다.
- 프로젝트는 `ServerCore`(lib) ← `GameServerLib`(정적 lib, main을 뺀 게임 서버 전부) ← `GameServer`(exe, main만)·`ServerUnitTests`(exe)로 나눕니다. 서버와 단위 시험이 같은 컴파일 결과를 쓰게 하려는 것입니다.
- `ServerCore`는 게임 코드를 모릅니다.
- protobuf·protoc·GoogleTest는 vcpkg가 `Server/vcpkg_installed/`에 받고(기준선 `vcpkg-configuration.json`), 프로젝트는 `JHUseProtobuf`·`JHUseGTest`로 켭니다.
- 외부 라이브러리 버전은 `Server/vcpkg.json` 한 곳에서 정하고, protobuf는 protoc·서버·UE가 모두 그 한 버전을 씁니다. `Server/Scripts/Setup/setup_deps.ps1`이 vcpkg로 받은 것을 UE `ProtobufCore` 모듈로 복사합니다. 서버 단위 시험 전용인 gtest·gmock은 복사하지 않습니다.
- DummyClient는 클라이언트 쪽이라 ServerCore를 쓰지 않습니다. 생성 코드를 쓰는 방식은 [Common/Protocol/AGENTS.md](../../Common/Protocol/AGENTS.md)에 있습니다.
- `Server/Data/`는 실행 때 읽는 파일, `GameServer/Data/`·`DummyClient/Data/`는 읽는 소스 코드입니다.
- 서버·봇은 기본 데이터 경로를 exe 위치 기준으로 찾으므로 작업 폴더와 무관합니다. 서버의 환경변수 `JH_DATA_DIR`이나 봇의 `--data-dir`에 상대 경로를 줄 때만 작업 폴더 기준입니다.

## 잡 큐와 Room

- **JobQueue**: 한 큐의 작업은 여러 워커가 번갈아 맡되 한 번에 하나씩 순서대로 처리됩니다. 큐가 가진 데이터는 그 큐의 작업 안에서만 건드린다는 규칙으로 락 없이 씁니다.
- **Room**: JobQueue 하나와 그 큐가 처리하는 데이터(플레이어·몬스터·드랍·시야)입니다.
  - Room 하나는 한 번에 코어 하나만 쓰므로 병렬성은 레벨 개수가 아니라 Room 하나에 얼마나 많은 일을 넣느냐로 정해집니다.
  - 서로 다른 Room의 대상은 보거나 상호작용할 수 없습니다.
  - 무엇을 한 Room에 묶을지는 성능·작업 비용으로 정하며, 지금은 (채널, 구역)마다 하나(첫 대륙은 마을·사냥터)와 던전 인스턴스마다 하나입니다.

### 실행 포스트와 재시도

- 잡 큐는 실행 표시를 CAS로 켠 스레드만 IOCP에 실행을 포스트합니다.
- 포스트가 실패하면 표시를 되돌리고 타이머로 다시 깨웁니다(`POST_RETRY_MS`마다 하나). 표시만 되돌리면 작업 안에서 다음 회차를 예약하는 주기 작업(`Room::Update`·`AuthLobby::CheckAcceptStall`)이 갇혀 빈 방과 조용한 로비가 바깥 Push 전까지 멈춥니다.
- 재시도는 큐에 작업을 넣지 않고 포스트만 다시 하므로 실패가 이어져도 대기 작업이 늘지 않습니다.
- 실행 중에 워커를 넘기려던 재포스트가 실패하면 그 워커가 계속 처리합니다.
- 재시도 타이머는 main이 워커를 띄우기 전에 `JobQueue::SetPostRetryTimer`로 정합니다.

## Room 부품

`Room`은 기능을 부품 클래스(`Game/Room/Room<기능>`)로 나누고 Room이 하나씩 소유합니다. 부품별 담당은 아래 표에 둡니다.

| 부품 | 담당 |
|---|---|
| `RoomCombat` | 시전·조준·판정·지연 피해·장판·투사체·몬스터 경고 패턴 판정(판정 도형 계산은 `CombatProcessor`) |
| `RoomDrops` / `RoomNpcs` | 바닥 드랍 / 마을 NPC의 생성·제거·시야 |
| `RoomGrowth` | 경험치 분배·반영, HP/MP 회복 |
| `RoomSaves` | 진행·액티브 칸 저장, `NotifyClosedIfDone`, `CheckDbResultOwner` |
| `RoomItems` | 아이템 요청 공통(`CheckItemRequest`·`StartItemOp`·`OnItemOpDone`)과 장착·지급·칸 옮기기·줍기·버리기·사용·액티브 칸 배치·로그인 장비 보정 |
| `RoomTrade` | 1:1 거래, `IsItemInTrade`·`CancelTradeOf` |
| `RoomShop` / `RoomAuction` / `RoomQuest` | 상점 / 경매 / 퀘스트 요청과 각자의 결과 반영. `RoomQuest`는 처치 집계와 진행 저장도 맡습니다 |
| `RoomTransfer` | Room 간 이동·로딩 대기·포털·부활·내보내기·던전 상태·시작 지점 |

- 부품 함수를 잡으로 넣을 때 owner는 Room의 참조 카운트를 함께 쓰는 별칭 `shared_ptr`이라 수명 규칙이 Room 함수와 같습니다. 함수별 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#room-수명이동던전)에 있습니다.
- 부품은 Room의 friend라 `_room._players`처럼 Room 목록을 락 없이 바로 읽습니다. 모두 같은 Room 잡 스레드에서 돌기 때문에 안전합니다.

## 송신

- 잡 큐 안의 송신은 세션별로 묶습니다. `SendFlushIntervalMs`는 마지막 송신 이후 다음 묶음을 보낼 수 있는 간격이며, 실제 송신 시각은 작업 완료와 워커 일정에도 좌우됩니다.
- 잡 큐 안의 `Session::Send`는 패킷을 세션에 쌓고 해당 세션을 잡 큐의 송신 목록에 한 번만 등록합니다. 잡 큐 밖에서는 대기열에 넣은 뒤 즉시 전송을 시도합니다.
- `Session::ForceClose`가 도착을 보장하지 못하는 것은, 종료 직전 전송을 시도해도 진행 중인 송신은 연결 해제 때 취소될 수 있고 그 뒤를 기다리는 패킷은 송신 큐에 남을 수 있기 때문입니다. 꼭 닿아야 하는 패킷을 보내는 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#송신과-연결)에 있습니다.

## 이동 묶음

- `Room::QueueMove`는 대상 id만 표시해 두고 `[Network] MoveBatchMs` 뒤 대상마다 `MoveEntry`를 한 번 직렬화해 수신자별 `SC_MOVE_BATCH`로 보냅니다. 같은 간격 안에서 대상은 마지막 상태만 갑니다. `MoveBatchMs`가 0이면 묶지 않고 바로 `SC_MOVE_OBJECT`를 보냅니다.
- `Room::BroadcastAOI`는 그 대상의 이동이 묶음에서 기다리고 있으면 먼저 보냅니다. 공격·순간이동·피해가 앞선 이동보다 먼저 닿지 않게 하려는 것이고, 횟수는 지표 `moveBatch`의 `early`로 봅니다.
- 본인 위치 보정, `SC_TELEPORT`, `SC_REVIVE`, 시야 진입 `SC_ADD_OBJECT`는 이동 묶음에 넣지 않고 바로 보냅니다.
- 클라이언트가 이동 묶음(`MoveEntry`)에서 읽는 것은 id·위치·`target_id`뿐입니다. 새 필드를 읽게 될 때 함께 고칠 곳은 [Server/AGENTS.md](../../Server/AGENTS.md)의 "송신과 연결"에 있습니다.

## 판정 거리

- 서버의 전투·시야 판정과 이동 예산은 모두 x·y 거리만 씁니다. 높이는 이동 목표나 도착 자리의 내비메시 바닥을 고를 때와 저장할 높이를 바로잡을 때만 봅니다. 높이를 거리 판정에 넣게 되면 내비메시 높이가 지형과 어긋난다는 점([World.md](World.md#내비메시))과 클라이언트 표시 높이를 함께 검토합니다.
- 이동 패킷의 높이를 바로잡는 방식은 [Movement.md](Movement.md#높이)에 있습니다.

## 연결 끊기

- 연결을 끊을 때는 이미 등록된 비동기 입출력을 `CancelIoEx`로 취소해 완료 처리에서 세션 참조를 놓게 합니다. 상대가 데이터를 받지 않아도 세션·소켓·송신 버퍼를 정리할 수 있어야 합니다.
- 소켓·패킷 크기·수신 버퍼 오류로 끊는 것 말고, 서버 공통으로 끊는 조건은 둘입니다. 중복 로그인이나 로딩 시한 초과처럼 게임 쪽이 끊는 경우는 각 기능 문서에 있습니다.
  - 유휴 타임아웃: 무엇이든 받으면 마지막 수신 시각을 갱신하고, 로비 예약 잡이 `IdleTimeoutSec`(0이면 끔) 동안 수신이 없던 세션을 로그인 전 연결까지 포함해 끊습니다.
  - 송신 큐 상한 `SendQueueLimit`: 핑은 보내면서 받지 않는 클라이언트는 유휴 타임아웃에 걸리지 않고 `WSASend`가 끝나지 않아 큐만 쌓이므로 상한을 넘으면 끊습니다.

## 접속 받기

- 리슨 소켓에는 `AcceptEx`를 한 번에 하나만 등록합니다. 다음 수락이 등록되기 전 도착한 연결은 운영체제의 수신 대기열이 수용하는 범위에서 기다립니다.
- 세션 생성이나 `AcceptEx` 등록에 실패하면 즉시 세 번까지 다시 시도합니다. 계속 실패하면 워커의 반복을 멈추고 로비가 1초마다 수락 재개를 시도합니다. 일시적 실패에서는 회복하고, 자원이 부족할 때는 워커를 계속 붙잡지 않으려는 것입니다.
- 받기 전에 상대가 끊은 연결(`WSAECONNRESET`)은 그 연결 하나만의 문제라 실패로 세지 않고 바로 다시 겁니다. 연달아 64번을 넘으면 실패로 셉니다. 지표 `acceptFails`는 0이 정상입니다.

## 플레이어 상태와 저장

- 최종 스탯은 기본 스탯 + 장비 보너스이며 서버가 계산해 보냅니다. 클라이언트는 받은 값을 표시만 합니다.
- 플레이어 저장은 Room 잡이 요청하고 `DatabaseWorker`가 실행한 뒤 결과를 요청한 Room 잡으로 돌려줍니다.
- 진행·액티브 칸·퀘스트 저장은 종류마다 동시에 1건만 보내고, 진행 중에 온 요청은 끝난 뒤 최신 값 한 번으로 합칩니다. DB 스레드가 여럿이라 연달아 보내면 옛 값이 나중에 쓰일 수 있기 때문입니다.
- 플레이어 저장은 지금 값의 스냅숏을 DB에 있는 값(`lastSaved*`)과 비교해 다를 때만 보냅니다. 그래서 필드마다 변경 표시를 둘 필요가 없습니다.
- 진행 저장(레벨·경험치·HP) 시점은 주기(`PlayerSaveIntervalSec`), 접속 종료로 방을 떠날 때, 퀘스트 보상 경험치를 받은 직후입니다. 마지막 시점의 이유는 [Quest.md](Quest.md#완료)에 있습니다.
  - 액티브 칸은 바뀔 때마다, 퀘스트 진행은 [Quest.md](Quest.md#진행-저장)의 시점에 저장합니다.
- 더미 봇은 전원이 한 행을 쓰므로 저장하지 않습니다.

## DB 스키마

- `Server/Database/schema.sql`은 새 DB를 만드는 용도이고 최신 버전 행까지 넣습니다. `migrations/NNNN_<날짜>_<내용>.sql`은 이미 있는 DB를 바꾸는 용도입니다.
- SQL만으로 못 하는 데이터 전환은 같은 순번의 `NNNN_*.py` 사전 단계로 만들고, 그 SQL에 `-- requires-pre-step` 줄을 넣어 사전 단계 없이 적용되지 않게 합니다.
- `migrate.ps1`은 백업 뒤 남은 마이그레이션을 순번대로 적용하며 사전 단계를 SQL보다 먼저 실행합니다.

## 정상 종료

- 정상 종료를 시작하면 새 접속을 막고 남은 세션에 `KICK_REASON_NONE`으로 `SC_KICK`을 보냅니다. 로컬 송신 완료를 최대 1초 기다린 뒤 연결을 끊어 평소의 퇴장 저장을 시작합니다.
- 정상 종료는 세션·접속 명부·아이템 작업·진행 및 퀘스트 저장·DB 대기 및 실행·경매 DB 작업의 지표가 두 번 연속 모두 0이 될 때까지 기다리며, 대기 기한은 `ShutdownWaitSec`로 정합니다. 두 번 연속을 보는 것은 결과 처리 중 후속 저장이 생기는 사이의 일시적인 0을 종료 완료로 오인하지 않기 위해서입니다.
- 플레이어 정리가 끝나면 지표 보고를 마치고 타이머의 남은 예약을 폐기한 뒤 DB 큐에 들어간 작업을 마칩니다. DB 결과를 받을 입출력 워커는 그 뒤에 종료하고 로그를 마지막에 닫습니다. 결과를 만드는 스레드보다 결과를 받을 워커가 먼저 멈추지 않게 하려는 것입니다.
- 콘솔 창을 닫아 끄면 Windows가 처리기를 약 5초만 기다리므로 종료 저장이 보장되지 않습니다. 서버는 Ctrl+C나 콘솔 `quit`으로 끕니다.
- 종료 중 두 번째 Ctrl+C는 기다리지 않고 바로 끝냅니다. 응답 없는 DB 등으로 종료가 멈췄을 때의 탈출구입니다. 아직 저장하지 못한 레벨·경험치·HP 같은 진행은 잃지만, DB에 확정된 아이템·골드는 남습니다.

## 설정

- 설정은 뒤가 앞을 덮습니다. 코드 기본값, `Server/Data/Config/ServerConfig.ini`(커밋, exe 위치 기준으로 찾음), 같은 폴더의 `ServerConfig.local.ini`(커밋하지 않음), 환경변수 `JH_DB_CONNECTION`, 명령줄 `--port <n>` 순서입니다. `--config <경로>`는 읽을 설정 파일을 바꿉니다.
- `[World] MapName`은 처음 들어가는 레벨이자 맵 리소스 파일 이름이고 `WorldTable.MapName`과 같아야 합니다(쓰는 곳은 [World.md](World.md#room-구성)). 로그인 응답의 `map_name`으로 클라이언트에 열 레벨을 알립니다. 맵 데이터는 `[Paths] DataRoot` 아래 `Map/<레벨>/`에 둡니다.
- 다른 PC에서 봇을 붙이려면 `BindIp=0.0.0.0`으로 둡니다.
- `[Network] TcpNoDelay`는 비교용 키이고 기본은 false입니다.

## 로그

- 게임 스레드는 로그를 레벨 확인·포맷·큐 넣기까지만 하고, 콘솔과 로그 파일(기본 `Server/Saved/Logs/`) 출력은 전용 스레드가 합니다. 큐가 가득 차면 게임 스레드를 막지 않고 버린 뒤 그 수를 셉니다.
