# 명명 규약 (CC11, D-331)

이 프로젝트에서 이름을 짓는 규칙입니다. 지금 코드에서 가장 많이 쓰는 형태를 규칙으로 삼았고, 어긋나던 것은 CC11에서 고쳤습니다. 아래 "허용 예외"에 적힌 것만 규칙과 다르게 둡니다. 새 코드는 이 문서를 따르고, 규칙에 없는 경우는 같은 폴더의 기존 코드를 따릅니다.

공통
- 주석은 그 파일의 언어(대부분 한국어)를 따릅니다. 한글이 든 C++ 파일은 UTF-8 BOM을 유지합니다.
- 줄임말은 널리 쓰는 것만 쓰고(`Id`·`Db`·`Hp`·`Mp`·`Aoi`), 같은 뜻의 이름이 이미 있으면 그 표기를 따릅니다.

## 1. 서버 (C++ — `Server/ServerCore`·`GameServer`·`Tools`)

| 대상 | 형태 | 예 |
|---|---|---|
| 클래스·구조체 | PascalCase, 접두 없음(`C`·`I` 없음) | `Room`, `GameSession`, `RoomCombat` |
| 타입 별칭 | `using` + PascalCase(`typedef` 안 씀) | `using TimePoint = ...` |
| 함수·메서드 | PascalCase | `CastSkill`, `PushJob` |
| 패킷 핸들러 | `Handle_<패킷 이름>` | `Handle_CS_LOGIN` |
| 값을 꺼내는 함수 | `GetX()`, bool은 `IsX`·`HasX`·`CanX` | `GetCombat()`, `IsTcpNoDelay()` |
| 비공개 멤버 변수 | `_camelCase` | `_players`, `_closed` |
| static 멤버 변수 | `_camelCase`(인스턴스 멤버와 같음) | `_alive`, `_skillTable` |
| 데이터 구조체의 필드·공개 필드 | 접두 없는 camelCase | `ServerConfig::workerThreads`, `Player::partyId` |
| 지역 변수·매개변수 | camelCase | `targetId`, `nowMs` |
| 함수 안의 static 상수 표 | `kPascal` | `kEquipColumns` |
| 전역 변수 | `GPascal`(파일 전용 익명 네임스페이스 포함) | `GRoomManager`, `GReporterMutex` |
| `constexpr` 상수·매크로 | UPPER_SNAKE | `MAX_PACKET_SIZE`, `LOG_INFO` |
| 열거형 | `enum class` + PascalCase 값 | `MonsterState::Trace`, `RoomKind::Town` |
| 네임스페이스 | PascalCase | `Metrics`, `ServerPaths` |
| 파일 | 담은 클래스 이름 그대로(PascalCase) `.h`/`.cpp` | `RoomCombat.h` |
| 폴더 | PascalCase | `Game/Room/` |

- 두 프로젝트(ServerCore·GameServer)에 같은 파일 이름을 만들지 않습니다(include 경로가 겹침).
- 허용 예외(이유가 있어 그대로 둠)
  - `DB_` 접두 구조체(`DB_PlayerInfo`, `DB_ItemOp` 등): DB 행·DB 작업과 1:1인 구조체임을 표시합니다.
  - `ITEM_LOC_*`처럼 DB 값과 맞춘 상수, protobuf 생성 이름(`Protocol::…`, UPPER 열거값), `pch.h`.
  - 버퍼·컨테이너·파일 래퍼의 짧은 접근 함수는 명사형도 씁니다(`ReadPos`·`DataSize`·`FreeSize`·`Path`·`Rows`·`Items`·`NumPlayers` 등 — 사용자 결정). 새로 만드는 접근 함수는 `GetX`로 짓습니다.
  - `operator<<`가 내는 로그 문자열은 이름과 별개입니다(`MonsterState::Trace` → `"TRACE"`).

## 2. 클라이언트 (UE C++ — `UEClient/JM/Source`)

- UE 접두를 지킵니다: `U`(UObject)·`A`(Actor)·`F`(구조체·UObject 아닌 클래스)·`E`(열거형)·`I`(인터페이스).
- **`JM` 접두는 역할로 정합니다**(사용자 결정, D-331). 게임의 뼈대 클래스에는 붙이고, 개별 기능 클래스에는 붙이지 않습니다.
  - 붙임: GameInstance·PlayerController·CheatManager·캐릭터 베이스와 플레이어(`AJMCharacterBase`·`AJMPlayer`·`AJMMyPlayer`), GameInstanceSubsystem 매니저 전부(`UJMDataManager`·`UJMNetworkManager`·`UJMObjectManager` …), 공용 부모(`UJMUserWidget`·`UJMAnimInstance`), 설정(`UJMDataSettings`), 매니저가 가진 사본 구조체(`FJMInventoryItem`), 로그 카테고리(`LogJM*`), 델리게이트(`FOnJM<X>Changed`).
  - 붙이지 않음: 개별 위젯(`UInventoryWidget`), 부품(`UMyCastComponent`), 데이터 행(`FItemTableRow`), 게임 액터(`ADropItemActor`·`ANpcCharacter`), 애님 노티파이, 에디터 모듈 도구.
  - 파일 이름은 클래스 이름에서 UE 접두를 뺀 것입니다(`UJMDataManager` → `JMDataManager.h`).
