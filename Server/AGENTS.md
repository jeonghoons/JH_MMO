# Server/AGENTS.md

`Server/`에서 지킬 규칙과 함정입니다. 자세한 구조와 그 이유는 `Docs/Server/`에 있으니, 아래 지도에서 주제에 맞는 문서를 찾아 읽습니다.

## 문서 지도

| 파일 | 다루는 것 |
|---|---|
| [Common/Protocol/AGENTS.md](../Common/Protocol/AGENTS.md) | 프로토콜 규칙(실행 절차는 `gen-packets` 스킬) |
| [Docs/Server/Architecture.md](../Docs/Server/Architecture.md) | 공통 기반: 네트워크·잡 큐·Room 부품·DB·설정·종료·로그·지표 |
| [Docs/Server/CodingStyle.md](../Docs/Server/CodingStyle.md) | 서버 코딩 규칙 |
| [Docs/Server/World.md](../Docs/Server/World.md) | 월드·채널·Room·포털·Room 이동·파티·던전 |
| [Docs/Server/ItemsTrade.md](../Docs/Server/ItemsTrade.md) | 아이템 작업·인벤토리·드랍·장착·거래·상점 |
| [Docs/Server/Auction.md](../Docs/Server/Auction.md) | 경매장 |
| [Docs/Server/Combat.md](../Docs/Server/Combat.md) | 전투·스킬 판정·몬스터 AI |
| [Docs/Server/Movement.md](../Docs/Server/Movement.md) | 이동 검증 |
| [Docs/Server/Login.md](../Docs/Server/Login.md) | 로그인·가입·계정 |
| [Docs/Server/Quest.md](../Docs/Server/Quest.md) | 퀘스트 |

## 빌드와 프로젝트 구성

- 의존은 GameServer → ServerCore 한 방향입니다. ServerCore는 Protocol·게임 헤더를 include하지 않고 `Session`의 가상 훅이나 `SessionFactory` 주입으로 연결합니다.
- `#include`는 프로젝트 루트 기준 경로로 씁니다. GameServer는 ServerCore 루트도 include 경로에 두므로 ServerCore와 GameServer에 같은 파일 이름을 만들지 않습니다. 겹치면 다른 쪽 파일이 조용히 include됩니다.
- 새 `.cpp`·`.h`는 `GameServerLib.vcxproj`와 `.filters`에 디스크와 같은 폴더로 넣습니다. 빠지면 서버와 단위 시험에서 컴파일되지 않아 링크 오류가 납니다.
- 자기 등록식 전역 객체(정적 초기화로만 효과가 나는 것)를 만들지 않고 main이 부르는 `Init`으로 등록합니다. `GameServerLib`이 정적 lib이라 아무도 참조하지 않는 정적 객체는 링크에서 빠져 등록이 조용히 사라집니다.
- 새 전역 서비스는 `GameGlobals.cpp`(GameServerLib)에 정의하고 생성·시작은 `main`에서 합니다. `GameServer.cpp`에 정의하면 같은 lib을 링크하는 단위 시험 exe에서 정의를 찾지 못합니다.
- 단위 시험은 게임 코드면 GameServer `pch.h`, 네트워크만이면 `CorePch.h`를 gtest보다 먼저 include합니다. gtest가 `Windows.h`를 먼저 끌어오면 WinSock 1·2 헤더가 겹쳐 컴파일되지 않습니다.
- 단위 시험에서는 전역 서비스(`GTimer`·`GDbWorker` 등)를 만들지 않고 `nullptr`인 채로 시험합니다. 전역이나 DB·`DataManager`가 꼭 필요한 코드는 회귀 시험(`Tests/Integration`)으로 확인합니다. protected 상태가 필요하면 시험용 파생 클래스로 넣습니다.
- 모든 값을 처리해야 하는 열거형 switch에는 `default`를 두지 않습니다. 새 값을 넣고 case를 빠뜨리면 C4062가 오류로 잡습니다(`Directory.Build.props`의 `/we4062`). 일부 값만 다루는 switch는 `default`를 둡니다.
- 소스·로그·Protobuf 문자열은 UTF-8입니다. 새 프로젝트를 만들면 컴파일 옵션에 `/utf-8`을 넣습니다. 빠지면 한글 문자열과 로그가 깨집니다.
- `WCHAR` 변환은 `CP_UTF8`을 쓰고 `CP_ACP`는 쓰지 않습니다(`Utils::WStringToUTF8`·`UTF8ToWString`). `CP_ACP`는 PC의 코드 페이지에 따라 결과가 달라집니다.
- 와이드 문자열을 로그나 UTF-8 문자열로 쓸 때는 `Utils::WStringToUTF8`로 변환합니다.

## 스레드와 잡 큐

- **`Room`과 전역 서비스(`WorldService`·`AuthLobby`·`AuctionService`)의 상태는 자기 잡 큐의 잡(`PushJob`/`ReserveJob`) 안에서만 읽고 씁니다.** 잡 밖에서 만지면 레이스가 납니다. 다른 스레드에 보이기 전의 초기화(`Room::InitRoom`, 서비스 `Init`)만 만드는 스레드에서 직접 합니다. 만들 때 정하고 바꾸지 않는 `RoomInfo`와 원자(atomic) 값은 잡 밖에서 읽어도 됩니다.
- DB 작업 스레드는 결과를 담당 `Room` 또는 서비스의 잡으로 반환하고, 클라이언트 응답은 그 잡에서 보냅니다.

