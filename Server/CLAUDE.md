# Server/CLAUDE.md

이 문서는 `Server/` 디렉토리에서 작업할 때 참고하는 가이드입니다. 프로젝트 전체 구조는 [루트 CLAUDE.md](../CLAUDE.md)를 참고하세요.
여기에는 폴더 지도·빌드 요약·구조 규칙·함정과, 기능마다 **지켜야 할 규칙 한 문장 + 상세가 있는 곳**만 둡니다. 공통 기반의 구현 상세는 [Docs/SERVER_INTERNALS.md](../Docs/SERVER_INTERNALS.md), 기능별 상세는 각 설계 문서의 "구현 메모" 절에 있습니다(D-333).

## 폴더 지도 (CC4, D-319~D-324)

```
Server/
├─ Server.sln                 가상 폴더 1.Core / 2.Game / 3.Tools (x64만)
├─ Directory.Build.props/.targets  공통 빌드 설정(출력·C++20·vcpkg 연결)
├─ vcpkg.json, vcpkg-configuration.json  protobuf 버전(서버·UE 공통의 한 곳)
├─ ServerCore/                [lib] 네트워크 라이브러리 — IOCP·세션·잡 큐·타이머·DB 연결·로거. 게임 코드를 모름
├─ GameServer/                게임 서버 — 프로젝트 둘(SV2, D-367): GameServerLib.vcxproj [lib] main을 뺀 전부 · GameServer.vcxproj [exe] GameServer.cpp(main)만
│                             Game/(Room·로비·월드) · Data/(테이블·설정 로더 소스) · Packet/ · Protocol/Generated/(생성 코드) · GameGlobals.cpp(전역 정의)
├─ Tools/
│  ├─ DummyClient/            [exe] 시험 클라이언트(봇) — 기본 창 없는 부하 모드, --view 창 모드 · Data/는 봇 데이터 로더 소스
│  └─ NavGenerator/           [exe] 내비메시(.nav) 생성 도구
├─ Data/                      런타임 데이터(git 추적) — Config/ServerConfig.ini(+ git 밖 .local.ini) · Map/<레벨>/(_Geo.nav·_Logic.json)
├─ Database/                  schema.sql · migrations/ · migrate.ps1
├─ Tests/                     시험 실행기 — env.sh(경로 한 곳) · Integration/(회귀 regress.sh) · Load/(램프 load.sh) · Unit/(GoogleTest 단위 시험, ServerCore·GameServerLib 링크)
├─ Scripts/                   Setup/setup_deps.ps1(새 clone 1회) · MapExport.bat
├─ ThirdParty/                소스로 함께 빌드하는 외부 코드(Detour·Recast·Json, 각 LICENSE·VERSION)
└─ (git 제외) Binaries/ Intermediate/ vcpkg_installed/ Saved/(로그·metrics, 지워도 됨) PerfResults/(새 측정 원자료) PerfArchive/(옛 측정 zip을 푸는 곳)
```
- `Data/`라는 이름이 세 곳에 있습니다: `Server/Data/`는 **실행할 때 읽는 파일**, `GameServer/Data/`와 `Tools/DummyClient/Data/`는 그것을 읽는 **소스 코드** 폴더입니다.
- 저장소 최상위 `Tools/`(Balance·Benchmark·BotPack·Demo — Python·PowerShell 도구)와 `Server/Tools/`(C++ 프로젝트)는 다른 폴더입니다.
- 서버·봇은 **exe 위치 기준**(`Binaries/<구성>/../..` = `Server/`)으로 설정·데이터를 찾으므로 작업 폴더와 무관합니다. 옛 경로 → 새 경로 대응은 [Docs/TESTING.md](../Docs/TESTING.md) 머리의 표.

## 빌드 & 실행

빌드·실행·종료 절차는 `run-server` 스킬에 있습니다. 공통 빌드 설정은 `Server/Directory.Build.props` 한 곳이고 프로젝트마다 따로 적지 않습니다. 의존성(vcpkg·protobuf 36.x) 상세는 [SERVER_INTERNALS §1](../Docs/SERVER_INTERNALS.md).

