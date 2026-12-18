# DESIGN_UI

## 확정 사항
- UI는 데이터 기반(UITable 등)으로 구성하되 검은사막/붉은사막 UI를 참고하며 모작하지 않습니다.
- 위젯 관리는 기존 `JMUIManager`(위젯 스택 매니저)를 사용합니다.
- 스타일 토큰(UI9, D-366): 글자 크기·간격·색은 `UIStyleTable`의 행 이름이 키인 토큰으로 둡니다 — 숫자 토큰은 `Value` 열(`FontSize_*`·`Pad_Window`·`TitleBarHeight`·`Row_Pad*`), 색 토큰은 `Color` 열(`Text_*`·`Row`·`Row_Selected`). 공통 부품과 C++로 만드는 글자는 토큰만 읽고, 시안을 바꿀 때는 CSV 값만 고칩니다.
- UI 콘셉트(UI10, D-368): 지금 틀(어두운 가죽 + 금 테두리)을 다듬은 A안이 바탕입니다(금 `#c9a35f`, 왼쪽 위·오른쪽 아래 모서리 장식, 제목 18 / 본문 14 / 작은 12, 제목줄 36, 게임 화면 위 글자에 그림자). 전 창 적용(UI11)에서 섞어 넣을 것: 밑줄 탭(`WBP_Tab`), 주 버튼 강조(구매·확인), 칸을 덮지 않는 툴팁(`WBP_Tooltip`을 가방 밖에), 경매 분류 왼쪽 세로 목록(경매 분류 필터가 생길 때까지 보류 — UI11), 선택 줄 왼쪽 강조선(`WBP_ListRow`). 시안·사양은 `SourceArt/UI/Concept/`(고른 안 `A_refined/tokens.md`), 결과 시트 `Docs/QA/2026-12-16-ui-concept/`.
- 문구 규칙(UI11 U6, D-370): 게임 화면 글자는 아래를 지킵니다. 전후 대조는 `Docs/QA/2026-12-16-ui11-text/`.
  - 제목·라벨은 이름만(`경매장`). 상태를 가운뎃점으로 이어 붙이지 않고 색(`Text_Warning` 빨강)·꺼진 버튼·안내 줄 한 줄로 보입니다.
  - 한 줄에 정보 하나. 값이 여럿이면 줄을 나누고 라벨 왼쪽·값 오른쪽(`구매 금액    30 G`).
  - 알림·팝업·채팅·안내 줄은 문장 + 마침표(결과 "~했습니다.", 조작 안내 "~하세요."). 칸 글·버튼은 짧은 명사형, 마침표 없음. 묻는 말은 쓰지 않습니다.
  - 쓰지 않는 것: 괄호 설명, 엠대시, `×`·`x` 수량, 콜론 나열(`사용법:`·`목표:`), 대괄호 머리(`[파티장]`), 말줄임표. 수량 `3개`, 금액 `1,234 G`(문장 안에서는 `골드`). 상호작용 키 `[F]`와 정렬 `▲▼`는 씁니다.
  - 개발 용어(서버 오류·요청·인스턴스·방·클라이언트)는 보이지 않습니다. 플레이어가 고칠 수 없는 실패는 "잠시 후 다시 시도해 주세요."
  - 창 아래 상주 도움말은 두지 않습니다. 조작 안내는 필요한 순간에만 한 줄(빈 칸·판매 직전 등).
  - 용어집: 아이템(물건·물품 아님), 거래·올리기(제시·교환 아님), 수령함·수령품·받기(우편·수령 아님), 신발, 방패, 아이디, 던전(인스턴스 아님), 쓰러진 상태(사망 중 아님), 인벤토리 공간이 부족합니다, 골드 보유 한도를 넘습니다, 잠시 후, `Lv.12`.
