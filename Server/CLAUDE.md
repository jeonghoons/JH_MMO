# Server/CLAUDE.md

`Server/` 작업 때 지키는 규칙·함정과 폴더 지도입니다. 배경·이유와 공통 기반 상세는 [Docs/SERVER_INTERNALS.md](../Docs/SERVER_INTERNALS.md), 기능 설계는 각 `Docs/DESIGN_*.md`에 있습니다.

## 폴더 지도

```
Server/
├─ Server.sln, Directory.Build.props/.targets(공통 빌드 설정 한 곳), vcpkg.json(protobuf·gtest 버전, UE와 공통)
├─ ServerCore/          [lib] 네트워크 — IOCP·세션·잡 큐·타이머·DB 연결·로거. 게임 코드를 모름
├─ GameServer/          GameServerLib.vcxproj [lib] main 뺀 전부 · GameServer.vcxproj [exe] main만
│                       Game/ · Data/(로더 소스) · Db/ · Packet/ · Protocol/Generated/ · GameGlobals.cpp
├─ Tools/DummyClient/   [exe] 시험 봇 · Tools/NavGenerator/ [exe] 내비메시 생성
├─ Data/                런타임 데이터 — Config/ServerConfig.ini · Map/<레벨>/(_Geo.nav·_Logic.json)
├─ Database/            schema.sql · migrations/ · migrate.ps1
├─ Tests/               env.sh · Integration/regress.sh · Load/load.sh · Unit/(GoogleTest)
├─ Scripts/             Setup/setup_deps.ps1 · MapExport.bat
└─ (git 제외) Binaries/ Intermediate/ vcpkg_installed/ Saved/(로그·metrics·잠금)
```
- `Server/Data/`는 실행 때 읽는 파일, `GameServer/Data/`·`DummyClient/Data/`는 읽는 소스입니다. 서버·봇은 exe 위치 기준으로 찾으므로 작업 폴더와 무관합니다.

## 빌드 & 실행

절차는 `run-server` 스킬, 시험은 `load-test` 스킬입니다.
- **새 `.cpp`·`.h`는 `GameServerLib.vcxproj`와 `.filters`에 같은 폴더로 넣습니다.** 정적 lib이라 **자기 등록식 전역 객체(정적 초기화로만 효과가 나는 것)를 만들지 않고** main이 부르는 `Init`으로 등록합니다.
- 단위 시험은 게임 코드면 GameServer `pch.h`, 네트워크만이면 `CorePch.h`를 gtest보다 먼저 include하고, 전역 서비스는 `nullptr`인 채로 시험합니다.
- **NavGenerator**는 UE 맵 지오메트리를 다시 export할 때마다 재실행합니다(`nav-export` 스킬). 내보내는 것은 **캐릭터가 부딪히는 메시와 지형(충돌 켜짐 + Pawn Block)만**입니다 — 어긋나면 지나갈 수 있는 곳에서 플레이어가 끌려갑니다. **`NavmeshManager::CanMove`를 고치면 `NavQuery.cpp`의 `move`도 고칩니다.**
- 봇이 새 패킷을 받으면 `BotPacketHandler.cpp`의 `HandlePacket`, 보내면 `BotWorker.cpp`의 `WorkerMain`에 넣습니다.
- 생성된 `.pb.h`/`.pb.cc`는 손으로 고치지 않습니다. `SerializeToArray` 등의 `[[nodiscard]]` 반환값을 버릴 때는 이유를 적고 `(void)`로 밝힙니다.

## 구조와 동시성

- 의존은 GameServer → ServerCore 한 방향입니다. **ServerCore는 Protocol·게임 헤더를 include하지 않고** 가상 훅이나 `SessionFactory` 주입으로 연결합니다.
- `#include`는 프로젝트 루트 기준 경로입니다. **두 프로젝트에 같은 파일 이름을 만들지 않습니다**(include 경로가 겹침).
- **Job/JobQueue**: `Room`·전역 서비스의 상태는 자기 잡 큐의 잡(`PushJob`/`ReserveJob`) 안에서만 바꿉니다. 잡 밖에서 바꾸면 레이스가 납니다.
- **송신 묶기**: 잡 큐 안의 `Send`는 모였다가 최대 `SendFlushIntervalMs` 늦게 나갑니다.
  - ① 보낸 직후 `Disconnect`하면 버려지므로 끊기 전 패킷은 `Session::ForceClose`로 보냅니다. 그래도 도착은 보장되지 않으므로, 꼭 닿아야 하면 `HasPendingSend()`가 false가 된 뒤 끊습니다.
  - ② **잡 큐(Room 등)를 없앨 때는 그 큐의 작업 안에서 `JobQueue::CloseSendBatch()`를 먼저 부릅니다.** 빠지면 남은 세션의 송신이 조용히 멈춥니다.