- `GameServer` (`Server/GameServer/GameServer.vcxproj`) — 실제 게임 서버 exe, `GameServer.cpp`(main)만 컴파일하고 `GameServerLib`·`ServerCore`를 링크합니다.
- `GameServerLib` (`Server/GameServer/GameServerLib.vcxproj`) — 게임 서버 본체 정적 lib(main을 뺀 소스 전부·pch·Detour·생성 코드, 전역 정의는 `GameGlobals.cpp`). 서버 exe와 단위 시험이 같은 lib을 링크합니다(SV2, D-367). **게임 서버의 새 `.cpp`·`.h`는 이 프로젝트에 넣습니다.**
- `DummyClient` (`Server/Tools/DummyClient/`) — 시험 봇(기본 부하 모드, `--view` 창 모드). ServerCore를 쓰지 않고 생성 코드를 직접 컴파일합니다(폴더 [SERVER_INTERNALS §2](../Docs/SERVER_INTERNALS.md), 새 패킷은 `gen-packets` 스킬).
- `ServerUnitTests` (`Server/Tests/Unit/`) — GoogleTest 단위 시험(ServerCore·GameServerLib 링크, 솔루션 가상 폴더 `4.Tests`). 빌드한 뒤 `Binaries/<구성>/ServerUnitTests.exe`를 실행합니다(SV10·SV2). 게임 코드를 쓰는 시험은 GameServer의 `pch.h`를 gtest보다 먼저 include하고, 전역 서비스(`GRoomManager` 등)는 `nullptr`인 채로 시험합니다. 푸시하면 GitHub Actions(`.github/workflows/server-ci.yml`)가 Release 빌드 + 단위 시험을 돌립니다(회귀·부하는 로컬).
- `NavGenerator` (`Server/Tools/NavGenerator/`) — 내비메시 생성 도구. **UE에서 맵 지오메트리를 다시 export할 때마다 재실행해야 합니다**(실행법·출력·`--query` 모드는 `nav-export` 스킬). 내보내는 지오메트리는 **UE에서 캐릭터가 부딪히는 메시와 지형(스태틱메시·ISM·Landscape, 충돌 켜짐 + Pawn Block)만**입니다 — 서버 이동 검증이 이 내비메시를 쓰므로 기준이 어긋나면 지나갈 수 있는 곳에서 플레이어가 끌려갑니다(좌표 변환은 [DESIGN_CONTROL_CAMERA](../Docs/DESIGN_CONTROL_CAMERA.md) 서버 권위 이동 5). **`NavmeshManager::CanMove`를 고치면 `NavQuery.cpp`의 `move`도 같이 고칩니다**(두 프로젝트가 코드를 공유하지 않음).

시험은 `Server/Tests/`의 실행기(회귀 `Integration/regress.sh`, 램프 `Load/load.sh`)와 봇·UE 클라이언트로 합니다 — 절차는 [Docs/TESTING.md](../Docs/TESTING.md)와 `load-test` 스킬.

프로토콜(생성된 `.pb.h`/`.pb.cc`)은 `Server/GameServer/Protocol/Generated/`에 복사되어 들어옵니다. **36.x는 `SerializeToArray` 등에 `[[nodiscard]]`가 붙어 있으므로 반환값을 버릴 때는 이유를 적고 `(void)`로 밝힙니다.** 이 파일들은 [Common/Protocol/CLAUDE.md](../Common/Protocol/CLAUDE.md)에서 관리하며, 절대 손으로 수정하지 마세요.

## 서버 아키텍처

**계층과 폴더 (2026-10-30 C-5)** — 의존은 GameServer → ServerCore 한 방향입니다.
- **ServerCore는 Protocol·게임 헤더를 include하지 않습니다.** 게임이 필요하면 가상 훅(`Session::OnConnected/OnDisconnected/OnRecvPacket`)이나 주입(`ServerService`의 `SessionFactory`)으로 연결합니다.
- `#include`는 프로젝트 루트 기준 경로로 씁니다(`"Network/Session.h"`, `"Game/Room/Room.h"`). GameServer의 include 경로는 `$(ProjectDir)`와 `$(SolutionDir)ServerCore`이므로 **두 프로젝트에 같은 파일 이름을 만들지 않습니다.** 새 파일은 vcxproj(게임 서버는 `GameServerLib.vcxproj`)와 `.filters`에 같은 폴더로 추가합니다.