- 창 틀(UI9, D-366): 모든 창은 공통 창 틀 `WBP_Window`(제목줄·닫기 X·제목줄 끌기)를 하나 넣고 내용을 그 내용 칸에 둡니다. 끌어 옮긴 위치는 접속 중에만 기억합니다(화면 밖으로 못 나감, 로그인 화면 복귀 때 기본 자리).

## 대상
- HUD: HP 바·수치, 내 이름·레벨, EXP 바, 액티브 칸 5개(숫자키 1~5 — 칸마다 빈 칸/스킬/아이템, 지금은 칸 N = 현재 무기의 스킬 슬롯 N), 쿨타임. 골드는 인벤토리에서 표시(D-148)
- 인벤토리/장비창, 몬스터 체력바 (기존 `HpBarWidget` 확장)

## 미정
- 없음 (UITable 컬럼·데이터화 범위는 UI9에서 스타일 토큰으로 정함, D-366)

## 구현 메모

### 공용 스타일·하드웨어 커서·창 틀 (UI1~UI3)
- 공용 UI 스타일(UI1, D-270): **프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다**(`NativeOnInitialized`에서 트리의 글자에 `UIStyleTable` 글꼴을 입힘 — 크기·굵기는 WBP 값 유지, 이름이 `TxtTitle`로 시작하면 제목 글꼴). C++로 글자(`UTextBlock` 등)를 새로 만들면 `JMUIStyle::ApplyFont(this, Info, JMUIStyle::Body)`를 부릅니다(위젯 컴포넌트로 만든 이름표는 `NativeOnInitialized`가 불리지 않으므로 직접). 확인 도구는 [CLIENT_INTERNALS.md](CLIENT_INTERNALS.md) §5. 커서(UI2)는 하드웨어 커서 — `Content/Slate/Cursors/*.png` + `DefaultEngine.ini` `HardwareCursors`(Default = 기본, Hand = 클릭 가능한 대상 위, **GrabHand = 대화 가능한 NPC 위**), 그림은 `SourceArt/Cursors/draw_cursors.py`로 다시 만들고 설정은 에디터 재시작 때 읽음. 창 틀(UI3, D-271)도 같은 방식 — **WBP의 창 바탕 Border 이름은 정확히 `Panel`, 칸 바탕은 정확히 `SlotBg`, 버튼은 `Btn`으로 시작하는 이름**이어야 공용 브러시가 입혀짐(버튼 글자색도 `ButtonText`로 덮음).

### 인벤토리 캐릭터 그림 (UI5)
- 인벤토리 캐릭터 그림(UI5, D-272)은 `UInventoryWidget`이 `BP_Player`를 z 600m에 하나 더 만들어 찍음(무기는 `AJMPlayer::SetAlwaysDrawn`으로 늘 손에 든 Idle) — 서버 오브젝트 목록에 없고 창이 닫히면(접힘) 찍지 않으며 위젯이 사라질 때 지움, 카메라·조명은 `Preview*` 속성.

### 로그인 화면 (UI7)
- 로그인 화면(UI7, D-275): `ULoginWidget`/`WBP_Login` — `SwitchMode` 0 = 로그인 창(`EditAccountId`·`EditAccountPassword`·`BtnLogin`·`BtnGoSignUp`), 1 = 가입 창(`EditSignUpId`·`EditSignUpPassword`·`EditSignUpPasswordConfirm`·`BtnBodyMale`/`BtnBodyFemale`·`BtnSignUp`·`BtnBack`), 입력칸 Enter = 그 창의 확정, 서버 상태 `ImgServerDot`·`TxtServerStatus`·`BtnReconnect`, 배경 `ImgBackground`(`T_LoginBackground`, 천천히 확대)·`ImgVignette`. 가입 결과는 `Handle_SC_SIGNUP` → `OnSignUpResult`(성공이면 로그인 창 + 아이디 채움).

