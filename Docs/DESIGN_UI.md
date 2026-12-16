# DESIGN_UI

## 확정 사항
- UI는 데이터 기반(UITable 등)으로 구성하되 검은사막/붉은사막 UI를 참고하며 모작하지 않습니다.
- 위젯 관리는 기존 `JMUIManager`(위젯 스택 매니저)를 사용합니다.
- 스타일 토큰(UI9, D-366): 글자 크기·간격·색은 `UIStyleTable`의 행 이름이 키인 토큰으로 둡니다 — 숫자 토큰은 `Value` 열(`FontSize_*`·`Pad_Window`·`TitleBarHeight`·`Row_Pad*`), 색 토큰은 `Color` 열(`Text_*`·`Row`·`Row_Selected`). 공통 부품과 C++로 만드는 글자는 토큰만 읽고, 시안을 바꿀 때는 CSV 값만 고칩니다.
- UI 콘셉트(UI10, D-368): 지금 틀(어두운 가죽 + 금 테두리)을 다듬은 A안이 바탕입니다(금 `#c9a35f`, 왼쪽 위·오른쪽 아래 모서리 장식, 제목 18 / 본문 14 / 작은 12, 제목줄 36, 게임 화면 위 글자에 그림자). 전 창 적용(UI11)에서 섞어 넣을 것: 밑줄 탭(`WBP_Tab`), 주 버튼 강조(구매·확인), 칸을 덮지 않는 툴팁(`WBP_Tooltip`을 가방 밖에), 경매 분류 왼쪽 세로 목록, 선택 줄 왼쪽 강조선(`WBP_ListRow`). 시안·사양은 `SourceArt/UI/Concept/`(고른 안 `A_refined/tokens.md`), 결과 시트 `Docs/QA/2026-12-16-ui-concept/`.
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