**동시성과 송신** (상세 [SERVER_INTERNALS §3~§5](../Docs/SERVER_INTERNALS.md))
- **Job/JobQueue 패턴**: 여러 IOCP 워커 스레드가 접근하는 객체(실제로는 `Room`과 전역 서비스)는 `JobQueue`를 소유하고, 그 큐의 `Job` 안에서만 자기 상태를 바꿉니다(`Room::PushJob` / `Room::ReserveJob`).
- **송신 묶기 (P1b)**: 잡 큐 안에서 부른 `Send`는 그 큐의 보낼 세션 목록에 모였다 나갑니다. **주의**: ① 방 작업 안에서 보낸 패킷은 최대 `SendFlushIntervalMs` 늦게 나갑니다 — 보낸 직후 `Disconnect`하면 버려지므로 끊기 전에 꼭 보내야 하는 패킷은 `Session::ForceClose`(끊기 전에 전송을 걸고 `Disconnect`)를 씁니다. 단 `ForceClose`는 전송을 걸 뿐 도착을 보장하지 않습니다(끊을 때 `CancelIoEx`가 진행 중인 송신을 취소하고, 다른 전송이 진행 중이면 큐에만 남은 패킷은 버려짐) — 반드시 닿아야 하면 `HasPendingSend()`가 false가 된 뒤 끊습니다. ② **잡 큐(Room)를 없앨 때는 먼저 그 큐의 보낼 세션 목록을 모두 내보내야 합니다**(남은 세션은 이후 송신이 조용히 멈춤) — 그 큐의 작업 안에서 `JobQueue::CloseSendBatch()`를 부릅니다(`Room::Close`처럼). 잡 큐를 가진 다른 객체를 없앨 때도 같습니다.
- **이동 묶음 (P2)**: **다른 사람에게 보일 이동을 새로 보내는 곳은 `BroadcastAOI`가 아니라 `Room::QueueMove`를 쓰고, 클라이언트가 이동 패킷에서 새 필드를 읽게 되면 `MoveEntry`에도 넣습니다.** `BroadcastAOI`는 그 대상의 대기 이동을 먼저 보낸 뒤 방송합니다.
- **연결 정리 (A5.0)**: `Session::Disconnect`는 세션당 한 번, `OnDisconnected` → 세션 목록에서 빼기 → **`shutdown(SD_BOTH)` + `CancelIoEx`** 순서입니다. 서버는 유휴 타임아웃(`[Network] IdleTimeoutSec`)으로 끊으므로 **클라이언트가 한동안 아무것도 보내지 않는 절차(긴 로딩 등)를 만들면 이 시간보다 짧은지 확인합니다.**
- **접속 받기 (SV10)**: 받기 이벤트 `_acceptOver`는 하나뿐이라 **`Listener.h` 머리 주석의 소유권(완료 워커 / `RegisterAccept` 안 / 멈춤)과 `_listenLock` 범위(세션 생성은 락 밖, 리슨 핸들 사용·실패 계수·멈춤 상태는 락 안)를 지킵니다.** 리슨 소켓을 쓰는 호출을 추가하면 같은 락 안에서 `_closing`을 봅니다. 실패 정책 상세 [SERVER_INTERNALS §5](../Docs/SERVER_INTERNALS.md).
- **세션 & 패킷**: `GameSession::GetPlayer()`/`SetPlayer()`는 `atomic<shared_ptr>`(로비 잡이 넣고 수신 스레드·`Disconnect`를 부른 스레드가 읽음), 플레이어의 방 `GameObject::GetCurrentRoom()`/`SetOwnerRoom()`은 `atomic<weak_ptr>`입니다. **핸들러 안에서는 한 번만 읽어 지역 변수로 씁니다**(A5.0, 감사 F3·F9).
- **월드 모델·시야(AOI)**: 각 `Room`은 자신의 `GameMap`(`AoiIndex`, 수치는 `WorldTable.csv`)과 `NavmeshManager`를 소유합니다. **위치를 바꾸면 이동이 끝난 뒤 반드시 `UpdateMap`(플레이어 `PlayerMove`, 몬스터 `NpcMove`)을 불러야 합니다** — 늦게 부르면 AOI가 옛 위치를 들고 경계에서 판정이 틀립니다(`[Debug] ViewAudit`로 확인). 드랍·NPC는 시야가 따로라 **플레이어 위치를 바꾸는 경로를 추가하면 `UpdateMap` 뒤에 `RoomDrops::UpdateDropView`·`RoomNpcs::UpdateNpcView`도 부릅니다.** 드랍·NPC는 `_objects`(캐릭터 전용 — 전투·시야 코드가 `Character`로 바로 캐스팅함)에 넣지 않습니다.