### HUD 메뉴 버튼 줄 (UI8)
- HUD 메뉴 버튼 줄(UI8, D-277): `WBP_CombatHud`의 `MenuBar`의 `BtnMenuInventory`·`Quest`·`Party`·`Auction`은 단축키와 같은 `AJMMyPlayer::Toggle*Window`를 부르고, `BtnMenuSystem`은 HUD 안의 `SystemMenu`를 직접 열고 닫습니다 — **단축키로 여는 창을 추가하면 버튼과 `Toggle*Window`도 함께 넣습니다.** `SystemMenu`(설정·로그인 화면으로·게임 종료)는 `UCombatHudWidget::CloseSystemMenu`로 닫히며 Esc·커서 사라짐에 닫습니다. "로그인 화면으로"는 `ReturnToLogin(빈 글)` — 빈 글이면 확인 창을 띄우지 않습니다.

### 공통 부품·스타일 토큰·새 창 만드는 절차 (UI9)
- 부품(`Source/JM/UI/`, 부모 `UJMUserWidget`, WBP는 `Content/_Core/UI/Common/`): `UWindowFrame`/`WBP_Window`(`Panel` > `TitleBar`(SizeBox, 높이 `TitleBarHeight`) > `TxtTitle`·`BtnClose` + 내용 칸 NamedSlot `Content`), `UListRow`/`WBP_ListRow`(`RowButton` > `TxtLabel` — 버튼 이름이 `Btn`으로 시작하지 않는 것은 공용 버튼 틀 대신 줄 바탕색 `Row`·`Row_Selected`를 쓰기 위해서, `SetClickable(false)`면 바탕 없이 글자만), `UTooltipBox`/`WBP_Tooltip`(`TxtTitle`·`TxtBody`·`TxtSub`, 빈 줄은 숨김), `UTabButton`/`WBP_Tab`(고른 탭 글자 `Text_Highlight`). 툴팁·탭은 UI11에서 경매 탭·아이템 툴팁에 씁니다.
- 토큰 읽기: `JMUIStyle::Value(this, 키, 기본값)`·`JMUIStyle::Color(this, 키, 기본값)`·`JMUIStyle::ApplyTextStyle(this, 글꼴정보, 글꼴키, 크기키)`, 키 상수는 `JMUIStyle::Token::*`. 토큰을 더하면 CSV 행 + `Token` 상수 + 읽는 코드를 함께 넣습니다(쓰지 않는 토큰 행은 두지 않음). CSV를 고치면 `reimport_csv`(`DT_UIStyleTable`) — 이미 만들어진 위젯은 다음 생성(레벨 전환·재로그인) 때 반영됩니다.
- 끌기: 제목줄 왼쪽 버튼으로 끌면 틀이 `RenderTranslation`으로 움직이고 창 위젯(화면 전체) 안으로 고정됩니다. 위치는 `UJMUIManager::SetWindowOffset`(키 = 창 위젯 클래스 이름)에 저장하고 틀의 `NativeConstruct`가 복원하며 `UJMNetworkManager::ReturnToLogin`이 `ClearWindowOffsets`로 비웁니다. 확인 도구 `world_step` `ui_frame`(`{"world", "owner": "WBP_Quest", "move": [dx, dy], "close": true}` — 틀의 `MoveBy`·`CloseByButton`을 부르고 옮긴 거리를 돌려줌, 크기 값은 Python 바인딩에서 0으로 나옴).
- **새 창 만드는 절차**: ① C++ 창 클래스(부모 `UJMUserWidget`)에 `UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWindowFrame> Frame`, `NativeConstruct`에서 `Frame->OnCloseClicked.AddUObject(this, 닫기 함수)`(닫는 길은 창마다 — 매니저 `Close` 또는 `UJMUIManager::SetWidgetVisible(이름, false)`), `NativeDestruct`에서 `Remove`. 제목이 상태에 따라 바뀌면 `Frame->SetTitle`. ② WBP: 루트(화면 전체, 투명 Border·`SelfHitTestInvisible`) 아래에 `WBP_Window`를 이름 `Frame`으로 넣고 `Title`을 적은 뒤, 내용 칸 `Content`에 세로 상자를 넣어 내용을 둡니다(`UMGToolSet` `SetNamedSlotContent` → `MoveWidget`). 창 안에 따로 `Panel`·`TxtTitle`·닫기 버튼을 두지 않습니다. ③ 목록 줄은 `TSubclassOf<UListRow> RowClass`(WBP 기본값 `WBP_ListRow`) + `CreateWidget<UListRow>(this, RowClass)` → `Setup(번호)` → `OnRowClicked` → `SetRow(글, 고름, 색)`. 글자 크기·색은 토큰만 씁니다(`EditAnywhere` 크기 속성을 만들지 않음). ④ `AIngameGameModeBase`에서 `RegisterWidget`(ZOrder는 다른 창과 겹치지 않게), 단축키 창이면 HUD 메뉴 버튼·`AJMMyPlayer::Toggle*Window`(UI8). 시범 적용 = 퀘스트·파티 창, 나머지 창은 UI11.

