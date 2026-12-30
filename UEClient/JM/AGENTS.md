# UEClient/JM/AGENTS.md

`UEClient/JM/`(UE 클라이언트)의 코드와 에디터 작업에서 지킬 규칙과 함정입니다. 구조와 그 이유는 `Docs/Client/`에 있으니 아래 지도에서 주제에 맞는 문서를 찾아 읽습니다. 서버가 계산하는 규칙(판정·검증·DB)은 [Server/AGENTS.md](../../Server/AGENTS.md)와 `Docs/Server/`에 있습니다.

## 문서 지도

| 파일 | 다루는 것 |
|---|---|
| [Docs/Client/Architecture.md](../../Docs/Client/Architecture.md) | 공통 기반: 모듈 구성, 생성된 Protobuf 코드, 서버 접속과 송수신 스레드, 캐릭터 액터, Room 변경, 키 배치 |
| [Docs/Client/CodingStyle.md](../../Docs/Client/CodingStyle.md) | 클라이언트 C++ 코딩 규칙 |
| [Docs/Client/World.md](../../Docs/Client/World.md) | 맵 이동·로딩, 파티·던전 화면 처리 |
| [Docs/Client/ControlCamera.md](../../Docs/Client/ControlCamera.md) | 조작과 카메라 |
| [Docs/Client/CharacterEquipment.md](../../Docs/Client/CharacterEquipment.md) | 캐릭터 외형 조립과 장비 표시 |
| [Docs/Client/UI.md](../../Docs/Client/UI.md) | UI 구조와 창(인벤토리·거래·상점·경매·로그인·퀘스트 등) |
| [Docs/Client/Combat.md](../../Docs/Client/Combat.md) | 전투 표시: 시전, 판정 표시, 피격 효과, 몬스터 표시 |
| [Docs/Client/Animation.md](../../Docs/Client/Animation.md) | 애니메이션 |
| [Docs/Art/ArtConcept.md](../../Docs/Art/ArtConcept.md)·[AssetNaming.md](../../Docs/Art/AssetNaming.md)·[ExternalAssets.md](../../Docs/Art/ExternalAssets.md)·[VarcoArmor.md](../../Docs/Art/VarcoArmor.md) | 아트 |
| [Common/Protocol/AGENTS.md](../../Common/Protocol/AGENTS.md) | 프로토콜 규칙(실행 절차는 `gen-packets` 스킬) |

## 빌드와 소스

- 클라이언트 C++ 빌드는 `ue-build` 스킬로 합니다. 에디터가 켜져 있으면 Live Coding이 명령줄 빌드를 막습니다.
- **게임 코드는 `.pb.h`가 아니라 `Protocol/JMProtocol.h`를 include합니다.** 직접 include하면 UE의 `check`·`verify` 매크로와 부딪혀 컴파일이 깨집니다.
- 생성된 Protobuf 코드는 `JM` 모듈 안에서 컴파일하고 별도 UE 모듈로 빼지 않습니다. 별도 DLL이면 protobuf 전역 상태가 두 벌이 됩니다.
- `#include`는 모듈 루트 기준 경로(`"Managers/JMObjectManager.h"`)로 씁니다.
- C++ 소스는 UTF-8로 저장합니다. UBT가 `/utf-8`로 컴파일하므로 BOM은 있어도 없어도 됩니다.
- `LogTemp`를 쓰지 않고 `JMLog.h`의 카테고리를 씁니다: `LogJMNet`(Network/), `LogJMData`(`JMDataManager`), `LogJMGame`(그 밖 Managers/·Character/), `LogJMPlayer`(Player/), `LogJMUI`(UI/), `LogJMCheat`(개발 명령). 에디터 모듈은 `LogJMEditor`를 씁니다.
- 이름 규칙(`JM` 접두를 붙이는 기준 포함)은 [Docs/Client/CodingStyle.md](../../Docs/Client/CodingStyle.md)를 따릅니다. 클래스 이름을 바꾸면 `[CoreRedirects]`와 ini 구역도 바꿉니다.