### Room 부품

- Room 부품(`RoomCombat` 등)의 함수는 모두 그 Room의 잡 스레드에서만 부릅니다. 부품에는 락이 없습니다.
- 부품 함수를 잡으로 넣을 때는 `room->PushJob(&RoomTrade::TradeRequest, ...)`처럼 Room의 `PushJob`·`ReserveJob`에 부품 멤버 함수를 넘깁니다. 수명·닫힘 검사가 Room 함수와 같아집니다. 함수별 수명 규칙은 아래 [Room 수명·이동·던전](#room-수명이동던전)에 있습니다.
- 부품끼리는 public 함수만 부르고, 서로를 friend로 두지 않습니다.
- 부품을 추가할 때 고칠 곳은 `Room.h` 접근자 위 주석에 있습니다. 그중 `Part<RoomXxx>()` 특수화가 빠지면 그 부품 함수를 `PushJob`에 넣는 곳에서 링크 오류가 납니다.
- 부품 생성자에서는 `Room&` 저장만 합니다. Room이 아직 만들어지는 중이라 `shared_from_this`를 쓸 수 없습니다.

## 플레이어 소유와 참조

- **`Player` 필드는 그 플레이어의 소유 Room(`GetCurrentRoom()`) 잡에서만 읽고 씁니다.** 이 Room이 소유 Room이 아니면 소유 Room 잡으로 넘기고, 이전 방에 도착한 퇴장 작업도 소유 방으로 전달합니다.
- `AuthLobby`는 로그인 시 `Player`를 초기화하고, `WorldService`는 입장 전에 최초 채널과 소유 방을 배정합니다. 입장 후 플레이어의 게임 상태 변경은 소유 방에 맡깁니다. 파티 번호 같은 가변 상태는 소유 `Room`의 잡에 전달해 갱신하고, `AuctionService`도 결과를 방으로 돌려보냅니다.
- 패킷 핸들러에서 `GetPlayer()`와 `GetCurrentRoom()`의 결과를 검사한 뒤 사용할 때는 각각 한 번만 읽어 지역 공유 포인터로 보관합니다.
- 요청을 처리하는 Room 잡은 첫머리에서 `Room::IsInRoom(player)`로 플레이어가 아직 이 방에 있는지 확인하고, 대상(드랍·아이템 행·상대)은 id로 다시 찾습니다. 잡이 실행될 때는 이미 떠났거나 사라졌을 수 있습니다.
- 다른 플레이어의 참조를 보관하는 코드는 `Monster::IsTargetable`처럼 자기 방의 시야나 재실 자료로 먼저 확인한 뒤 대상의 가변 상태를 읽습니다.

## 송신과 연결

- **서버 네트워크 코어의 입출력 완료 포트, 세션, 버퍼, 접속 수락 경로에서 발견한 결함은 범위를 줄여도 필수 수정 대상으로 유지합니다.** 작업 순서는 별도로 정합니다.
- 잡 안에서 보낸 직후 `Disconnect`하면 송신 큐에만 있던 패킷이 버려집니다. 끊기 전에 보낼 패킷이 있으면 `Session::ForceClose`로 끊습니다.
- `ForceClose`도 도착을 보장하지 않습니다(진행 중인 송신을 취소함). 꼭 닿아야 하는 패킷은 `HasPendingSend()`가 false가 될 때까지 시한을 두고 기다린 뒤 끊습니다. 받지 않는 클라이언트는 false가 되지 않습니다.
- **송신을 묶는 잡 큐(방의 잡 큐 등)를 없애기 전에 그 큐의 작업 안에서 `JobQueue::CloseSendBatch()`를 호출해** 대기 중인 세션의 송신을 내보냅니다. 생략하면 대기 중이던 세션의 송신 등록 표시가 남아 이후 송신이 멈출 수 있습니다.
- 다른 사람에게 보일 일반 이동은 `BroadcastAOI`가 아니라 `Room::QueueMove`로 보냅니다. `BroadcastAOI`로 보내면 이동 묶음에 실리지 않아 패킷 수가 늘어납니다.
- 클라이언트가 이동 패킷에서 새 필드를 읽게 되면 `MoveEntry`와 `PacketSerializer::AppendMoveEntry`에도 넣습니다. 빠지면 묶음으로 온 이동에서는 그 값이 비어 옵니다.
- 세션의 연결 해제 처리는 한 번만 수행하고, 게임 측 해제 통지와 서비스 목록 제거를 마친 뒤 소켓을 양방향 종료하고 남은 입출력을 취소합니다.
- 유휴 세션은 서비스 목록의 잠금 안에서 참조를 모으고 잠금을 푼 뒤 다시 확인해 끊습니다. `Disconnect`는 목록에서 세션을 제거하면서 쓰기 잠금을 잡습니다.
- 클라이언트가 아무것도 보내지 않는 절차(긴 로딩 등)는 `IdleTimeoutSec`보다 짧아야 합니다. 넘으면 유휴 타임아웃으로 접속이 끊깁니다.
- 접속 수락 경로를 바꿀 때는 `Listener.h`에 정의된 `_acceptOver`의 단일 소유권을 지키고, 실행 중 리슨 소켓을 사용하는 호출은 `_listenLock` 안에서 `_closing`을 확인합니다.

## 패킷 추가

- 새 `CS_*` 패킷은 `Packet/PacketHandler.cpp`에 `Handle_CS_*`를 만들고 `PacketHandler::Init()`에 등록합니다. 보내는 패킷은 같은 폴더 `PacketSerializer`에 `MAKE_SC_*`로 만듭니다.
- 이동 속도나 이동 잠금에 영향을 주는 새 `CS_*` 패킷에는 `client_time_ms`를 넣고, 핸들러에서 `GameSession::StampPlayerTime`으로 바꿔 Room 잡에 넘깁니다. 빠지면 이동 예산이 보낸 시각과 어긋납니다.
- 봇이 새 패킷을 받아야 하면 `Server/Tools/DummyClient/Packet/BotPacketHandler.cpp`의 `HandlePacket`, 보내야 하면 `Server/Tools/DummyClient/Bot/BotWorker.cpp`의 `WorkerMain`에 넣습니다.
- 새 `SC_*` 패킷을 추가하면 `Server/Tests/Integration/lib/movekit.py`의 해석도 함께 고칩니다. 빠지면 시험이 옛 상태를 보고 거짓으로 실패합니다.
- 개발용 패킷(`CS_DEV_GIVE`·`CS_DEV_MONSTER`)은 `[Debug] DevCommands=true`일 때만 받고(기본 꺼짐), 아니면 `ITEM_RESULT_NOT_ALLOWED`로 거부합니다. 개발용 패킷을 추가하면 같은 검사를 넣습니다. 빠지면 운영 설정에서도 치트가 열립니다.

## 위치와 시야

- 오브젝트 위치를 바꾸면 이동이 끝난 뒤 반드시 `UpdateMap`을 부르고 결과를 `UpdateView`에 넘깁니다. 빠지거나 늦으면 시야 경계 판정이 틀립니다(`[Debug] ViewAudit`로 확인).
- 플레이어 위치를 바꾸는 경로를 추가하면 그 뒤에 `RoomDrops::UpdateDropView`·`RoomNpcs::UpdateNpcView`도 부릅니다. 드랍·NPC 시야는 캐릭터 시야와 따로 관리되어 빠지면 화면에 남거나 안 보입니다. NPC 시야는 수가 적어 색인 없이 거리로 판정합니다.
- 드랍과 마을 NPC는 각자 전용 목록(`RoomDrops`·`RoomNpcs`)에 두고 `Room::_objects`와 틱 순회에 넣지 않습니다. 전투와 시야 처리는 `_objects`에서 찾은 대상을 `Character`로 취급하므로, 넣으면 공격·거래 대상이 되고 `Character`로 잘못 캐스팅합니다.
- 플레이어 위치를 정하는 새 경로는 z를 내비메시 바닥 그대로 넣지 않고 캡슐 중심 높이로 넣습니다. 내비메시에서 얻은 바닥이면 `ServerStandUpCm`을 더하고, 시작 지점·포털 마커의 z는 이미 지면 + 100cm라 그대로 씁니다. 바닥 그대로면 원격 화면에서 캐릭터가 땅에 묻힙니다.
- 봇은 `MovementTable`을 읽지 않고 `BotMovement.cpp`의 `STAND_UP_CM` 상수를 씁니다. 캡슐 높이나 `ServerStandUpCm`을 바꾸면 이 상수도 함께 바꿉니다. 어긋나면 봇 이동의 높이가 매번 바로잡혀 부하 측정이 달라집니다.
- 서버가 플레이어의 위치를 정하는 새 경로(부활·순간이동·Room 도착)는 `Player::RestartMoveGuard`를 부르고, 올라간 보정 순번을 클라이언트에 보냅니다. 빠지면 옛 자리의 바닥에서 검사해 이후 이동이 모두 거부됩니다. 순번을 0으로 되돌리면 클라이언트 순번과 어긋나 이동이 전부 버려집니다.
- `moveGuard`와 이동 잠금의 시각은 플레이어 시각([Movement.md](../Docs/Server/Movement.md#보낸-시각))입니다. 서버 시각을 넣을 때는 `Player::ToPlayerTime`으로 옮깁니다. 빠지면 통신이 막혔던 정상 이용자의 이동이 거부됩니다.
- Room 안 코드는 `GServerConfig.mapName`을 읽지 않고 `Room::GetWorldData()`를 씁니다. `mapName`은 처음 들어가는 레벨일 뿐이라, 시작 레벨과 다른 던전 인스턴스에서 읽으면 다른 레벨의 수치를 쓰게 됩니다.
- `GameMap`은 마커를 레벨 전체로 보관하므로(포털의 도착 마커는 다른 구역에 있음), 마커를 쓰는 코드에는 `GameMap::InArea(marker.Area)` 검사를 넣습니다. 빠지면 다른 구역 Room의 스폰·NPC·포털·시작 지점이 섞입니다.

## 내비메시

- UE 맵 지오메트리를 다시 export하면 그때마다 NavGenerator를 다시 돌립니다(`nav-export` 스킬). 빠지면 서버 내비메시가 맵과 어긋나 이동 검증이 틀립니다.
- 서버 내비메시는 UE에서 캐릭터가 실제로 부딪히는 것(충돌 켜짐 + Pawn Block인 스태틱메시·Landscape)으로만 만듭니다. 충돌 없는 풀·덤불이 들어가 어긋나면, 클라이언트는 지나가는 곳에서 서버가 이동을 거부해 플레이어가 끌려갑니다.
- `NavmeshManager::CanMove`를 고치면 `Tools/NavGenerator/NavQuery.cpp`의 `move`를, `HasClearLine`을 고치면 `ray`를 함께 고칩니다. 빠지면 내비 질의 검증이 서버 판정과 달라집니다.

## Room 수명·이동·던전

- 방과 함께 끝나야 하는 틱·스킬·몬스터·드랍 예약에는 `Room::ReserveJob`을 사용합니다. 약한 참조라 방의 수명을 늘리지 않고, 예약 시점과 실행 시점에 모두 닫힘을 확인해 방이 닫혔거나 사라졌으면 돌지 않습니다.
- 방이 닫힌 뒤에도 반드시 돌아야 하는 예약은 `Room::ReserveJobAlways`를 씁니다. Room 이동의 인계처럼 버려지면 플레이어가 어느 방에도 없는 채 남는 작업이 대상입니다. `PushJob`과 `ReserveJobAlways`로 넣은 잡은 실행될 때까지 Room을 살려 둡니다.
- Room에 오브젝트를 만드는 함수를 추가하면 닫힘 검사를 넣어 닫힌 방에서 생성을 막고, `Room::Close`에서 비우는 목록에 넣어 그 오브젝트와 보유 자원을 정리합니다. DB 결과로 생기는 드랍처럼 예약 없이 불리는 생성은 닫힌 뒤에도 올 수 있어, 빠지면 닫힌 방에 오브젝트와 전역 지표가 남습니다.
- 방 종료나 소유 인원 정리처럼 "방에 사람이 없다"를 판단하는 코드는 `_players`와 함께 로딩 대기(`RoomTransfer::LoadingCount()`)도 봅니다. 로딩 대기 중인 플레이어는 `_players`에 없습니다.
- 던전 입장을 승인할 때 확보한 자리는 이동 취소, 던전 밖의 방 도착, 접속 명부 제거 때 반환합니다. 빠지면 자리가 남아 인스턴스가 닫히지 않습니다.
  - Room 이동을 취소하는 분기를 추가하면 `WorldService::OnMoveAborted`로 자리만 돌려줍니다. 파티와 초대는 그대로 둡니다.
  - 접속자 명부에서 세션을 제거하는 경로를 추가하면 자리 반납(`LeaveInstance`), 공통 파티 탈퇴 처리, 그 세션이 주고받은 모든 대기 초대 정리를 함께 넣고, 남은 상대에게 `PARTY_RESULT_NO_TARGET`을 알립니다.
- 파티의 권위는 `WorldService`이고 Room이 가진 것은 `Player::partyId` 사본 하나입니다(드랍 소유권·경험치 분배·퀘스트 처치 인정에 씀). 알림(`Room::SetPlayerParty`)을 받은 Room이 소유 Room이 아니면 넘기고, 그사이 순서가 바뀔 수 있어 `seq`가 더 큰 것만 적용합니다.
- 포털 도착지는 `RoomTransfer::ResolvePortalTarget` 한 곳에서만 정합니다. 도착 마커의 구역이 이 Room과 같으면 방 안 순간이동, 다르면 Room 이동, 다른 레벨이면 서비스가 도착 Room을 정합니다. 두 곳에서 정하면 클라이언트에 보낸 포털 목록과 실제 이동이 어긋납니다.
- 플레이어를 방에서 내보내는 기능은 접속을 끊을 때 `Session::ForceClose`에서 이어지는 퇴장 경로를, 접속을 유지해 마을로 보낼 때 `RoomTransfer::EjectPlayer`를, 일반 방 이동에는 `RoomTransfer::BeginMove`를 사용합니다.
  - 그래도 방에서 빼는 경로를 새로 만들면 `Room::PlayerLeaveRoom`의 처리(시야·목록 제거, 거래 취소, 드랍·NPC 시야, 조준 해제)를 모두 넣고, 접속이 끊기는 경로면 마지막 저장 요청과 `NotifyClosedIfDone`까지 넣습니다. 빠지면 유령 오브젝트가 남거나 다음 로그인이 막힙니다.

## 플레이어 DB 작업과 방 떠나기

새 저장 종류나 아이템 작업, 방을 떠나는 경로를 추가할 때 함께 고칠 곳입니다.

- DB 결과는 요청한 Room으로 돌아오므로 플레이어를 다른 Room으로 옮기기 전에 그 플레이어의 DB 작업이 0건(`Player::HasUnfinishedWork()` false)이어야 합니다. 남은 채 옮기면 결과가 옛 Room으로 와서 메모리에 반영되지 않습니다. 접속 해제로 나갈 때는 나간 Room이 남은 결과와 마지막 저장을 받습니다.
- 플레이어의 저장이나 아이템 DB 작업에 새 진행 상태를 추가하면 `Player::HasUnfinishedWork()`에 포함합니다. 방 인계와 접속 종료가 같은 조건으로 완료를 기다립니다.
- Room 이동 대기·이동 중(`roomMove.Active()`)에는 그 플레이어의 새 DB 작업(아이템 작업·저장)을 시작하지 않습니다. 시작하면 이동이 취소되거나 결과가 옛 Room으로 돌아옵니다.
- 플레이어의 새 요청으로 시작하는 DB 작업은 `DatabaseWorker::AcceptsNewRequest`를 통과한 뒤 보내고, false면 기능별 `TRY_LATER`로 거부합니다. 아이템 작업은 `RoomItems::CheckItemRequest`가 함께 봅니다. 빠지면 DB가 느릴 때 그 요청만 줄을 끝없이 늘립니다. 저장처럼 이미 받은 일의 뒷부분은 보지 않고 보냅니다([Architecture.md](../Docs/Server/Architecture.md#db-작업-줄과-밀림)).
- 새 플레이어 DB 작업의 결과 처리를 마치면 `RoomTransfer::TryAdvanceMove`와 `RoomSaves::NotifyClosedIfDone`이 모두 실행되도록 합니다.
- 새 DB 작업 종류를 추가하면 정상 종료가 그 결과까지 기다리는지 확인합니다. `Player::HasUnfinishedWork()`에 넣은 플레이어 작업은 명부가 남아 있어 기다리고, 그렇지 않은 작업은 진행 수를 원자 지표로 두어 `GameServer.cpp`의 `DrainState`에 넣습니다. 빠지면 정상 종료가 그 작업을 기다리지 않고 끝납니다.
- 접속이 끊겨 방을 떠나는 경로(입장 취소·로딩 대기 중 끊김 포함)는 끝에서 `RoomSaves::NotifyClosedIfDone`을 부릅니다. 빠지면 다음 로그인이 `LoginCloseForceSec`까지 막힙니다. Room 이동의 떠나기는 부르지 않고 도착 Room이 맡습니다. 종료 전용 저장은 없고 정상 종료도 이 경로를 탑니다.

## DB와 스키마

- 테이블·열을 바꾸면 마이그레이션 파일 + `Database/schema.sql` + `Db/DbQueries.h`의 `DB_SCHEMA_VERSION` 증가를 한 커밋에서 합니다. 버전이 다르면 서버가 시작하지 않습니다.
- 새로 추가하는 마이그레이션 파일은 4자리 순번, 한 트랜잭션, 다시 실행해도 안전한 조건 검사(`IF NOT EXISTS` 등), 끝에서 자기 `Schema_Version` 행 INSERT로 씁니다. `USE` 문은 넣지 않습니다. 대상 DB는 `migrate.ps1`이 정합니다.
- 저장 프로시저는 쓰지 않고 SQL은 전부 `Db/DbQueries.h`에 둡니다. 값은 `?` 파라미터로 넣고, 문자열에 직접 넣는 것은 서버가 검증한 정수뿐입니다. 클라이언트가 준 문자열을 넣으면 SQL 주입이 됩니다.
- `migrate.ps1`이 만든 백업(`.bak`) 가운데 0012 적용 전의 것에는 평문 비밀번호 열이 남아 있으므로 공유하지 않습니다.
- 플레이어 진행 저장 필드를 늘리면 `DB_PlayerProgress`, `Player::MakeProgressSnapshot`, `DbQueries::UpdatePlayerProgress`, `DatabaseWorker::SavePlayerProgress`의 바인딩을 함께 갱신합니다.
- 레벨·경험치를 쓰는 쿼리에는 DB 값보다 작아지지 않는 조건을 넣습니다. 빠지면 늦게 온 옛 저장이 새 값을 덮습니다. 진행 저장 밖에서 레벨·경험치를 쓰는 아이템 작업은 `DB_ItemOp::newLevel`·`newExp`를 채웁니다. 그래야 결과가 올 때까지 진행 저장이 미뤄집니다(`itemOp.writesExp`).
- 아이템과 골드는 플레이어 진행 스냅숏에서 제외하고 아이템 트랜잭션에서만 변경분을 저장합니다. 넣으면 아이템 트랜잭션이 바꾼 값을 옛 메모리 값으로 덮어씁니다.
- 골드를 바꾸는 UPDATE는 `Player_Info.UpdatedAt`을 건드리지 않습니다. NULL이면 진행 상황을 저장한 적 없는 캐릭터로 보고 로그인 HP를 최대치로 주므로, 건드리면 가입 때의 낮은 HP로 시작합니다.
- `Player_Item`은 필터 유니크 인덱스 때문에 `QUOTED_IDENTIFIER`·`ANSI_NULLS`가 켜진 연결에서만 쓸 수 있습니다. `sqlcmd`로 직접 고칠 때는 `-I`를 붙입니다. 빠지면 `QUOTED_IDENTIFIER`가 꺼진 연결(sqlcmd 기본)이라 쓰기가 오류로 실패합니다.

## 로그인·가입

- **`LoginGuardTable::TryBegin`을 통과한 로그인 시도는 성공·실패·연결 해제와 관계없이 같은 시도 번호로 `AuthLobby::OnAuthDone`에 돌려보냅니다.** 완료가 빠지면 해당 계정의 다음 로그인이 계속 거부됩니다.
- 일반 계정의 로그인 인증은 요청을 접수한 뒤 연결이 끊겨도 결과를 판정하고 실패 횟수에 반영할지 결정합니다.
- 인증에 필요한 값을 읽으면 DB 연결을 풀에 반납한 뒤 비밀번호 해시를 검증합니다. 계산 중에는 다른 요청이 연결을 사용할 수 있어야 합니다.
- 비밀번호 해시 반복 횟수는 `PasswordHash.h`의 `constexpr int32_t ITERATIONS = N;` 한 줄에만 두고 형식을 바꾸지 않습니다. 마이그레이션 `0012_*.py`와 `Tests/Load/make_bot_accounts.py`가 이 줄을 정규식으로 읽습니다.
- 로그인 로비는 `WorldService::RegisterPlayer`를 월드 큐에 넣은 뒤 `session->SetPlayer`로 플레이어를 공개합니다. 순서가 바뀌면 입장이나 접속 해제가 명부 등록보다 먼저 처리될 수 있고, 등록 전에 정리 신호가 지나가 명부에 항목이 남습니다.
- 가입 때 DB에 저장하는 Level은 `PLAYER_START_LEVEL`, Hp는 `PlayerStatTable`의 그 레벨 행, 기본 장비는 `ItemTable.Starter`에서 가져오고 SQL에 수치를 쓰지 않습니다. SQL에 쓰면 표를 고쳐도 새 캐릭터에 반영되지 않습니다.

## 아이템·골드

### 공통

- **아이템과 골드의 변경은 DB 트랜잭션에서 확정하고, 성공을 확인한 뒤에만 서버 메모리에 변경분을 적용하고 클라이언트에 알립니다.** 플레이어가 요청한 변경은 소유 Room 잡에서 검증 → `StartItemOp` 한 트랜잭션 → `OnItemOpDone`이 성공일 때만 메모리·패킷에 반영하는 순서입니다. 주기·퇴장 저장에 기대면 강제 종료 때 손실·복제가 생깁니다. 로그인 장비 보정만 메모리를 먼저 맞추고 DB를 뒤에 고칩니다([ItemsTrade.md](../Docs/Server/ItemsTrade.md#메모리-사본과-로그인-보정)).
- 플레이어 한 명에게는 아이템 DB 작업을 한 번에 한 건만 허용하고(`itemOp.inFlight`), 두 사람이 참여하는 거래는 양쪽 모두에 이 제한을 적용합니다. 진행 중이거나 Room 이동 중(`roomMove.Active()`)에 온 요청은 쌓지 않습니다. 앞선 검사(형식·상태·요청 간격)를 통과한 요청은 기능별 `BUSY`(`ITEM_RESULT_BUSY`·`EQUIP_RESULT_BUSY`·`TRADE_RESULT_BUSY`·`AUCTION_RESULT_BUSY`·`QUEST_RESULT_BUSY`)로 거부합니다.
- 아이템 작업 결과는 셋으로 나눕니다. 불명을 롤백처럼 다루면 복제가 생깁니다.
  - 성공: `Execute`가 성공하고 결과에서 성공 상태 행을 읽었으며 실패 행이 없을 때만 성공으로 처리합니다. 실행 성공만으로 커밋을 단정하지 않습니다. 결과 행은 끝까지 읽어야 합니다. 중간에 끊기면 새 행 번호나 잔액이 빠진 채 성공이 됩니다.
  - 롤백 확인: 실패 행을 읽은 경우입니다. 메모리와 DB가 같으므로 끊지 않고 쿼리가 알려 준 거부 사유나 기능별 `DB_ERROR`(`ITEM_RESULT_DB_ERROR` 등)만 알립니다.
  - 불명: 실행 오류, 읽기 오류, 결과 행 없음(`DB_ItemOpResult::unknown`)입니다. 커밋 여부를 알 수 없으므로 영향을 받은 플레이어의 연결을 종료해 다음 로그인에서 DB의 소유 상태를 다시 읽게 합니다.
    - 성공 상태 행까지는 읽어 커밋이 확인됐으면(`committed`) 다시 로그인해도 되살릴 수 없는 효과(버린 아이템의 드랍, 퀘스트 보상 경험치, 물약 효과, 경매 판매자 알림)는 적용합니다. 빠지면 DB에서는 없어진 아이템이나 경험치가 사라집니다.
- 결과가 왔을 때 플레이어가 방에 없으면 인벤토리 반영과 패킷만 건너뛰고, 드랍 제거·생성 같은 월드 효과는 그대로 적용합니다. 건너뛰면 DB와 월드가 어긋나 복제나 사라짐이 생깁니다.
- 아이템·골드 트랜잭션은 `WHERE`에 작업 전 소유자·위치·수량·잔액 등 필요한 조건을 넣고, 변경 행 수가 기대와 다르면 롤백합니다.
- 골드는 `Player_Info.Gold`의 현재 잔액을 기준으로 조건부 증감하고, 메모리에는 트랜잭션이 반환한 잔액을 대입합니다.
- 장착 교체, 가방 칸 맞바꿈, 거래에서 통째로 넘기는 행은 각각 관련 행의 위치를 `UPDATE` 한 문장으로 갱신합니다. 문장을 나누면 중간 상태에서 상대 행이 아직 점유한 칸과 충돌해 슬롯의 고유 제약을 위반할 수 있습니다.
- 소유·거래·경매·드랍 소유권은 오브젝트 id가 아니라 DB `PlayerId`(`Player::GetPlayerUID()`)로 묶습니다. 오브젝트 id는 세션 번호라 재접속하면 바뀝니다.
- 아이템 작업 종류를 추가하면 `ItemOpKind`, 필요한 `DB_ItemOp` 필드, `DbQueries` 쿼리, `DatabaseWorker::RunItemOp`의 실행 분기, `RoomItems::ApplyItemOpResult`의 분기와 기능별 결과 처리를 함께 갱신합니다.
- 새 아이템 변경 요청은 `RoomItems::CheckItemRequest`로 공통 조건을 검사하고 기능별 검증을 마친 뒤 `RoomItems::StartItemOp`를 호출합니다. 전용 응답을 위해 따로 검사하는 경로에도 같은 공통 조건을 적용합니다.

### 드랍

- 줍기 검증을 통과하면 DB 요청 전에 드랍을 줍는 중으로 표시하고, 결과가 돌아올 때까지 같은 드랍에 대한 다른 줍기 요청은 `ITEM_RESULT_BUSY`로 거부합니다.
- 줍기 결과가 성공이면 방을 나갔어도 드랍을 지우고, 롤백이면 표시를 풀어 다시 주울 수 있게 하며(그 사이 수명이 다했으면 지움), 불명이면 드랍을 지웁니다. 불명일 때 바닥에 되돌리면 복제가 될 수 있습니다.
- 살아 있는 플레이어는 거래에 제시하지 않은 자기 가방의 스택만 통째로 버릴 수 있습니다. DB에서 행 삭제가 확정된 뒤에만 현재 위치 주변에 소유권 없는 드랍을 만들며, 이미 퇴장했다면 요청 당시 위치를 사용합니다.

### 장착·거래·상점

- 무기 슬롯 작업이 DB에 가 있는 동안(`itemOp.weaponSwapPending`)에는 시전 요청을 받지 않고 `ATTACK_RESULT_SWAP_PENDING`으로 거부합니다. 받으면 시전 도중 무기가 바뀌고, 결과 적용 때 거는 스왑 잠금이 시전의 행동 잠금을 덮어써 짧아집니다. 방어구 교체 중의 시전은 받습니다.
- 인벤토리에서 아이템을 소비하거나 내보내는 새 요청은 거래에 제시된 행을 사용할 수 없게 합니다. 거래 중 요청 전체를 막지 않는 경로는 `RoomTrade::IsItemInTrade`로 해당 행을 검사합니다.
- 상점은 서버에 열린 상태를 두지 않고 요청마다 `RoomShop::CheckShopRequest`로 NPC·거리를 다시 검사합니다.
- `Room::NpcEnterRoom`·`NpcMove`는 이름과 달리 몬스터용입니다(상점 NPC는 `TownNpc`).

### 경매

- `Room`과 `AuctionService`는 상대의 상태를 직접 변경하지 않고 검증에 필요한 값만 잡에 실어 보냅니다. 물품과 대금은 DB 수령함으로 전달해 거래 당사자의 방 사이에 직접 통신이 필요하지 않게 합니다.
- **경매 서비스가 이미 접수한 아이템 작업을 DB 실행 전에 거부해도 `RoomItems::OnItemOpDone`으로 결과를 돌려보냅니다.** 누락하면 플레이어의 아이템 작업이 진행 중으로 남습니다.
- 경매 종류의 DB 작업은 `AuctionService::TryBeginDbWork`를 통과한 뒤 보내고, 그 결과를 받는 곳에서 반드시 `EndDbWork`를 부릅니다(복구 읽기 `VerifyListing`·`ResyncSeller`만 예외). 빠지면 진행 수가 줄지 않아 경매 요청이 계속 `AUCTION_RESULT_TRY_LATER`가 되고 정상 종료가 기다립니다.

### 퀘스트

- 퀘스트 요청은 `CS_QUEST_REQUEST` 하나이고 할 일은 서버의 퀘스트 상태가 정합니다: 받지 않음 = 수락, 진행 중 = 완료 시도, 완료함 = `QUEST_RESULT_ALREADY_DONE`. 수락·완료 패킷을 따로 만들지 않습니다(클라이언트가 할 일을 고르면 서버 상태와 어긋나거나 조건을 건너뛸 수 있음).
- 퀘스트 보상의 수납 가능 여부는 제출 아이템을 회수한 뒤의 인벤토리 사본으로 계산합니다. 제출로 비는 칸도 보상에 사용할 수 있어야 합니다.
- `ApplyItemOpResult`의 "방에 없으면 반영을 건너뜀"을 퀘스트 완료에 그대로 두면 보상 경험치가 사라집니다. DB에는 보상이 들어갔지만 메모리에는 없어, 완료를 기다리는 동안 사냥으로 얻은 경험치가 담긴 마지막 저장이 DB보다 뒤처진 값으로 거부됩니다. 방을 나간 뒤에도, 다른 Room 소유가 아닌지 확인하고 패킷 없이 더해 마지막 저장에 실어야 합니다.

## 전투·몬스터

- `RoomCombat::CastSkill`에 거부 조건을 추가하면 조용히 `return`하지 말고 `reject(사유)`를 부릅니다. 응답이 없으면 클라이언트가 응답을 기다리는 2초 동안 다음 시전을 보내지 못합니다.
- 방어력처럼 받는 피해를 줄이는 계산은 모든 피해가 거치는 `Character::OnDamaged` 한 곳에 넣습니다. 다른 곳에 넣으면 즉시 판정·지연 피해·장판·투사체 중 일부만 깎입니다.
- 조준 상태를 바꾸는 새 경로는 클라이언트의 요청이면 `SetSkillAim`, 서버가 끄면 `CancelSkillAim`을 거칩니다. 빠지면 이동 예산이 조준 중 속도와 맞지 않습니다.
- 새 요청 패킷을 추가하면 사망 중 처리를 조용히 버리기·거부·받기 중 하나로 정합니다. 지금 요청별 처리는 [Combat.md](../Docs/Server/Combat.md#사망과-부활)에 있습니다.
- 몬스터를 월드에서 빼는 경로를 추가하면 `Room::MonsterIds().Release`를 함께 부릅니다. 빠지면 id가 새고 회귀의 종료 점검이 실패합니다.
- 스킬 판정은 대상의 `Character::GetBodyRadius()`를 범위에 더합니다. 새 판정 경로를 추가하면 함께 더합니다. 빠지면 몸이 큰 몬스터가 그 판정에서만 맞지 않습니다.
- 몬스터가 대상을 잡거나 피해를 주고받는 경로를 추가하면 `Monster::IsTargetable`과 안전 구역 검사를 넣습니다. 빠지면 시야 밖이나 마을 같은 안전 구역 안의 플레이어가 쫓기거나 맞습니다.

## 설정·데이터 테이블

- `ServerConfig.ini`에는 운영 값만 두고 게임 수치는 DataTable에 둡니다. 클라이언트도 같은 CSV를 읽으므로 ini에 두면 서버만 값이 달라집니다.
- 새 설정 키는 `ServerConfig.cpp`의 `ApplyFile`과 `Print`에 넣고 `Data/Config/ServerConfig.ini`에도 적습니다. `ApplyFile`에 없는 키가 ini에 있으면 서버가 시작을 멈춥니다.
- `ServerConfig.ini`는 줄 머리의 `;`·`#`만 주석으로 보고 값 뒤 주석은 지원하지 않습니다. 모르는 키나 잘못된 값이 있거나 파일이 없으면 줄 번호와 이유를 찍고 시작을 멈춥니다.
- 비밀번호가 든 DB 연결 문자열은 파일에 적지 않고 환경변수 `JH_DB_CONNECTION`에 둡니다. ini는 저장소에 올라갑니다.
- 서버는 데이터 폴더를 환경변수 `JH_DATA_DIR` → 설정 `[Paths] DataTable`(기본 `../Common/DataTable`) 순서로 찾고, 설정의 상대 경로는 작업 폴더가 아니라 Server 루트(exe 폴더의 두 단계 위) 기준입니다. 값을 바꾼 표로 시험할 때는 사본 폴더를 `JH_DATA_DIR`에 절대 경로로 지정하고, 시작 로그의 DataTable 경로가 사본인지 확인합니다. 상대 경로는 작업 폴더 기준이고, 그 폴더에 `PlayerStatTable.csv`가 없으면 경고 없이 설정 `[Paths] DataTable`의 표로 넘어갑니다. 두 곳 모두 없거나 고른 폴더에 다른 필수 표가 빠지면 시작을 멈춥니다.
- CSV의 형식 오류, 중복 키, 범위 위반, 없는 참조는 줄 번호와 이유를 찍고 서버 시작을 중단합니다. 새 열이나 표를 추가하면 같은 수준의 검사를 넣습니다. 조용히 넘기면 데이터 버그가 실행 중에 드러납니다.
- 서버가 읽는 새 표는 `ServerData.cpp`에 `DataManager::LoadXxxTable(dir)`을 표 하나에 함수 하나로 만들고, 형식·범위·다른 표 참조 검증을 넣습니다. 조회 함수는 `Get<이름>Data`로 짓습니다.
  - 다른 표를 참조하는 표는 `Init()`에서 그 표 뒤에 읽고, 로더 위에 `// 앞 표 의존: <표>(<열>)` 주석으로 참조하는 표를 적습니다. 순서가 틀리면 참조 검사가 빈 표를 보고 전부 실패합니다.
- 맵 마커가 가리키는 몬스터·NPC 종류나 구역이 표에 없으면 그 마커만 건너뛰고 ERROR를 남깁니다. Room은 실행 중에도 만들어지므로 여기서 서버를 멈추지 않습니다.
- 봇(`Tools/DummyClient/Data/BotData.cpp`)은 `SkillTable`·`NpcTable`·`EconomyTable`만 직접 읽습니다. 새 표는 봇 행동에 꼭 필요할 때만 넣습니다.

## 시작·종료·지표

- 실패할 수 있는 시작 단계(설정 → DataTable → 포트 → DB)는 로거 전용 스레드를 뺀 스레드를 만들기 전에 둡니다. 스레드를 만든 뒤 `exit()`하면 전역 소멸자가 끝나지 않는 스레드를 join하느라 프로세스가 멈춥니다.
- 서버 가동 후 정상 종료 절차를 밟을 수 있는 치명 오류는 `Shutdown::Request`로 종료를 요청합니다. 즉시 프로세스를 끝내면 접속 해제에 따른 마지막 저장을 건너뜁니다.
- 지표 열을 바꾸면 `Metrics.cpp`의 `CSV_HEADER`와 행 출력을 함께 고칩니다. 열 이름을 바꾸면 이름으로 읽는 `Server/Tests/Load/summarize_load.py`도 고칩니다.

### 정리 지표

- 접속이 모두 끝난 뒤 정리가 빠지지 않았는지 보는 지표와 기준은 [Docs/QA/Testing.md](../Docs/QA/Testing.md#정리-지표)에 있습니다.