- **이동 묶음**: 다른 사람에게 보일 이동은 `BroadcastAOI`가 아니라 `Room::QueueMove`로 보냅니다. 클라이언트가 이동 패킷의 새 필드를 읽게 되면 `MoveEntry`에도 넣습니다.
- **연결 정리**: `Disconnect`는 세션당 한 번, `OnDisconnected` → 목록에서 빼기 → `shutdown(SD_BOTH)` + `CancelIoEx` 순서입니다. **클라이언트가 아무것도 보내지 않는 절차(긴 로딩 등)는 `IdleTimeoutSec`보다 짧아야 합니다.**
- **접속 받기**: **`Listener.h` 머리 주석의 `_acceptOver` 소유권과 `_listenLock` 범위를 지킵니다.** 리슨 소켓을 쓰는 호출은 같은 락 안에서 `_closing`을 봅니다.
- **세션 포인터**: `GetPlayer()`(`atomic<shared_ptr>`)·`GetCurrentRoom()`(`atomic<weak_ptr>`)은 **핸들러 안에서 한 번만 읽어 지역 변수로 씁니다.**
- **시야(AOI)**: **위치를 바꾸면 이동이 끝난 뒤 반드시 `UpdateMap`을 부릅니다**(늦으면 경계 판정이 틀림, `[Debug] ViewAudit`로 확인). 플레이어 위치를 바꾸는 경로를 추가하면 그 뒤 `UpdateDropView`·`UpdateNpcView`도 부릅니다. **드랍·NPC는 `_objects`에 넣지 않습니다**(전투·시야가 `Character`로 바로 캐스팅).
- **이동 검증**: `Room::PlayerMove`가 `MovementTable`의 `Server*` 열과 스탯 `MoveSpeed`로 검증합니다. **플레이어 위치를 정하는 새 경로는 z를 캡슐 중심(바닥 + `ServerStandUpCm`)으로 넣습니다** — 바닥 그대로면 원격 화면에서 묻힙니다.

## Room 부품 지도

`Room`은 기능을 부품(`RoomCombat`·`RoomDrops`·`RoomNpcs`·`RoomGrowth`·`RoomSaves`·`RoomItems`·`RoomTrade`·`RoomShop`·`RoomAuction`·`RoomQuest`·`RoomTransfer`)에 나눕니다. 부품은 **모두 그 Room의 잡 스레드에서만** 돌고(락 없음), 잡은 `room->PushJob(&RoomTrade::TradeRequest, ...)`처럼 넣으며, 부품끼리는 public 함수만 부릅니다. 부품을 추가할 때 고칠 곳은 `Room.h` 접근자 위 주석에 있고, 부품 생성자는 `Room&` 저장만 합니다(`shared_from_this` 불가). 부품별 담당은 SERVER_INTERNALS에 있습니다.

## 월드·Room·던전