## 서버 값 반영

- **판정·피해·사망은 서버가 정하므로 클라이언트에 판정 로직을 두지 않습니다.** AnimNotify는 시전·연출 타이밍에만 씁니다.
- **매니저의 서버 사본은 private에 두고 const 조회 함수로만 내보내며, 값은 그 매니저의 패킷 처리 함수만 바꿉니다.** 다른 곳에서 바꾸면 서버 값과 화면이 어긋납니다.
- 매니저가 돌려준 액터의 공개 함수(`SetServerHp` 등)는 매니저의 패킷 처리 안에서만 부르고, 매니저 밖에서 액터의 서버 상태를 바꾸지 않습니다.
- UI 창은 매니저의 서버 사본을 그리기만 하고, 요청을 보낸 뒤 화면은 서버 응답이 와야 바뀝니다. 받은 파티 초대 표시만 예외로, 수락·거절을 누르면 바로 지웁니다. 거절에는 서버가 응답하지 않아 기다리면 초대 창이 남습니다. 파티에 들어간 상태는 서버 응답으로 바꿉니다.
- 클라이언트는 `PlayerStatTable`에서 HUD 경험치 바의 분모 `ExpToNext`만 읽고, 스탯 값은 서버의 `ObjectInfo.stat`을 씁니다.

## 네트워크·패킷

- 새 패킷을 받으면 `FPacketHandler::Init`에 `RegisterHandler`로 등록하고, `Handle_*`는 담당 매니저의 `Handle*`만 부릅니다. 보내는 패킷은 `UJMNetworkManager`에 `Send*` 함수로 넣습니다.
- 인게임 레벨은 서버가 정합니다(로그인 응답 `SC_LOGIN`과 `SC_ROOM_CHANGE`의 `map_name`). 클라이언트 코드에 인게임 레벨 이름을 적지 않습니다.
- 로그인 화면에 서버 요청을 추가하면 `ULoginWidget::GetConnectedNetManager`를 거칩니다. 연결 전에는 아무 요청도 보내지 않습니다.
- **송신 큐의 생산자는 게임 스레드 하나로 유지합니다.** 송신 워커에서 만든 하트비트는 큐에 넣지 않고 소켓으로 직접 보냅니다. 워커에서 큐에 넣으면 단일 생산자 큐(`TQueue`)의 조건이 깨집니다.

## Room 이동과 레벨 전환

- **Room에 딸린 클라이언트 상태를 추가하면 `UJMObjectManager::HandleRoomChange`(전투 연출 기록은 `UJMFxManager::Clear`)와 `AJMMyPlayer::ResetForRoomChange`가 부르는 부품 정리 함수에 정리 코드를 넣습니다.** 빠지면 옛 Room의 상태가 새 Room에 남습니다.
  - `HandleRoomChange`는 레벨이 바뀌면 중간에서 돌아가므로, 같은 레벨과 다른 레벨 이동에 모두 필요한 정리는 그 분기 앞에 넣습니다.
  - 레벨이 바뀔 때는 `UJMObjectManager::ClearObjects`가 액터 목록을 비웁니다. 액터 목록을 새로 만들면 이 함수에도 넣습니다.
- **레벨 전환 뒤 새 액터에 다시 넣어야 하는 내 캐릭터 값은 `FRoomTravelCarry`·`GetTravelState`·`ApplyTravelState` 세 곳에 함께 넣습니다.** 서버는 보정 순번을 0으로 되돌리지 않으므로 빠뜨리면 이동이 전부 버려집니다.
  - 매니저가 들고 있어 레벨 전환 뒤에도 남는 값(부활 가능 시각·아이템 재사용 대기 등)은 Room 이동에서는 두고, 로그인 뒤 첫 입장과 로그인 화면 복귀 때 `UJMObjectManager::ResetRoomTravel`에서 지웁니다.