**월드·Room·던전** (상세 [Docs/DESIGN_PARTY_DUNGEON.md](../Docs/DESIGN_PARTY_DUNGEON.md) §3-1·§4-5·§5-4a·§6-7 구현 메모)
- **전역 서비스·채널 (DG3a)**: `WorldService`(`GWorld`)·`AuthLobby`·`AuctionService`는 자체 잡 큐를 가진 서비스이고 상태는 서비스 잡 안에서만 만집니다. **`WorldService`·`AuctionService`는 `Player` 필드를 직접 쓰지 않습니다**(필요한 값은 Room이 실어 보내고, 바꿀 값은 소유 Room 잡에 알림 — `AuthLobby`가 로그인 때 `Player`를 만들며 채우는 것은 예외). 로비는 `RegisterPlayer`를 **`session->SetPlayer` 앞에서** 넣습니다(순서를 바꾸면 명부에 항목이 남음). **Room 안의 코드는 `GServerConfig.mapName`을 읽지 않고** `Room::GetWorldData()`를 씁니다.
- **구역별 Room·Room 간 이동 (DG3b)**: 마커는 레벨 전체로 보관되므로 **마커를 쓰는 코드를 추가하면 `GameMap::InArea(marker.Area)` 검사를 넣습니다.** 규칙 둘: ① **`Player`의 필드는 그 플레이어의 소유 Room(`GetCurrentRoom()`) 잡에서만 만집니다.** ② **DB 결과는 요청한 Room으로 돌아오므로 떠나기 전에 DB에 가 있는 작업이 0건이어야 합니다** — 이동 중(`Player::roomMove.Active()`)에는 새 DB 작업을 시작하지 않습니다. 이동 입장은 보정 순번을 +1만 합니다(0으로 되돌리면 클라이언트 이동이 전부 버려짐).
- **Room 닫기 (DG3c-1)**: `ReserveJob` 예약은 Room을 약한 참조로 잡고 닫힌 방에서는 멈춥니다. **닫힌 뒤에도 반드시 돌아야 하는 예약은 `ReserveJobAlways`**를 씁니다. **Room에 오브젝트를 만드는 함수를 추가하면 닫힘 검사를 넣고, `Close`에서 비우는 목록에도 넣습니다.** "방에 사람이 없다"를 보는 코드는 로딩 대기(`RoomTransfer::_loading`)도 봅니다.
- **인스턴스 던전 (DG3c-1)**: **이동을 취소하는 분기나 명부 항목을 지우는 경로를 추가하면 인스턴스 자리 반납을 함께 넣습니다** — 빠지면 인스턴스가 닫히지 않습니다.
- **파티 (DG2)**: 파티는 `WorldService`의 상태이고 Room은 `Player::partyId` 사본만 가집니다(`Room::SetPlayerParty`, `seq`가 더 큰 것만 적용). **명부 항목을 지우는 경로를 추가하면 파티·초대 정리를 함께 부릅니다.**
- **포털 (L5)**: **도착지는 `RoomTransfer::ResolvePortalTarget` 한 곳에서만 정합니다**(같은 구역 = 방 안 순간이동, 다른 구역·레벨 = Room 이동).