### 전 창 품질 올리기 (UI11)
- 그림은 `SourceArt/UI/draw_ui_frame.py`(PIL)가 만들고 `world_step` `ui_import_texture`로 `/Game/UI/Frame/`에 넣습니다. UI11에서 더한 브러시 행(`UIStyleTable`, MarginPx > 0이면 9분할): `ButtonPressed`·`ButtonDisabled`·`ButtonPrimary`·`ButtonPrimaryHover`·`TabSelected`·`TabHover`·`SlotHover`(8), `RowSelectedBrush`(4), `BarFrame`(6), `BarFill`(4 — 테두리 2px 투명, 틀이 보이게), `KeyCap`(7), `FadePanel`·`CooldownAtlas`(0 = 그림 한 장). 토큰: `Text_Shadow`·`Text_ShadowStrong`·`ShadowOffset`·`ButtonPrimaryText`·`Bar_Trail`·`FontSize_Chat`·`Chat_Normal`·`Chat_System`.
- `JMUIStyle`(UI11에서 더함): `ApplyShadow`(창 글자는 약하게, `UseStrongShadow()`가 true인 HUD·채팅·스킬 칸은 진하게 — `ApplyTree`가 모든 TextBlock에 먼저 입힘, WBP에서 그림자를 준 글자는 둠), `ApplyButtonStyle(버튼, bPrimary)`(4상태, 누름은 보통 여백에서 위 1px — 두 번 불러도 같음, 주 버튼의 누름·비활성은 금 판을 흐리게), `ApplyRowStyle`(목록 줄 — `UListRow`·경매 줄·플레이어 메뉴), `ApplyTabStyle`(밑줄 탭 — `UTabButton`·경매 탭), `StyleBar`, `WrapInBorder`·`ReplaceInParent`(실행 중 위젯을 받침으로 감싸기 — 캔버스·오버레이·세로/가로 상자 칸 배치를 옮김, WBP를 고치지 않고 받침을 붙일 때). **이름이 `BtnPrimary`로 시작하는 버튼은 주 버튼**으로 입혀지고, 창 코드가 `ApplyButtonStyle(…, true)`로 정할 수도 있습니다(상점 사기·팔기, 거래 확정·수락, 경매 구매·등록·수령, 시스템 메시지·부활).
- 창 열림 페이드: `UJMUIManager::SetWidgetVisible`·`ToggleWidget`이 창을 켤 때 `UJMUserWidget::PlayOpenFade`(0.1초, `NativeTick`이 RenderOpacity를 올림) — **틱이 꺼진 창(`Never`)에는 부르지 않습니다**(0에 남음).
- HP 지연 바 `FBarTrail`(`UI/BarTrail.h`): `Attach(위젯, 본 바)`가 같은 부모에 뒤 바를 만들고, `SetPercent`는 줄면 0.4초 뒤 초당 0.8씩 따라가고 늘면 바로 맞춥니다. 내 HP(`CombatHudWidget`)와 몬스터 HP(`UHpBarWidget` — 위젯 컴포넌트라 `Initialize`에서 뿌리 바를 오버레이로 감싸 붙임)가 같이 씁니다.
- 쿨타임 원형: 머티리얼 없이 8×8 아틀라스(`T_UI_CooldownAtlas`, 64칸 = 남은 비율 1 → 0)를 `FSlateBrush::SetUVRegion`으로 고릅니다(`USkillSlotWidget::SetCooldownRatio`).
- 아이템 툴팁: `UItemSlotWidget`(WBP 기본값 `TooltipClass` = `WBP_Tooltip`)이 호버 때 `UTooltipBox::SetItem(행, 수량, 구매가)` → `ShowBeside(칸, 창의 Frame)`로 뷰포트(ZOrder 190)에 띄웁니다. 자리 = 창 틀 오른쪽 바깥 → 넘치면 왼쪽 바깥 → 화면 안. 커서가 떠나거나 칸이 숨으면 툴팁 틱이 스스로 내립니다. 상점 칸은 `SetTooltipBuyPrice`로 수량 대신 구매가를 보입니다. **아이템 칸을 쓰는 새 창은 칸을 `CreateWidget(this, …)`로 만들어야** 창의 `Frame`을 찾아 그 밖에 띄웁니다.
- 창 틀 적용(UI11): 인벤토리·상점·거래·경매가 `WBP_Window`를 씁니다(옛 `Panel`·`TxtTitle`·닫기 버튼 제거, 원본은 `UEClient/JM/Saved/Backup/UI11/`). 거래 창은 X를 숨깁니다(`UWindowFrame::SetCloseVisible(false)` — 끝내는 길은 창 안의 취소·거절). 시스템 메시지·부활은 제목·X가 확인 버튼과 겹쳐 틀을 쓰지 않고 버튼만 주 버튼입니다. 경매 탭은 켜 둔 채 같은 탭을 다시 누르면 무시합니다. 경매 분류 목록은 필터 기능이 없어 넣지 않았습니다.

