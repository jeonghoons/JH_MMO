# UI 구조와 창

UI 공통 구조(스타일 토큰, 창 틀, 새 창 추가 순서, HUD와 이름표)와 창별 동작(인벤토리·거래·상점·경매·퀘스트·로그인)을 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

화면 구성과 문구 규칙은 [Docs/Design/UI.md](../Design/UI.md), 아이템·거래 규칙은 [Docs/Design/ItemsTrade.md](../Design/ItemsTrade.md)에 있습니다. 서버 쪽 처리는 [ItemsTrade.md](../Server/ItemsTrade.md)·[Auction.md](../Server/Auction.md)·[Quest.md](../Server/Quest.md)·[Login.md](../Server/Login.md)에 있습니다.

## 스타일

- 글자 크기·간격·색은 `UIStyleTable`의 행 이름이 키인 토큰으로 둡니다.
  - 숫자 토큰은 `Value` 열(`FontSize_*`·`Pad_Window`·`TitleBarHeight`·`Row_Pad*`·`Bar_TrailHoldSec`·`Bar_TrailDrainPerSec`)입니다.
  - 색 토큰은 `Color` 열(`Text_*`·`Row`·`Row_Selected`)입니다.
- 공통 부품과 C++로 만드는 글자는 토큰만 읽으므로 시안을 바꿀 때는 CSV 값만 고칩니다.
- `UIStyleTable`을 고쳐 다시 임포트해도 이미 만들어진 위젯에는 바로 반영되지 않고, 다음 생성(레벨 전환·재로그인) 때 반영됩니다.
- 게임 화면 위에 바로 놓이는 위젯(HUD·채팅·스킬 칸)은 `UseStrongShadow()`를 true로 덮어 진한 그림자(`Text_ShadowStrong`)를 받고, 창 글자는 약한 그림자(`Text_Shadow`)를 받습니다. WBP에서 그림자를 준 글자는 덮지 않습니다.
- 창 틀 그림(`/Game/UI/Frame/`)을 만드는 스크립트와 가져오는 방법은 [ExternalAssets.md](../Art/ExternalAssets.md#직접-그린-이미지)에 있습니다.
- `UIStyleTable` 브러시 행은 `MarginPx` > 0이면 9분할입니다.
  - 9분할 틀 텍스처의 가장자리에 양 끝이 흐려지는 선을 굽지 않습니다. 늘어날 때 흐림이 모서리 칸에만 남으므로, 그런 선은 가로로 늘어나는 이미지 한 장으로 따로 그립니다.
- 금액은 세 자리마다 쉼표(`JMUIStyle::GoldText`)로 표시하고, 입력칸은 숫자만 받습니다. 붙여 넣은 쉼표는 지우고 전각 숫자는 반각으로 바꾸며 상한을 넘으면 상한으로 고칩니다(`JMNumberInput`).

## 커서

- 하드웨어 커서는 `Content/Slate/Cursors/*.png`와 `DefaultEngine.ini`의 `HardwareCursors`입니다.
  - `Default`는 기본 커서입니다.
  - `Hand`는 클릭할 수 있는 대상 위의 커서입니다.
  - `GrabHand`는 대화할 수 있는 NPC 위의 커서입니다.
- 커서 그림을 만드는 스크립트는 [ExternalAssets.md](../Art/ExternalAssets.md#직접-그린-이미지), 설정을 바꾼 뒤 반영되는 시점은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#ui)에 있습니다.

## 새 창 만들기

1. 새 창 C++ 클래스(부모 `UJMUserWidget`)에는 `UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWindowFrame> Frame`을 두고, `NativeConstruct`에서 `Frame->OnCloseClicked`에 닫기 함수를 걸고 `NativeDestruct`에서 풉니다.
   - 제목이 상태에 따라 바뀌면 `Frame->SetTitle`을 부릅니다.
2. 새 창 WBP는 루트(화면 전체, 투명 Border, `SelfHitTestInvisible`) 아래에 `WBP_Window`를 이름 `Frame`으로 넣고 `Title`을 적은 뒤, 내용 칸 `Content`에 세로 상자를 넣어 내용을 둡니다.
3. 창의 목록 줄은 `TSubclassOf<UListRow> RowClass`(WBP 기본값 `WBP_ListRow`)로 `CreateWidget<UListRow>(this, RowClass)` → `Setup(번호)` → `OnRowClicked` → `SetRow(글, 고름, 색)`으로 씁니다.
4. 새 창을 등록합니다. 위젯 이름과 토큰, 등록하는 곳과 ZOrder 번호, 단축키로 여는 창에 함께 넣을 것은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#ui)의 규칙을 따릅니다.

## 창 공통 동작

- 창 위치는 창 위젯 클래스 이름을 키로 `UJMUIManager`가 기억하고, 로그인 화면으로 돌아가면 비웁니다.

## 거부 문구

- 아이템 거부 문구는 사용·줍기·버리기면 알림 줄(`ShowRejectNotice`), 그 밖(상점·칸 옮기기·액티브 칸)이면 시스템 메시지로 띄웁니다. 장비 교체와 포털·이동 거부도 알림 줄입니다. 나누는 기준은 [Docs/Design/UI.md](../Design/UI.md#화면-구성)에 있습니다.
- `BUSY`·`TOO_FREQUENT`(`ITEM_RESULT_*`, `EQUIP_RESULT_BUSY`, `QUEST_RESULT_*`, `AUCTION_RESULT_*`)는 띄우지 않습니다.
  - 서버의 DB 줄이 밀려 거부한 `TRY_LATER`(`ITEM_RESULT_*`·`EQUIP_RESULT_*`·`QUEST_RESULT_*`·`AUCTION_RESULT_*`)는 "잠시 후 다시 시도해 주세요."를 띄웁니다. 띄우지 않으면 누른 것이 무시된 것처럼 보입니다.
  - 장착 `EQUIP_RESULT_TOO_FREQUENT`와 거래 `TRADE_RESULT_BUSY`(이미 거래 중 포함)만 "잠시 후 다시 시도해 주세요."를 띄웁니다.

## HUD와 이름표

- 액티브 칸의 쿨타임은 칸이 아니라 스킬·아이템에 딸린 값입니다. 무기를 바꾸거나 칸 내용이 바뀌면 그 칸에 지금 담긴 스킬·아이템의 남은 시간으로 다시 맞춥니다.
- 쿨타임 원형은 머티리얼 없이 8×8 아틀라스(`T_UI_CooldownAtlas`, 64칸 = 남은 비율 1에서 0)를 UV 영역으로 고릅니다. 아틀라스를 만드는 스크립트는 [ExternalAssets.md](../Art/ExternalAssets.md#직접-그린-이미지)에 있습니다.
- 이름표 가림 검사는 0.2초마다 카메라에서 이름표까지 `WorldStatic`만 봅니다(캐릭터·몬스터 몸은 가리지 않음).
  - 몬스터 HP 바도 같은 결과(`IsOccluded`)로 숨습니다.
- 이름 겹침은 화면의 모든 이름표를 함께 봐야 하므로 이름표 컴포넌트가 아니라 `UNameplateOverlapSubsystem`이 매 프레임 정합니다. 몇 프레임에 한 번만 보면 새로 나타난 이름이 잠깐 겹쳐 보입니다.
- 이름표 값이 바뀌는 경로를 추가할 때의 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#ui)에 있습니다.

## 상호작용 안내와 마을 NPC

- 드랍은 캐릭터 목록과 따로 두고, F 키 안내는 거리 안 가장 가까운 드랍이나 NPC에 띄웁니다.
  - 거리는 서버와 같은 수평 거리로 잽니다.
  - 사망 중에는 안내도 요청도 하지 않습니다.
- NPC 안내(상점·경매·퀘스트)는 이용 거리(`EconomyTable.ShopRangeCm`)보다 30cm 안쪽에서 띄웁니다. 경계에서 눌러 서버가 거부하지 않게 하려는 것입니다.
- 마을 NPC는 플레이어 액터 클래스로 만들어([Architecture.md](Architecture.md#캐릭터-액터)) 캐릭터 목록과 따로 둡니다.
  - 통짜 메시와 모듈 외형을 고르는 조건은 [DataTables.md](../Design/DataTables.md#npctable)에 있습니다.
  - 받은 높이에 캡슐 반높이를 더해 세웁니다. 서버는 보통 지면 높이를 보내지만, 바닥을 찾지 못하면 마커 높이를 보냅니다.

## 인벤토리

- 인벤토리 창은 클라이언트 사본(`UJMInventoryManager`)을 그리고 여닫을 때 서버에 묻지 않습니다.
- 인벤토리 캐릭터 그림은 창이 플레이어 액터를 z 600m에 하나 더 만들어 찍습니다(무기는 늘 손에 든 Idle).
  - 이 액터는 서버 오브젝트 목록에 없고, 창이 닫히면 찍지 않으며 위젯이 사라질 때 지웁니다.
- UE enum에서 `Slot`·`Tier`의 `None`은 `UMETA(Hidden)`이지만 CSV 임포트는 됩니다.

## 거래

- 거래 창은 조작을 요청으로만 보내고, 제시·잠금·확정 표시는 `SC_TRADE_STATE`가, 창을 닫는 것은 `SC_TRADE_END`가 와야 바뀝니다.
- 제시는 전체 교체라 응답 전에 연달아 고칠 때는 마지막으로 보낸 제시(`GetEditBase`)를 바탕으로 만들고, 거부가 오면 서버 값으로 돌아갑니다.

서버의 거래 상태와 확정은 [Docs/Server/ItemsTrade.md](../Server/ItemsTrade.md#개인-거래)에 있습니다.

## 상점

- 판매는 인벤토리 우클릭으로 고르기만 하고 상점 창의 [판매]로 확정합니다. 되사기가 없어 잘못 누르는 것을 막으려는 것입니다.
- 상점 창이 닫히면(멀어짐·사망·거래 시작 포함) 함께 연 인벤토리 창도 닫습니다.
- 같은 결과 코드라도 요청마다 뜻이 달라, 상점 요청(`CS_SHOP_OPEN`·`CS_SHOP_BUY`·`CS_SHOP_SELL`)의 `ITEM_RESULT_IN_TRADE`·`ITEM_RESULT_NO_ITEM`은 문구를 따로 둡니다.

## 경매

- `UJMAuctionManager`는 받은 줄을 모두 쌓은 캐시로 쪽을 나누고, 캐시 끝을 넘는 쪽이면 마지막 줄의 커서로 `CS_AUCTION_SEARCH`의 `MORE`를 보냅니다. 커서 방식은 [Docs/Server/Auction.md](../Server/Auction.md#검색)에 있습니다.
- 더 받을 것이 없으면 총 건수를 받은 줄 수로 맞춥니다. 그사이 팔린 물건 때문에 빈 쪽이 생기지 않게 하려는 것입니다.
- 경매 요청 가운데 내 목록 요청(`CS_AUCTION_MY`)만 버리지 않고 간격이 풀릴 때 보냅니다. 버리면 목록이 낡은 채 남기 때문입니다.
  - 그래도 `AUCTION_RESULT_TOO_FREQUENT`가 오면 문구 없이 간격을 다시 걸고, 간격이 풀릴 때 다시 보냅니다.
- 구매 응답으로 그 줄을 고칩니다.
  - 성공과 `AUCTION_RESULT_NOT_ENOUGH_COUNT`는 남은 수량으로 고칩니다.
  - `AUCTION_RESULT_SOLD`·`AUCTION_RESULT_ALREADY_CLOSED`·`AUCTION_RESULT_NO_LISTING`은 끝난 줄로 바꿉니다.
  - 끝난 줄은 지우지 않고 회색 '판매 완료'로 남기며 고를 수 없습니다.
- 경매 목록은 줄을 고르고 아래 버튼으로 확정합니다. 잘못 누르는 것을 막으려는 것입니다.
- 성공은 창 아래 한 줄, 거부·실패는 [거부 문구](#거부-문구) 규칙대로 시스템 메시지로 알립니다.
- 경매 창을 닫았다 다시 열어도 검색어·정렬·캐시를 유지하고, 레벨이 바뀌면 검색어와 캐시를 비웁니다(정렬은 남습니다).
- 창은 사망, 거래 제시 시작, 상점 열림 때 닫힙니다.
  - NPC 모드(경매 관리인 앞에서 연 창)에서는 NPC와 멀어지거나 Room을 옮길 때도 닫힙니다.
  - NPC 모드로 닫히면 함께 연 인벤토리 창도 닫습니다. 거래나 상점이 열려서 닫힐 때는 그 창이 인벤토리를 쓰므로 남깁니다.
- 수령함 알림(`SC_MAIL_NOTICE`)은 HUD 표시로 남고, 수령함 목록이 비어서 오면 내려갑니다.

## 퀘스트

- 수집형 퀘스트의 진행은 서버가 보내지 않으므로(`QuestInfo.progress`가 항상 0) 인벤토리의 해당 아이템 수량으로 그립니다. 완료한 퀘스트는 목표 수량으로 그립니다.
- 퀘스트 사본을 비우는 시점은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#room-이동과-레벨-전환)에 있습니다.

## 로그인과 접속 끊김

- 로그인 성공 응답(`SC_LOGIN`)의 `map_name`으로 `/Game/Maps/<이름>`을 엽니다. 인게임 레벨을 서버가 정하는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다.
  - 이름이 비었거나 그 레벨이 클라이언트에 없으면 기본 맵으로 떨어지지 않게 들어가지 않고 사유를 띄웁니다.
- `SC_KICK`은 도착하지 않을 수 있으므로 클라이언트는 게임 중 연결이 끊기면 그것만으로 로그인 화면으로 돌아갑니다. 서버가 `SC_KICK`을 보내는 경우는 [Docs/Server/Login.md](../Server/Login.md#중복-접속)에 있습니다.