- **전역 서비스**(`WorldService`·`AuthLobby`·`AuctionService`)의 상태는 서비스 잡 안에서만 만집니다. **`WorldService`·`AuctionService`는 `Player` 필드를 직접 쓰지 않습니다**(로그인 때 `AuthLobby`가 `Player`를 만드는 것만 예외). 로비는 `RegisterPlayer`를 `session->SetPlayer` 앞에서 넣습니다. **Room 안 코드는 `GServerConfig.mapName` 대신 `Room::GetWorldData()`를 씁니다.**
- **구역별 Room**: **마커를 쓰는 코드에는 `GameMap::InArea(marker.Area)` 검사를 넣습니다**(마커는 레벨 전체로 보관). ① **`Player` 필드는 소유 Room(`GetCurrentRoom()`) 잡에서만 만집니다.** ② **DB 결과는 요청한 Room으로 돌아오므로 떠나기 전 DB 작업이 0건이어야 하고**, 이동 중(`roomMove.Active()`)에는 새 DB 작업을 시작하지 않습니다. 이동 입장은 보정 순번을 +1만 합니다(0으로 되돌리면 클라이언트 이동이 전부 버려짐).
- **Room 닫기**: 닫힌 뒤에도 돌아야 하는 예약은 `ReserveJobAlways`. **오브젝트를 만드는 함수를 추가하면 닫힘 검사를 넣고 `Close`에서 비우는 목록에도 넣습니다.** "방에 사람이 없다"는 로딩 대기(`RoomTransfer::_loading`)도 봅니다.
- **이동 취소·명부 삭제 경로를 추가하면** 인스턴스 자리 반납과 파티·초대 정리를 함께 넣습니다(빠지면 인스턴스가 닫히지 않음). 파티의 권위는 `WorldService`, Room은 `partyId` 사본(`seq`가 큰 것만 적용)입니다.
- **포털** 도착지는 `RoomTransfer::ResolvePortalTarget` 한 곳에서만 정합니다.
- **방에서 빼기**: 새 기능(운영자 추방 등)은 접속을 끊으면 `Session::ForceClose` → `PlayerLeaveRoom`, 접속은 두면 `RoomTransfer::EjectPlayer`(마을), 일반 이동은 `BeginMove`를 탑니다. 새 경로를 만들면 `PlayerLeaveRoom`의 처리를 모두 넣어야 합니다.
- **DB 작업·방 떠나기 경로 추가 체크리스트**: 새 저장 종류·아이템 작업이면 ① `Player::HasUnfinishedWork()`에 넣고 ② 시작 전에 `roomMove.Active()`를 보고 ③ 결과 처리 끝에서 `RoomTransfer::TryAdvanceMove`·`RoomSaves::NotifyClosedIfDone`을 부르고 ④ 종료 대기 조건(원자 지표)에 진행 수를 넣습니다. 방을 떠나는 경로는 ③의 `NotifyClosedIfDone`만입니다. 빠지면 Room 이동이 멈추거나, 다음 로그인이 `LoginCloseForceSec`까지 막히거나, 정상 종료가 기다리지 않습니다(종료 전용 저장은 없음).

## DB와 아이템

- **로그인**: **`LoginGuardTable::TryBegin`을 통과한 시도는 어느 경로로 끝나든 같은 시도 번호로 `OnAuthDone`에 돌아와야 합니다**(빠지면 재시작 전까지 `BUSY`). 연결이 끊겨도 받은 요청은 끝까지 판정·집계합니다. 반복 횟수는 `PasswordHash.h` `ITERATIONS` 한 곳(스크립트가 이 줄을 읽음).
- **스키마**: **테이블·열을 바꾸면 마이그레이션 파일 + `schema.sql` + `DB_SCHEMA_VERSION` 증가를 한 커밋에서 합니다**(버전이 다르면 서버가 시작하지 않음). SQL은 전부 `Db/DbQueries.h`, 값은 `?` 파라미터(직접 넣는 것은 검증한 정수뿐).
- **플레이어 저장**: DB 값과 다를 때만 저장하므로 변경 표시가 필요 없습니다. 필드를 늘리면 `DB_PlayerProgress`·`MakeProgressSnapshot`·`UpdatePlayerProgress` 쿼리·`SavePlayerProgress` 바인딩을 함께 고칩니다. **아이템·골드는 이 스냅숏에 넣지 않습니다.**
- **아이템 작업**: **권위는 DB** — `StartItemOp`(한 트랜잭션) → `OnItemOpDone`이 **성공일 때만** 메모리·패킷 반영, 플레이어당 1건. **성공 상태 행을 읽었을 때만 성공**입니다(`Execute`는 배치 첫 문장만 알려 줌). 새 작업은 `ItemOpKind`·`DB_ItemOp` 필드·`DbQueries` 쿼리·`RunItemOp` 분기·`ApplyItemOpResult` 분기와 `Apply*Result`를 함께 넣고, 핸들러는 `CheckItemRequest` → 검증 → `StartItemOp` 순서입니다.
- **칸**: 장착·칸 맞바꿈은 UPDATE 한 문장입니다(나누면 유니크 인덱스를 어김). `sqlcmd`로 `Player_Item`을 고칠 때는 `-I`.
- **장착**: 무기 슬롯 작업이 DB에 가 있는 동안(`weaponSwapPending`)은 시전을 받지 않습니다.
- **거래**: **아이템을 인벤토리 밖으로 내보내는 요청을 추가하면 `RoomTrade::IsItemInTrade` 검사를 넣습니다.**
- **상점**: 열린 상태 없이 요청마다 `CheckShopRequest`. `NpcEnterRoom`·`NpcMove`는 몬스터용입니다.
- **경매장**: **서비스가 거부해 DB에 가지 않아도 반드시 `OnItemOpDone`으로 돌려줍니다**(빠지면 `inFlight`가 남아 로그인·이동·던전 닫기가 막힘). 경매 DB 작업은 `TryBeginDbWork`를 통과하고 **결과를 받는 곳에서 반드시 `EndDbWork`**(복구 읽기 `VerifyListing`·`ResyncSeller`만 예외).
- **퀘스트**: 요청은 `CS_QUEST_REQUEST` 하나, 할 일은 서버 상태가 정합니다. 보상 칸은 회수를 적용한 사본으로 계획합니다. **`ApplyItemOpResult`의 "방에 없으면 건너뜀"을 퀘스트 완료에 두면 보상 경험치가 사라집니다**(경험치는 트랜잭션 밖).

