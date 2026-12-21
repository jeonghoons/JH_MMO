# 클라이언트 구조

UE 클라이언트(`UEClient/JM/`)의 공통 기반인 모듈 구성, 생성된 Protobuf 코드, 서버 접속과 송수신 스레드, 캐릭터 액터, Room 변경, 키 배치를 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

서버의 공통 기반은 [Server/Architecture.md](../Server/Architecture.md)에 있습니다.

## 모듈 구성

- `Game/`은 게임 모드·GameInstance·드랍·투사체·경고 장판 액터입니다.

## 생성된 Protobuf 코드

- 생성된 Protobuf 소스는 `GanPackets.bat`이 `ThirdParty/JMProtocol/`에 복사하고, `Source/JM/Protocol/JMProtocol_*.cpp`가 감싸서 컴파일합니다.
  - `ThirdParty/JMProtocol/`은 UE가 자동으로 컴파일하지 않는 곳이라 감싸는 파일이 있어야 컴파일됩니다.
  - 감싸는 파일은 경고·매크로 보호(`THIRD_PARTY_INCLUDES_START`, `check`·`verify` 매크로 치우기) 안에서 `.pb.cc`를 컴파일합니다.
- 게임 코드가 include할 헤더와 생성 코드를 다루는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)와 [Common/Protocol/AGENTS.md](../../Common/Protocol/AGENTS.md)에 있습니다.

## 서버 접속

- 서버 주소·포트·접속 제한 시간은 `Config/DefaultGame.ini`의 `[/Script/JM.JMNetworkManager]` `ServerHost`·`ServerPort`·`ConnectTimeoutSec`입니다. 다른 PC의 서버에 붙을 때는 명령줄 `-ServerHost=`·`-ServerPort=`가 ini보다 우선합니다.
- 접속은 백그라운드 스레드에서 하고 결과만 게임 스레드로 넘깁니다. 실패 이유는 `LogJMNet`의 `Connect host:port -> refused|timeout|bad address|cancelled` 줄로 봅니다.

## 송수신 스레드

- 받은 패킷은 수신 워커가 큐에 넣고 게임 스레드(`UJMNetworkManager::Tick`)가 처리합니다. 그래서 패킷 처리 함수는 UObject를 그대로 만져도 됩니다.
- 하트비트(`CS_PING`)는 게임 스레드가 아니라 송신 워커 스레드가 보냅니다. 게임 스레드가 맵 로딩으로 멈춰도 서버의 유휴 타임아웃에 걸리지 않게 하려는 것입니다.
  - 보내는 간격은 `Config/DefaultGame.ini`의 `HeartbeatIntervalSec`입니다.
  - 서버의 유휴 타임아웃은 [Server/Architecture.md](../Server/Architecture.md#연결-끊기)에 있습니다.
- 송신 워커가 하트비트를 송신 큐에 넣지 않고 보내는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다.

## 캐릭터 액터

- `ANpcCharacter`·`BP_Npc`는 이름과 달리 몬스터 액터입니다. 마을 NPC는 플레이어 액터 클래스(`AJMPlayer`)로 만듭니다.

## Room 변경

- 같은 레벨·다른 레벨의 Room 변경 흐름과 레벨 전환 너머로 넘기는 값은 [World.md](World.md#room-이동)에 있습니다.

## 키 배치

Input Action의 키는 `Content/Input/IMC_Default`에 매핑돼 있습니다. 키를 더하거나 바꿀 때 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다.

| 키 | Input Action | 하는 일 |
|---|---|---|
| W·A·S·D, 방향키 | `IA_Move` | 이동. 자동 걷기를 멈춤 |
| 마우스 이동 | `IA_MouseLook` | 카메라 회전 |
| 좌클릭 | `IA_Attack` | 기본 공격, 조준 중이면 스킬 확정. 커서가 보이면 공격하지 않음 |
| 우클릭 | `IA_CancelAim` | 조준 취소. 커서가 보이면 NPC·포털 자동 걷기, 플레이어 메뉴 |
| 1~5 | `IA_Skill1`, `IA_QuickSlot2`~`5` | 액티브 칸. 근접 스킬은 바로 시전, 활 스킬은 조준([Combat.md](../Design/Combat.md)), 소비 아이템은 사용 |
| F | `IA_Interact` | 줍기, NPC, 포털 |
| I | `IA_Inventory` | 인벤토리 창 |
| P | `IA_Party` | 파티 창 |
| K | `IA_Auction` | 경매 창 조회 모드 |
| L | `IA_Quest` | 퀘스트 목록 |

- 왼쪽 `Ctrl`(커서 모드 켜고 끄기), 왼쪽 `Alt`(누르는 동안 둘러보기), `Esc`(플레이어 메뉴·시스템 메뉴 닫기)는 Input Action이 아니라 `AJMPlayerController`의 `BindKey`로 묶습니다.
- `IA_Trade`(T)·`IA_PartyInvite`(G)는 `IMC_Default`에 키가 매핑된 채 남아 있지만 C++에서 바인딩하지 않아 눌러도 아무 일이 없습니다. 거래·파티 초대는 플레이어 메뉴에서 엽니다.