- 파티·퀘스트·인벤토리 사본은 Room 이동·레벨 전환에 비우지 않습니다. 퀘스트·인벤토리는 서버가 다시 보내지 않고, 파티는 도착한 뒤에야 다시 와서 비우면 로딩 중에 빈 창이 보이기 때문입니다.
  - 파티·퀘스트는 `ReturnToLogin`에서, 인벤토리는 `SwitchGameMapLevel`이 Room 이동이 아닐 때만 비웁니다.

## 매니저·서브시스템

- 스킬·피격 이펙트, 투사체 연출, 몬스터 경고 표시 같은 전투 연출은 `UJMObjectManager`가 아니라 `UJMFxManager`에 넣습니다.
- HUD에 새 표시를 넣으면 매니저에 델리게이트를 두고 위젯이 `NativeConstruct`에서 구독합니다. 패킷 처리·매니저·부품은 HUD·채팅 위젯을 직접 찾지 않습니다.
  - 한 곳에서만 쓰는 1:1 창(가입 결과, 부활 창, 플레이어 메뉴)만 `UJMUIManager::GetWidget`으로 찾습니다.

## 캐릭터와 조작

- `AJMMyPlayer`에는 입력·카메라·외부 호출 창구만 두고, 일은 `Player/Components/`의 부품이 합니다.
  - BP에 값이 든 입력 `UPROPERTY`·카메라·범위 표시 데칼은 `AJMMyPlayer`에 둡니다. 부품으로 옮기면 `BP_MyPlayer`에 넣어 둔 값이 사라집니다.
  - `AJMMyPlayer` 밖에서는 부품을 직접 부르지 않고 액터의 래퍼 함수를 부릅니다. 부품끼리는 서로 직접 불러도 됩니다.