- 멤버·함수는 PascalCase, bool은 `b` 접두(`bIsDead`).
- 패킷 핸들러는 `Handle_SC_<패킷>`(`FPacketHandler`), 매니저의 처리 함수는 `HandleX`.
- 로그는 `JMLog.h`의 카테고리, 개발 콘솔 명령은 `UJMCheatManager`(`UEClient/JM/CLAUDE.md` "구조 규칙").
- 클래스 이름을 바꾸면 `Config/DefaultEngine.ini` `[CoreRedirects]`에 `+ClassRedirects`를 넣고, 그 클래스의 ini 구역(`[/Script/JM.<이름>]`)도 함께 바꿉니다.
- 허용 예외: `Network/SendBuffer`의 `_buffer`·`_writePos`(서버 코드와 같은 꼴로 옮겨 온 버퍼).

## 3. 에셋 (`UEClient/JM/Content`)

| 종류 | 접두 | 예 |
|---|---|---|
| 블루프린트 | `BP_` | `BP_GameMode`, `BP_JMPlayerController` |
| 위젯 블루프린트 | `WBP_` — C++ `U<Name>Widget`이면 `WBP_<Name>` | `WBP_Chat` |
| 애님 블루프린트 / 애님 레이어 인터페이스 | `ABP_` / `ALI_` | `ABP_PlayerBase`, `ALI_Weapon` |
| 몽타주 / 시퀀스 / 블렌드스페이스 | `AM_` / `AS_` / `BS_` | `AM_Common_Hit` |
| 스켈레탈 메시 / 스태틱 메시 | `SK_` / `SM_` | `SK_00_Top_M` |
| 머티리얼 / 인스턴스 | `M_` / `MI_` | `M_Equip_PBR` |
| 텍스처 / 아이콘 | `T_` / `T_Icon_<키>` | `T_Icon_00_Top` |
| 데이터 테이블 | `DT_<Name>Table` — C++ `F<Name>TableRow`와 짝 | `DT_ItemTable` |
| 파티클 | `P_` | |
| 입력 액션 / 매핑 컨텍스트 | `IA_` / `IMC_` | `IA_Attack` |
| **맵(레벨)** | **접두 없음**, PascalCase(사용자 결정, D-331) | `Continent01`, `TestLevel`, `GearGallery` |

- 무기 애셋 이름은 D-030·D-072(`AS_`·`AM_`·`BS_<무기 애셋명>_<동작>`, 공용 `AM_Common_<동작>`), 장비 폴더·키는 D-241(`kit-gear` 스킬).
- 위젯 안의 요소 이름은 공용 스타일 규칙을 따릅니다: 창 바탕 `Panel…`, 칸 바탕 `SlotBg…`, 버튼 `Btn…`, 글자 `Txt…`, 제목 `TxtTitle…`(`UEClient/JM/CLAUDE.md` "공용 UI 스타일").
- 외부 팩(`_ThirdParty`·`Paragon*`·`CoreC`)은 원래 이름을 그대로 둡니다.

## 4. Python (`Content/Python/jm_kit`·`jm_mcp`, `Tools/`, 시험 스크립트)

- 모듈·함수·변수는 snake_case, 모듈 안에서만 쓰는 것은 `_` 접두, 상수는 UPPER_SNAKE.
- MCP 툴셋 인자는 `X | None = None` 형식(`UEClient/JM/CLAUDE.md` "에디터 MCP").

## 5. 쓰지 않는 코드

부르는 곳이 없는 함수·멤버·파일은 남겨 두지 않고 지웁니다(D-331, 외부 라이브러리 제외). "나중에 쓸" 뼈대도 지금 쓰지 않으면 지우고 git 기록에서 되살립니다. UE 리플렉션 대상(`UFUNCTION`·`UPROPERTY`·`UCLASS`)은 C++ 말고도 에셋·ini에서 쓰일 수 있으므로, 지우기 전에 `Content`의 `.uasset`·`.umap`과 `Config/*.ini`에서 이름을 찾아봅니다.