**DB와 아이템** (상세 [Docs/DESIGN_ITEMS_TRADE.md](../Docs/DESIGN_ITEMS_TRADE.md) 각 "구현 메모", DB 공통은 [SERVER_INTERNALS §7·§8](../Docs/SERVER_INTERNALS.md))
- **영속성**: 연결 문자열은 `[Database] ConnectionString`, 비밀번호가 필요한 DB는 파일 대신 환경변수 `JH_DB_CONNECTION`(로컬 실행에 필요한 SQL Server Express·ODBC Driver 17·DB는 [SERVER_INTERNALS §7](../Docs/SERVER_INTERNALS.md)).
- **로그인 (SV1, D-372)**: **`AuthLobby::BeginLogin`에서 `LoginGuardTable::TryBegin`을 통과한 시도는 어느 경로로 끝나든 같은 시도 번호로 `OnAuthDone`에 돌아와야 합니다** — 빠지면 그 계정이 재시작 전까지 `BUSY`. 받은 로그인 요청은 연결이 끊겨도 끝까지 판정·집계합니다. 비밀번호 반복 횟수는 `PasswordHash.h` `ITERATIONS` 한 곳(전환 스크립트·봇 계정 생성기가 이 줄을 읽음). 절차는 [SERVER_INTERNALS §7](../Docs/SERVER_INTERNALS.md).
- **DB 스키마·SQL**: 서버는 마이그레이션을 실행하지 않고, DB 버전이 `DbQueries::DB_SCHEMA_VERSION`과 다르면 시작하지 않습니다. **테이블·열을 바꿀 때는 마이그레이션 파일 + `schema.sql` + `DB_SCHEMA_VERSION` 증가를 한 커밋에서 함께 합니다.** SQL 문자열은 전부 `Server/GameServer/Db/DbQueries.h`에 두고, 값은 `?` 파라미터로 넘기며 쿼리에 직접 넣는 것은 서버가 검증한 정수뿐입니다.
- **플레이어 저장**: 스냅숏을 DB 값과 비교해 다를 때만 저장합니다(변경 표시 불필요). 필드를 늘리려면 `DB_PlayerProgress`·`MakeProgressSnapshot`·`DbQueries::UpdatePlayerProgress`·`DatabaseWorker::SavePlayerProgress` 바인딩을 함께 고칩니다. **아이템·골드는 이 스냅숏에 넣지 않습니다.**
- **아이템 작업 (A3.3)**: **권위는 DB** — 검증·계획 → `RoomItems::StartItemOp`(한 트랜잭션) → `OnItemOpDone`이 **성공일 때만** 메모리·패킷 반영, 플레이어당 1건(`BUSY`). **성공 상태 행을 읽었을 때만 성공**으로 봅니다(`DbConnection::Execute`는 배치 첫 문장의 성공만 알려 줌). **새 아이템 작업을 추가할 때**: `ItemOpKind` + `DB_ItemOp` 필드 + `DbQueries` 쿼리 + `DatabaseWorker::RunItemOp`의 분기 + 결과 반영(`RoomItems::ApplyItemOpResult`의 switch 분기 + 그 기능 부품의 `Apply*Result(ItemOpContext&)`)을 함께 넣고, 요청 핸들러는 `CheckItemRequest` → 검증 → `StartItemOp` 순서를 지킵니다.
- **인벤토리 칸 (A6.1)**: 장착과 칸 맞바꿈은 UPDATE 한 문장입니다 — 두 문장으로 나누면 칸 유니크 인덱스를 어깁니다. `sqlcmd`로 `Player_Item`을 직접 고칠 때는 `-I`(필터 인덱스 때문에 `QUOTED_IDENTIFIER` 필요).
- **장착**: 무기 슬롯 작업이 DB에 가 있는 동안(`itemOp.weaponSwapPending`)에는 시전을 받지 않습니다 — [장착 검사 확장](../Docs/DESIGN_ITEMS_TRADE.md).
- **1:1 거래 (A4.1·A4.2)**: 거래 실행은 두 플레이어의 `itemOp.inFlight`를 함께 켭니다. **아이템을 인벤토리 밖으로 내보내는 요청을 추가하면 `RoomTrade::IsItemInTrade` 검사를 넣습니다.**
- **상점 NPC (L4)**: "상점을 연 상태"는 없고 요청마다 `RoomShop::CheckShopRequest`. `Room::NpcEnterRoom`·`NpcMove`는 몬스터용입니다.
- **경매장 (A4.3·AU2)**: **서비스가 거부해 DB에 가지 않을 때도 반드시 `RoomItems::OnItemOpDone`으로 돌려줍니다** — 빠지면 `itemOp.inFlight`가 남아 그 캐릭터의 다음 로그인·Room 이동·던전 닫기가 막힙니다. 경매 DB 작업은 `AuctionService::TryBeginDbWork`를 통과해야 하고 **그 결과를 받는 곳에서 반드시 `EndDbWork`를 부릅니다**(경매 DB 작업을 추가하면 이 짝을 함께 넣음, 복구 읽기 `VerifyListing`·`ResyncSeller`만 예외).
- **퀘스트 (Q1)**: 클라이언트 요청은 `CS_QUEST_REQUEST` 하나이고 할 일은 서버의 퀘스트 상태가 정합니다. 완료의 **보상 칸은 회수를 적용한 인벤토리 사본으로 계획**합니다. 보상 경험치는 트랜잭션 밖이라 **`ApplyItemOpResult`의 "방에 없으면 건너뜀"을 퀘스트 완료에 그대로 두면 보상 경험치가 사라집니다.** 상세 [ITEMS_TRADE "Q1 구현 메모"](../Docs/DESIGN_ITEMS_TRADE.md).
- 바닥 드랍·줍기·버리기·소비 아이템·액티브 칸·개발 지급·중복 접속 차단은 [ITEMS_TRADE](../Docs/DESIGN_ITEMS_TRADE.md)의 해당 구현 메모.

