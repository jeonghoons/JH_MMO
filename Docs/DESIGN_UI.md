# DESIGN_UI

## 확정 사항
- UI는 데이터 기반(UITable 등)으로 구성하되 검은사막/붉은사막 UI를 참고하며 모작하지 않습니다.
- 위젯 관리는 기존 `JMUIManager`(위젯 스택 매니저)를 사용합니다.

## 대상
- HUD: HP 바·수치, 내 이름·레벨, EXP 바, 액티브 칸 5개(숫자키 1~5 — 칸마다 빈 칸/스킬/아이템, 지금은 칸 N = 현재 무기의 스킬 슬롯 N), 쿨타임. 골드는 인벤토리에서 표시(D-148)
- 인벤토리/장비창, 몬스터 체력바 (기존 `HpBarWidget` 확장)

## 미정
- UITable 컬럼과 데이터화 범위
- 마우스 커서 모드 전환 키 ([DESIGN_CONTROL_CAMERA.md](DESIGN_CONTROL_CAMERA.md))

## 구현 메모

### 공용 스타일·하드웨어 커서·창 틀 (UI1~UI3)
- 공용 UI 스타일(UI1, D-270): **프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다**(`NativeOnInitialized`에서 트리의 글자에 `UIStyleTable` 글꼴을 입힘 — 크기·굵기는 WBP 값 유지, 이름이 `TxtTitle`로 시작하면 제목 글꼴). C++로 글자(`UTextBlock` 등)를 새로 만들면 `JMUIStyle::ApplyFont(this, Info, JMUIStyle::Body)`를 부릅니다(위젯 컴포넌트로 만든 이름표는 `NativeOnInitialized`가 불리지 않으므로 직접). 확인 도구는 [CLIENT_INTERNALS.md](CLIENT_INTERNALS.md) §5. 커서(UI2)는 하드웨어 커서 — `Content/Slate/Cursors/*.png` + `DefaultEngine.ini` `HardwareCursors`(Default = 기본, Hand = 클릭 가능한 대상 위, **GrabHand = 대화 가능한 NPC 위**), 그림은 `SourceArt/Cursors/draw_cursors.py`로 다시 만들고 설정은 에디터 재시작 때 읽음. 창 틀(UI3, D-271)도 같은 방식 — **WBP의 창 바탕 Border는 `Panel`, 칸 바탕은 `SlotBg`, 버튼은 `Btn`으로 시작하는 이름**이어야 공용 브러시가 입혀짐(버튼 글자색도 `ButtonText`로 덮음).

### 인벤토리 캐릭터 그림 (UI5)
- 인벤토리 캐릭터 그림(UI5, D-272)은 `UInventoryWidget`이 `BP_Player`를 z 600m에 하나 더 만들어 찍음(무기는 `AJMPlayer::SetAlwaysDrawn`으로 늘 손에 든 Idle) — 서버 오브젝트 목록에 없고 창이 닫히면(접힘) 찍지 않으며 위젯이 사라질 때 지움, 카메라·조명은 `Preview*` 속성.

### 로그인 화면 (UI7)
- 로그인 화면(UI7, D-275): `ULoginWidget`/`WBP_Login` — `SwitchMode` 0 = 로그인 창(`EditAccountId`·`EditAccountPassword`·`BtnLogin`·`BtnGoSignUp`), 1 = 가입 창(`EditSignUpId`·`EditSignUpPassword`·`EditSignUpPasswordConfirm`·`BtnBodyMale`/`BtnBodyFemale`·`BtnSignUp`·`BtnBack`), 입력칸 Enter = 그 창의 확정, 서버 상태 `ImgServerDot`·`TxtServerStatus`·`BtnReconnect`, 배경 `ImgBackground`(`T_LoginBackground`, 천천히 확대)·`ImgVignette`. 가입 결과는 `Handle_SC_SIGNUP` → `OnSignUpResult`(성공이면 로그인 창 + 아이디 채움).

### HUD 메뉴 버튼 줄 (UI8)
- HUD 메뉴 버튼 줄(UI8, D-277): `WBP_CombatHud`의 `MenuBar`(`BtnMenuInventory`·`Quest`·`Party`·`Auction`·`System`)는 단축키와 같은 `AJMMyPlayer::Toggle*Window`를 부릅니다 — **단축키로 여는 창을 추가하면 버튼과 `Toggle*Window`도 함께 넣습니다.** `SystemMenu`(설정·로그인 화면으로·게임 종료)는 `UCombatHudWidget::CloseSystemMenu`로 닫히며 Esc·커서 사라짐에 닫습니다. "로그인 화면으로"는 `ReturnToLogin(빈 글)` — 빈 글이면 확인 창을 띄우지 않습니다.