## 전투·몬스터

- **`CastSkill`에 거부 조건을 추가하면 조용히 `return`하지 말고 `reject(사유)`**를 부릅니다(빠지면 클라이언트가 2초 동안 시전 못 함).
- **몬스터를 월드에서 빼는 경로를 추가하면 `Room::MonsterIds().Release`**를 함께 부릅니다(id 범위는 `Room.h` 머리, 빠지면 회귀 종료 점검 실패).
- 스킬 판정은 대상의 `GetBodyRadius()`를 범위에 더하므로 **새 판정 경로도 더합니다.** 몬스터가 대상을 잡거나 피해를 주고받는 경로에는 `Monster::IsTargetable`·안전 구역 검사를 넣습니다.

## 설정·종료·로그

- **ServerConfig.ini**에는 운영 값만, **게임 수치는 DataTable**에 둡니다. **새 키는 `ServerConfig.cpp`의 `ApplyFile`과 `Print`에 넣고 `ServerConfig.ini`에도 적습니다.** 값 뒤 주석은 지원하지 않고, 모르는 키면 시작을 멈춥니다. 비밀번호가 든 연결 문자열은 파일 대신 `JH_DB_CONNECTION`.
- **시작 순서**: 실패할 수 있는 단계(설정 → DataTable → 포트 → DB)는 스레드를 만들기 전에 둡니다.
- **종료**: 서버가 뜬 뒤의 치명 오류는 `exit()` 대신 `Shutdown::Request`(`exit()`는 마지막 저장을 건너뜀).
- **로그**: `cout`/`printf` 대신 `LOG_DEBUG/INFO/WARN/ERROR("카테고리", "형식 {}", 값)`. 플레이어·연결·패킷마다 남는 로그는 Debug, 시작·로드·지표는 Info, 비정상 입력은 Warn, 실패는 Error. 와이드 문자열은 `Utils::WStringToUTF8`.
- **지표**: 열을 바꾸면 `Metrics.cpp`의 `CSV_HEADER`와 행 출력을 함께 고칩니다. **측정은 전원 계획 "고성능"에서 합니다**("균형 조정"은 틱 지연을 부풀림). 접속이 모두 끝난 뒤 0(또는 서로 같아야) 정상인 칸(`roomMove` 뒤 셋, `roomsAlive` = `rooms`, `dungeon now`, `party` 앞 셋, `auction dbInFlight`, `quest inflight`, `login forced`)이 어긋나면 정리 경로가 빠진 것입니다.
- **인코딩**: 소스·로그·Protobuf 문자열은 UTF-8(`/utf-8`). `WCHAR` 변환은 `CP_UTF8`, `CP_ACP` 금지.

## 데이터 테이블 (CSV 로더)

`Common/DataTable/*.csv` 규약은 [Docs/DESIGN_DATA.md](../Docs/DESIGN_DATA.md). 새 테이블은 `ServerData.cpp`에 `DataManager::LoadXxxTable(dir)`(표 하나 = 함수 하나)을 만들어 `Init()`에서 참조하는 표 뒤에 부르고, 참조하는 표를 함수 위 주석에 적습니다. 열거형 switch에는 `default`를 두지 않습니다(빠진 case = 오류 C4062).