**전투·몬스터**
- **시전 요청·거부 (CP1)**: **`RoomCombat::CastSkill`에 거부 조건을 추가하면 조용히 `return`하지 말고 `reject(사유)`를 부릅니다**(빠지면 클라이언트가 2초 동안 다음 시전을 못 보냄). 상세 [COMBAT_SKILL "CP1 구현 메모"](../Docs/DESIGN_COMBAT_SKILL.md).
- **오브젝트 id (SV6, D-378)**: 범위는 `Room.h` 머리(플레이어 = 세션 번호 ~ `Listener::SESSION_ID_LAST`, 몬스터·NPC·드랍). **몬스터를 월드에서 빼는 경로를 추가하면 `Room::MonsterIds().Release`를 함께 부릅니다** — 빠지면 그 id가 쓰는 중으로 남고, 회귀가 서버 종료 줄 "몬스터 id 점검"(monsters ≠ monsterIds)으로 실패합니다.
- **몬스터 AI·스폰·안전 구역 (L3)**: 스킬 판정은 대상의 `Character::GetBodyRadius()`를 범위에 더하므로 **새 판정 경로를 추가하면 함께 더합니다.** **몬스터가 대상을 잡거나 피해를 주고받는 경로를 추가하면 `Monster::IsTargetable`·안전 구역 검사를 넣습니다.** 상세 [DESIGN_MONSTER_AI "구현 메모"](../Docs/DESIGN_MONSTER_AI.md).

## Room 부품 지도 (CC8, D-329)

`Room`(작업 큐·틱·오브젝트/플레이어 목록·입퇴장·이동 검증·시야·방송·몬스터 생성)은 기능을 **부품**에 나눠 둡니다. 부품은 상속 없는 클래스로 `Room& _room`을 들고, Room이 `unique_ptr`로 하나씩 가지며(접근자 `GetCombat()`·`GetTrade()` 등), **모두 그 Room의 잡 스레드에서만** 돕니다(락 없음). 잡은 부품 함수를 그대로 넣습니다: `room->PushJob(&RoomTrade::TradeRequest, ...)`. 부품은 Room의 목록을 `_room._players`처럼 읽고, 부품끼리는 서로의 public 함수만 부릅니다(`Part<T>`·별칭 `shared_ptr` 설명은 [SERVER_INTERNALS §6](../Docs/SERVER_INTERNALS.md)).

| 부품 | 맡는 일 (옛 `Room::` 함수) |
|---|---|
| `RoomCombat` | 시전 `CastSkill`·판정 `ExecuteSkillHit`·지연 피해·장판·투사체·조준 |
| `RoomDrops` | 바닥 드랍 생성·제거·소멸·시야·몬스터 드랍 |
| `RoomNpcs` | 마을 NPC 생성·시야 |
| `RoomGrowth` | 처치 경험치 분배·경험치 반영·HP/MP 회복 |
| `RoomSaves` | 진행 상황·액티브 칸 저장, `NotifyClosedIfDone`, `CheckDbResultOwner` |
| `RoomItems` | 아이템 요청 공통 `CheckItemRequest`·`StartItemOp`·`OnItemOpDone`(결과 공통부 + 종류별 분배, `ItemOpContext`), 장착·지급·칸 옮기기·줍기·버리기·사용·액티브 칸 |
| `RoomTrade` | 1:1 거래 전체(`TradeSession` 구조체 포함)·`IsItemInTrade`·`CancelTradeOf` |
| `RoomShop` / `RoomAuction` / `RoomQuest` | 상점 / 경매 요청 / 퀘스트 요청·처치 인정·저장, 각자의 결과 반영 `Apply*Result` |
| `RoomTransfer` | Room 간 이동(`BeginMove`~`FinishArrive`)·로딩 대기·포털·부활·내보내기·던전 상태(우두머리·클리어)·시작 지점·더미 배치 |