- 서버가 보낸 캐릭터(플레이어·몬스터·마을 NPC)는 `AdjustIfPossibleButAlwaysSpawn`으로 생성합니다. 기본값은 겹치면 생성을 취소하므로, 서버 z가 바닥 높이인 몬스터처럼 캡슐이 지형과 겹치면 몬스터·다른 플레이어가 보이지 않습니다.
- 몬스터(`ANpcCharacter`)의 서버 z는 지면 높이이므로 위치를 쓸 때 `GetServerZOffset`(크기 배율이 반영된 캡슐 반높이)을 더하고, 화면에 세울 높이는 `FindDisplayFeetZ`로 잡습니다. 빼면 원격 보간과 이동 컴포넌트가 높이를 두고 다퉈 서 있는 몬스터가 떱니다.
- **서버에는 캐릭터끼리 충돌이 없으므로 내 캐릭터 위치를 서버 모르게 바꾸는 충돌·밀기(Pawn 막기, 밀어내기, 쓸기로 막히는 이동)를 추가하지 않습니다.** 넣으면 서버 위치와 어긋나 보정에 끌려갑니다.
- 살아 있는 몬스터 캡슐의 `Pawn` 응답은 조준 보조 검색(`ECC_Pawn` 스윕)이 쓰므로 끄지 않습니다. 끄면 조준 보조가 몬스터를 찾지 못합니다.
- 인게임에서 커서를 보이게 하는 코드는 `ShowCursorCentered`를 씁니다. 커서가 늘 화면 가운데에서 나타나야 하기 때문입니다.
- 자동 걷기를 멈춰야 하는 새 상태를 추가하면 `StopAutoWalk`를 부릅니다. 빠지면 상태가 바뀌어도 자동 걷기가 계속됩니다.
- 새 키를 쓰기 전에 [키 배치 표](../../Docs/Client/Architecture.md#키-배치)와 `Content/Input/IMC_Default`를 함께 보고, 키를 바꾸거나 더하면 표도 고칩니다. `IMC_Default`는 uasset이라 검색되지 않으므로 표가 빠지면 겹치는 키를 알아채기 어렵습니다.

## 전투 표시

- 내 시전에 먼저 보이는 것(선반영)을 추가하면 `UMyCastComponent::UndoPendingCast`에 되돌리는 코드를 함께 넣습니다. 빠지면 서버가 거부한 시전의 흔적이 화면에 남습니다.
- 보스 경고 장판과 돌진은 서버 패킷(`SC_MONSTER_ATTACK`)이 준 값(`telegraph_ms`·모양·크기·지점·`dash_end`)으로만 그리고, 클라이언트가 `SkillTable`에서 따로 계산하지 않습니다.
- 깊게 투영하는 바닥 데칼(경고 장판·내 범위 표시·타격 이펙트의 바닥 층)을 띄울 때마다 `UJMFxManager::StopCharactersReceivingDecals`를 부릅니다. 빠지면 안에 선 캐릭터 몸이 칠해지고, 장비 메시는 장착 때 새로 붙어 한 번만 꺼서는 안 됩니다.
- 서버의 경고 지점·패턴 지점·패턴 시전·행동 잠금 규칙이나 클라이언트의 경고 수신 분기를 바꾸면 미리보기(`ATestPlayer`)도 함께 고칩니다. 빠지면 서버 없는 미리보기가 실제 화면과 달라집니다.

## 데이터 표

- DataTable 애셋은 UE가 쓰는 형태로 `Content/Data/DT_<Table>.uasset`에 두고, Row 구조체는 `Source/JM/Data/<Table>Row.h`에 둡니다. `<Table>`은 `AccountTable`처럼 CSV 파일 이름입니다.
- **게임 실행 중에 DataTable은 `UJMDataManager`로만 조회합니다.** 다른 곳에서 표를 직접 읽으면 경로와 캐시가 흩어집니다. 에디터 모듈(`JMEditorTools`)의 미리보기와 내보내기는 직접 읽습니다.
- DataTable 애셋 경로는 코드에 쓰지 않고 `UJMDataSettings`(`DefaultGame.ini`)에서 지정합니다.
- 표의 키는 첫 열 `Name`에 씁니다. UE가 첫 열을 RowName으로 쓰므로 Row 구조체에 `Id` 필드를 두지 않습니다. 정수 키는 `FName(*FString::FromInt(Id))`로, `UIStyleTable`은 토큰 이름으로 조회합니다. 키 규칙은 [DataTables.md](../../Docs/Design/DataTables.md)에 있습니다.
- `Data/<Table>Row.h`의 필드는 CSV 열과 이름이 1:1입니다. CSV에 열을 넣거나 빼면 Row 구조체도 함께 고칩니다. 어긋나면 임포트 때 그 열이 조용히 빠집니다.
- CSV의 enum 열에 새 값을 넣으면 UE enum에 먼저 추가합니다. 없으면 그 값이 임포트되지 않습니다.
- **UE가 읽는 표(Account·Body·Item·Monster·MonsterPhase·MonsterSkill·Movement·Npc·PlayerStat·Quest·Skill·UIStyle·WeaponType·World)의 CSV를 고치면 `DataTableReimportTools.reimport_csv`로 해당 `DT_*`를 다시 채웁니다.** 빠뜨리면 클라이언트만 옛 값을 씁니다. Drop·Economy·Shop·Spawn은 `DT_*`가 없어 다시 채우지 않습니다.
- `DT_*` 애셋은 에디터에서 직접 고치지 않습니다. 값은 CSV에서, 수치 원본이 `balance.py`나 `item_table_export`인 열은 그 도구에서 고칩니다.
  - 에디터의 Export as CSV로 CSV를 덮으면 첫 열 머리가 `---`가 되어 서버가 `Name` 열을 찾지 못하고 시작을 멈춥니다.
- UE가 읽는 표를 추가하면 Row 구조체 `F<Table>Row`(`Id` 필드 없음) → `create_from_csv`로 `DT_<Table>` → `UJMDataSettings`에 경로(`DefaultGame.ini`) → `UJMDataManager`에 조회 함수 순서로 넣습니다.
  - 새 표는 위의 UE가 읽는 표 목록에도 넣습니다. 빠지면 CSV를 고쳐도 DT 재가져오기를 놓칩니다.

## UI

- `UJMUIManager`가 보이게 하는 위젯은 `SelfHitTestInvisible`이고 창 안의 패널은 `Visible`로 둡니다. 화면 전체 위젯이 클릭을 받으면 위 창이 아래 창을 막습니다. 시스템 메시지 창만 일부러 화면 전체를 막습니다.
- 프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다. 공용 글꼴·버튼 틀·그림자를 여기서 입힙니다.
  - `NativeOnInitialized`에서 위젯 트리의 글자에 `UIStyleTable` 글꼴을 입히고(크기·굵기는 WBP 값 유지), 이름이 `TxtTitle`로 시작하는 글자에는 제목 글꼴을 입힙니다.
- WBP의 창 바탕 Border 이름은 정확히 `Panel`, 칸 바탕은 `SlotBg`, 버튼은 `Btn`으로 시작해야 공용 브러시가 입혀집니다.
  - `Btn` 버튼은 글자색도 `ButtonText`로 덮이고, `BtnPrimary`로 시작하는 버튼은 주 버튼으로 입혀집니다. 창 코드가 `ApplyButtonStyle(…, true)`로 정할 수도 있습니다.
  - 글자는 `Txt`, 제목 글자는 `TxtTitle`로 시작하는 이름을 씁니다.
- C++로 글자 위젯(`UTextBlock` 등)을 새로 만들면 `JMUIStyle::ApplyTextStyle`로 글꼴과 크기 토큰을 함께 입힙니다. 글꼴만 바꿀 때는 `JMUIStyle::ApplyFont(this, 글꼴 정보, JMUIStyle::Body)`를 씁니다. 빠지면 프로젝트 글꼴이 입혀지지 않습니다.
- 새 창은 공통 창 틀 `WBP_Window`를 이름 `Frame`으로 넣고, 글자 크기·간격·색은 `UIStyleTable` 토큰(`JMUIStyle::Token`)으로만 정합니다.
  - 창 안에 따로 `Panel`·`TxtTitle`·닫기 버튼을 두지 않습니다. 모두 창 틀에 있습니다.
  - 목록 줄은 `WBP_ListRow`를 쓰고, 글자 크기·색은 토큰으로만 정하며 `EditAnywhere` 크기 속성을 만들지 않습니다. 그 안의 `RowButton`은 공용 버튼 틀 대신 줄 바탕색을 쓰려고 일부러 `Btn`으로 시작하지 않습니다.
- 아이템 칸을 쓰는 창은 칸을 `CreateWidget(this, …)`로 만듭니다. 그래야 툴팁이 창의 `Frame`을 찾아 창 밖에 뜹니다.
- 다른 플레이어 이름표에 들어가는 값(레벨·이름·파티 여부)이 바뀌는 경로를 추가하면 `UJMObjectManager::RefreshPlayerNameplate`(매니저 밖에서는 `RefreshPlayerNameplates`)를 부릅니다. 빠지면 이름표에 옛 값이 남습니다.
- 숫자 입력칸은 글자가 바뀔 때 `JMNumberInput::KeepDigits`로 고치고 값은 `JMNumberInput::Parse`로 읽습니다. `Atoi64`로 바로 읽으면 "10,000"이 10이 됩니다.
- UI 토큰을 추가할 때는 `UIStyleTable.csv` 행, `JMUIStyle::Token` 상수, 읽는 코드를 함께 넣고 쓰지 않는 토큰 행은 두지 않습니다.
- 새 인게임 창은 `AIngameGameModeBase`에서 `UJMUIManager::RegisterWidget`으로 등록하고, ZOrder는 창 칸 120~129 중 비어 있는 번호를 씁니다. 남의 신청·초대에 답하는 창(거래·파티)은 다른 창보다 위에 둡니다. 크로스헤어 100 위, 부활 150·시스템 메시지 200 아래여야 클릭이 막히지 않습니다.
  - 단축키로 여는 창을 추가하면 HUD 메뉴 버튼과 `AJMMyPlayer::Toggle*Window` 래퍼도 넣습니다.
- `UJMUIManager`에 창으로 등록하는 위젯은 틱을 끄지(Never) 않습니다. 매니저가 창을 열 때마다 `PlayOpenFade`(0.1초)를 부르고 `NativeTick`이 투명도를 올리므로, 틱이 꺼지면 창이 투명한 채 남습니다. 시스템 메시지 창은 이 열림 효과를 쓰지 않습니다.
- 확인이 필요 없는 안내는 `ShowNotice`, 전투 중에 누르는 조작의 거부는 `ShowRejectNotice`를 씁니다. `ShowSystemMessage`는 그 밖의 거부·오류와 가입 결과(확인 버튼 있음), 입장·레벨 이동 대기(확인 버튼 없음, 코드에서 닫음)에만 씁니다. 안내마다 확인 창을 띄우면 흐름이 끊깁니다.
- 인벤토리에서 아이템을 고르는 창을 추가하면 `UInventoryWidget::OnSlotRightClicked` 분기에 넣고, 다른 고르기 창과 함께 열리지 않게 합니다. 분기가 겹치면 우클릭이 엉뚱한 창으로 갑니다.
- 경매 요청은 `UJMAuctionManager` 함수로만 보내고 버튼은 `CanSearch`·`CanAct`로 끕니다. 요청 간격(`SC_AUCTION_LIST`로 받은 `EconomyTable` 값 + 여유 0.1초)은 매니저가 지키며, 직접 보내면 간격을 놓쳐 서버가 `AUCTION_RESULT_TOO_FREQUENT`로 거부할 수 있습니다.
- 위젯 컴포넌트가 만든 위젯은 `NativeOnInitialized`가 불리지 않으므로 초기화 코드를 `Initialize`에 둡니다. 빠지면 이름표·HP 바가 비어 나옵니다.
  - 공용 글꼴도 자동으로 입혀지지 않으므로 `ApplyFont`를 직접 부릅니다.
- 화면 공간 위젯 컴포넌트(이름표·HP 바)는 숨긴 채 시작하면 나중에 켜도 화면 층에 붙지 않으므로, 컴포넌트는 켜 두고 위젯 표시만 바꿉니다.
- 하드웨어 커서 설정(`DefaultEngine.ini`의 `HardwareCursors`)은 에디터를 다시 시작해야 반영됩니다.

## 애니메이션

- 루트 모션은 쓰지 않습니다(`ABP_PlayerBase`의 `RootMotionMode = IgnoreRootMotion`). 애니메이션이 캐릭터를 옮기면 서버가 정한 위치와 어긋납니다.
- 뼈대가 다른 몬스터도 공용 `ABP_MonsterBase`와 `MonsterTable` 외형 열로만 붙이고 몬스터별 AnimBP를 만들지 않습니다. `AnimClass`를 비워도 되는 경우는 [Combat.md](../../Docs/Client/Combat.md#몬스터-표시)에 있습니다.
- 몬스터 이동 블렌드스페이스 샘플에는 손으로 배율을 넣지 않습니다. 동작 파일을 바꾸면 `jm_kit` `mn_fit_locomotion`(`dry_run` false)을 한 번 돌려 자연 속도에 다시 놓습니다. 재생 배율은 `UMonsterAnimInstance`가 계산합니다.
  - 샘플을 더하거나 뺄 때도 이 도구를 씁니다(`add`·`remove`). Python으로 `sample_data`만 바꾸면 엔진이 실행용 구간을 다시 계산하지 않아, 몬스터가 움직이는 순간 클라이언트가 꺼질 수 있습니다. 맞는지는 `mn_bs_check`로 봅니다.
- 몽타주의 노티파이(`Skill Hit`·`Swing End`, 클래스 `UAnimNotify_SkillHit`·`UAnimNotify_SwingEnd`)를 옮기거나 몽타주 길이를 고치면 에디터를 닫고 `Common/DataTable/ExportSkillTiming.bat`을 실행한 뒤 서버를 다시 시작합니다. 빠지면 서버의 판정·이동 잠금 시각이 화면과 어긋납니다.
  - 이 배치가 `SkillTable.csv`와 `DT_SkillTable`을 함께 갱신하므로 따로 reimport하지 않습니다.

## 에디터·에셋

### 레벨

- 인게임 레벨의 GameMode Override는 `BP_GameMode`(부모 `AIngameGameModeBase`)로 둡니다. `BP_TestGameMode`는 서버 없이 걸어 보는 레벨에만 씁니다. 다른 것을 두면 창 등록 등 인게임 준비가 돌지 않습니다.

### 장비와 아이템 외형

- 스켈레탈 장비 메시를 만들면 `skeleton_check`를 반드시 통과시킵니다. 키트와 뼈대가 다르면 Leader Pose에서 팔·소매가 벌어집니다.
- **`ItemTable.csv`의 외형 열과 `BodyTable.csv`는 손으로 고치지 않고 `item_table_export` → `reimport_csv`로 만듭니다.** 손으로 고친 값은 다음 내보내기 때 덮어써지고, 재임포트를 빠뜨리면 클라이언트가 옛 값을 씁니다. 이미 있는 장비 몇 개의 외형만 바꿀 때는 지정한 행만 쓰는 `jm_kit.item_table.export_gear`를 씁니다([VarcoArmor.md](../../Docs/Art/VarcoArmor.md)).
  - 외형 열은 `AttachSocket`·`AttachM`·`AttachF`·`Mask`·`HideHair`·`BackSocket`·`BackM`·`BackF`·`HelmetHairM`·`HelmetHairF`·`SleeveTopId`·`SleeveKeepCm`·`GripOffsets`이고, `items.json`에 `row_id`가 있는 아이템의 행은 `MeshM`·`MeshF`·`StaticMesh`도 이 도구가 씁니다.
  - 외형 열을 만드는 `jm_kit.item_table.export`는 메시가 없는 행(`Slot` `None`, 소비 아이템·전리품)의 메시 찾기를 건너뛰고 빈 외형 열만 기본값으로 채웁니다. 빈 칸이면 DT 임포트가 실패합니다.

### 외부 에셋과 텍스처

- 외부 팩 에셋은 원본을 고치지 않고 Duplicate해 새 이름으로 씁니다. 팩 폴더는 git에서 빠져 있어 고친 내용이 커밋되지 않고 다시 받으면 사라집니다. CoreC를 다시 설치한 뒤 [ExternalAssets.md](../../Docs/Art/ExternalAssets.md)에 적힌 소켓(무기 궤적 2개, 장비 7개)을 되돌리는 것만 예외입니다.
- 저장소는 Git LFS를 쓰지 않고 GitHub는 파일당 100MiB를 넘으면 받지 않으므로, 커밋하는 텍스처는 긴 변 2048 이하로 줄이고 눈에 띄는 것만 4096까지 둡니다. 줄일 때는 `jm_kit.tex.reduce`를 씁니다.

## 개발 명령과 시험

- 개발용 콘솔 명령은 `UJMCheatManager`에 `UFUNCTION(Exec)`로 추가합니다. 엔진이 출시 빌드에서 CheatManager를 만들지 않으므로 출시 빌드에서 저절로 빠집니다.
  - 서버 없는 시험 폰 `ATestPlayer`의 `Test*` 명령은 TestLevel 전용이라 `UJMCheatManager`가 아니라 `ATestPlayer`에 둡니다.
- 콘솔 명령을 추가하면 `Content/Python/jm_kit/world.py`의 `_PIE_EXEC_EXACT`에도 넣습니다. 빠지면 `pie_exec`가 그 명령을 거부합니다.
- 개발용 미리보기·디버그 표시는 에디터 모듈(`JMEditorTools`)이나 `ENABLE_DRAW_DEBUG` 안에 두고, 콘솔 명령으로 켜고 끌 수 있게 합니다. 빠지면 출시 빌드에 개발 표시가 들어갑니다.