### 머리 위 이름표 (UI12)
- `UNameplateComponent`(`UI/NameplateComponent.h`, 화면 공간 위젯 컴포넌트)가 `UNameplateWidget`을 붙입니다. 숨긴 채 시작한 화면 공간 위젯 컴포넌트는 화면 층에 붙지 않아 컴포넌트는 켜 두고 위젯 표시만 바꿉니다. 보임 = `SetWanted` && 가리지 않음(0.2초마다 카메라 → 이름표를 WorldStatic만으로 검사 — 벽·건물 뒤면 NPC·플레이어·몬스터 모두 숨김, D-380).
- 마을 NPC: 두 줄(표식 + 이름, `Setup`). 다른 플레이어: `UJMObjectManager::AttachNameplate`가 캡슐 꼭대기 +5cm에 붙이고 `RefreshPlayerNameplate`가 `Lv.N 이름`·색(`Name_Player`, 파티원 `Name_Party`)을 칠합니다 — 스폰·`HandleLevelUp`·파티 변경(`UJMPartyManager`가 `RefreshPlayerNameplates` 호출) 때. 내 캐릭터에는 붙이지 않습니다.
- 몬스터: `ANpcCharacter`의 기본 부품으로 HP 바에 붙고 피벗 y 1.6으로 HP 바 위에 놓입니다. 글(`MonsterTable` `Level`·`DisplayName`, 색 `Name_Monster`)은 위젯이 생긴 뒤 한 번 넣고, 표시는 `ApplyHpBarVisibility`가 HP 바와 같이 맞춥니다(D-379). HP 바도 이 이름표의 가림 결과(`IsOccluded`)로 벽 뒤에서 숨습니다(D-381).