- 부품을 추가할 때 고칠 곳은 `Room.h`의 접근자 위 주석(전방 선언·접근자·멤버·friend·`Part<T>` 특수화·생성자·`Close`)에 있습니다. 부품 생성자는 `Room&` 저장만 합니다(Room이 만들어지는 중이라 `shared_from_this` 불가).
- 기존 `CombatProcessor`(판정 도형)는 그대로이고 `RoomCombat`이 부릅니다.

## 정상 종료 (CC3, D-330)

신호는 콘솔 Ctrl+C·Ctrl+Break 또는 표준 입력의 `quit` 한 줄이고, main 스레드가 차례로 끝냅니다(순서 상세 [SERVER_INTERNALS §10](../Docs/SERVER_INTERNALS.md)). 서버가 뜬 뒤의 치명 오류는 `exit()` 대신 `Shutdown::Request`로 끝냅니다 — `exit()`는 접속자의 마지막 저장을 건너뜁니다.

## 알려진 함정 (Gotcha)

세션 중 발견한, 놓치기 쉬운 규칙을 여기에 누적합니다.

- `Room`(과 부품)의 내부 상태는 절대 `PushJob`/`ReserveJob` 밖에서 직접 변경하지 마세요 — 여러 IOCP 워커 스레드가 동시에 접근하는 객체이므로 레이스 컨디션이 발생합니다.
- **플레이어의 DB 작업(새 저장 종류·아이템 작업)이나 방을 떠나는 경로를 추가하면 함께 맞춥니다**(방을 떠나는 경로는 ③의 `NotifyClosedIfDone`만, ①②④는 DB 작업일 때): ① `Player::HasUnfinishedWork()`에 넣고(지금 `itemOp`·`progressSave`·`quickSlotSave`·`questSave`) ② 시작하는 곳에서 `roomMove.Active()`를 보고 ③ 결과 처리 끝에서 `RoomTransfer::TryAdvanceMove`와 `RoomSaves::NotifyClosedIfDone`을 부르고 ④ 종료 대기 조건(원자 지표)에 진행 수를 넣거나 명부가 끝날 때까지 남게 합니다. 빠지면 Room 이동이 멈추거나, 다음 로그인이 `LoginCloseForceSec`(30초)까지 막히거나, 정상 종료가 그 작업을 기다리지 않습니다. 종료 전용 저장 코드는 없습니다.
- **플레이어를 방에서 빼는 새 기능(운영자 추방 등)은 새 경로를 만들지 않고 둘 중 하나를 탑니다**: 접속을 끊으면 `Session::ForceClose` → `Room::PlayerLeaveRoom`(이동 취소·시야 떠나기·방 목록 `_players`에서 빼기·거래 취소 `CancelTradeOf`·조준 해제·저장 3종·`NotifyClosedIfDone` — 접속자 명부 정리는 그 뒤 `WorldService::OnPlayerClosed`)을 거칩니다. 접속은 두고 마을로 내보내면 `RoomTransfer::EjectPlayer`(목적지는 마을 고정, 다른 이동 대기 중이면 `ejectPending`으로 미룸, 거래 취소 `MOVED`는 `BeginMove`가 함), 다른 Room으로 보내는 일반 경로는 `RoomTransfer::BeginMove`입니다. 둘을 거치지 않는 경로를 만들면 `PlayerLeaveRoom`의 처리를 모두 함께 넣어야 합니다.
- 플레이어 이동은 `Room::PlayerMove`가 검증합니다(서버 권위 이동, S1 — [Docs/DESIGN_CONTROL_CAMERA.md](../Docs/DESIGN_CONTROL_CAMERA.md)). 검증 허용치는 `MovementTable`의 `Server*` 열, 속도는 스탯 `MoveSpeed`입니다. 이동 높이 z는 서기 높이(`CanMove`가 준 바닥 + `ServerStandUpCm`)에서 `ServerHeightToleranceCm` 밖일 때만 조용히 바로잡습니다(보정 없음, SV8·D-377). **플레이어 위치를 정하는 새 경로는 z를 캡슐 중심(바닥 + `ServerStandUpCm`)으로 넣습니다** — 바닥 그대로면 원격 화면에서 묻힙니다. 결과는 `[metrics]`의 `move(total ok/speed/nav/bad/stale/rate zfix zdiffMax)`로 봅니다.
- 지표에는 "접속이 모두 끝난 뒤 0(또는 서로 같아야) 정상"인 칸이 많습니다(`roomMove`의 뒤 셋, `roomsAlive` = `rooms`, `dungeon now`, `party` 앞 셋, `auction dbInFlight`, `quest inflight`, `login forced`). 어긋나면 정리 경로가 빠진 것입니다 — 각 칸의 뜻은 해당 구현 메모.

## 서버 설정 (ServerConfig.ini)

운영 값은 `Data/ServerConfig`(`GServerConfig`)가 시작할 때 읽고, **게임 수치는 여기 두지 않고 DataTable에 둡니다.** 우선순위(뒤가 앞을 덮어씀): 코드 기본값 → `Server/Data/Config/ServerConfig.ini`(커밋, exe 위치 기준) → 같은 폴더의 `ServerConfig.local.ini`(있으면, 커밋하지 않음) → 환경변수 `JH_DB_CONNECTION` → 명령줄 `--config <경로>`·`--port <n>`. 설정 파일이 없거나 모르는 키·잘못된 값이 있으면 시작을 중단합니다. **새 키는 `ServerConfig.cpp`의 `ApplyFile`과 `Print`에 추가하고 `ServerConfig.ini`에도 적습니다.** INI 파서는 값 뒤 주석을 지원하지 않습니다. 키 설명은 [SERVER_INTERNALS §11](../Docs/SERVER_INTERNALS.md), 시험용 `[Debug]` 키는 `load-test` 스킬.

시작 순서 주의: 실패할 수 있는 단계(설정 → DataTable → 포트 → DB 연결)는 스레드를 만드는 단계보다 먼저 둡니다.

## 로그 (Logger)

서버 출력은 `cout`/`printf` 대신 ServerCore `Utils/Logger`의 `LOG_DEBUG/INFO/WARN/ERROR("카테고리", "형식 {}", 값)`(std::format 문법)을 씁니다. `CorePch.h`에 들어 있어 어디서나 쓸 수 있습니다. 레벨 기준: 플레이어·연결·패킷마다 남는 로그는 **Debug**(기본 Info에서는 출력 안 됨), 시작·로드·메트릭은 Info, 비정상 입력은 Warn, 실패는 Error. 와이드 문자열은 `Utils::WStringToUTF8`로 바꿔 넘깁니다.

**지표**: 5초마다 `[metrics]` 한 줄과 `metrics.csv` 한 행. 열을 바꾸면 `Metrics.cpp`의 `CSV_HEADER`와 행 출력을 함께 고칩니다. **측정은 전원 계획 "고성능"에서 합니다**("균형 조정"은 CPU를 약 3배 써서 틱 지연 합격선을 넘음). 지표 상세는 [SERVER_INTERNALS §12](../Docs/SERVER_INTERNALS.md), 열 설명은 [Docs/TESTING.md](../Docs/TESTING.md) "부하 테스트 하니스".

**인코딩:** 서버 프로젝트(GameServer·ServerCore·NavGenerator·봇)는 모두 `/utf-8`로 컴파일하고 소스는 UTF-8입니다. 문자열 리터럴·로그 파일·콘솔·클라이언트 문자열(Protobuf)이 모두 UTF-8이므로, 클라이언트 문자열을 `WCHAR`로 바꿀 때는 `CP_UTF8`(또는 `Utils::UTF8ToWString`)을 씁니다(`CP_ACP` 금지).

## 데이터 테이블 (CSV 로더)

서버는 시작할 때 `Common/DataTable/*.csv`를 읽습니다(규약·컬럼·폴더 찾는 순서: [Docs/DESIGN_DATA.md](../Docs/DESIGN_DATA.md)). 애셋 참조 컬럼은 서버가 무시합니다. 새 테이블은 `ServerData.cpp`에 `DataManager::LoadXxxTable(dir)`(private static, 표 하나 = 함수 하나)을 만들고 `DataManager::Init()`에서 앞 표 뒤 순서로 부릅니다. 앞 표를 참조하면 함수 위 주석에 그 표를 적습니다(CC12, D-340). 열거형 switch는 빠진 case가 컴파일 오류(C4062)이므로 `default`를 두지 않습니다.
