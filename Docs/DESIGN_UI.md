# DESIGN_UI

## 원칙
- UI는 데이터 기반(`UIStyleTable` 등)으로 구성하되 검은사막/붉은사막 UI를 참고하며 모작하지 않습니다.
- 위젯 관리는 `JMUIManager`(위젯 스택 매니저)를 사용합니다.
- **스타일 토큰**: 글자 크기·간격·색은 `UIStyleTable`의 행 이름이 키인 토큰으로 둡니다 — 숫자 토큰은 `Value` 열(`FontSize_*`·`Pad_Window`·`TitleBarHeight`·`Row_Pad*`), 색 토큰은 `Color` 열(`Text_*`·`Row`·`Row_Selected`). 공통 부품과 C++로 만드는 글자는 토큰만 읽고, 시안을 바꿀 때는 CSV 값만 고칩니다.
- **UI 콘셉트**: 어두운 가죽 + 금 테두리(A안)가 바탕입니다(금 `#c9a35f`, 왼쪽 위·오른쪽 아래 모서리 장식, 제목 18 / 본문 14 / 작은 12, 제목줄 36, 게임 화면 위 글자에 그림자). 밑줄 탭(`WBP_Tab`), 주 버튼 강조(구매·확인), 칸을 덮지 않는 툴팁, 선택 줄 왼쪽 강조선(`WBP_ListRow`)을 씁니다. 경매 분류 왼쪽 세로 목록은 경매 분류 필터가 생길 때 넣습니다. 시안·사양은 `SourceArt/UI/Concept/`(고른 안 `A_refined/tokens.md`).

## 문구 규칙
게임 화면 글자는 아래를 지킵니다.
- 제목·라벨은 이름만(`경매장`). 상태를 가운뎃점으로 이어 붙이지 않고 색(`Text_Warning` 빨강)·꺼진 버튼·안내 줄 한 줄로 보입니다.
- 한 줄에 정보 하나. 값이 여럿이면 줄을 나누고 라벨 왼쪽·값 오른쪽(`구매 금액    30 G`).
- 알림·팝업·채팅·안내 줄은 문장 + 마침표(결과 "~했습니다.", 조작 안내 "~하세요."). 칸 글·버튼은 짧은 명사형, 마침표 없음. 묻는 말은 쓰지 않습니다.
- 쓰지 않는 것: 괄호 설명, 엠대시, `×`·`x` 수량, 콜론 나열(`사용법:`·`목표:`), 대괄호 머리(`[파티장]`), 말줄임표. 수량 `3개`, 금액 `1,234 G`(문장 안에서는 `골드`). 상호작용 키 `[F]`와 정렬 `▲▼`는 씁니다.
- 개발 용어(서버 오류·요청·인스턴스·방·클라이언트)는 보이지 않습니다. 플레이어가 고칠 수 없는 실패는 "잠시 후 다시 시도해 주세요."
- 창 아래 상주 도움말은 두지 않습니다. 조작 안내는 필요한 순간에만 한 줄(빈 칸·판매 직전 등).
- 용어집: 아이템(물건·물품 아님), 거래·올리기(제시·교환 아님), 수령함·수령품·받기(우편·수령 아님), 신발, 방패, 아이디, 던전(인스턴스 아님), 쓰러진 상태(사망 중 아님), 인벤토리 공간이 부족합니다, 골드 보유 한도를 넘습니다, 잠시 후, `Lv.12`.
- 숫자·디버그 출력은 예외입니다.

## 화면 구성
- HUD: HP 바·수치, 내 이름·레벨, EXP 바, 액티브 칸 5개(숫자키 1~5 — 칸마다 빈 칸/스킬/아이템), 쿨타임, 메뉴 버튼 줄. 골드는 인벤토리에서 표시.
- 창: 인벤토리/장비창, 상점, 거래, 경매, 퀘스트, 파티, 시스템 메뉴(설정·로그인 화면으로·게임 종료).
- 머리 위: 몬스터 HP 바와 이름표, 다른 플레이어·마을 NPC 이름표.
- **창 틀**: 모든 창은 공통 창 틀 `WBP_Window`(제목줄·닫기 X·제목줄 끌기)를 하나 넣고 내용을 그 내용 칸에 둡니다. 끌어 옮긴 위치는 접속 중에만 기억합니다(화면 밖으로 못 나감, 로그인 화면 복귀 때 기본 자리).
  - 예외: 거래 창은 X를 숨깁니다(끝내는 길은 창 안의 취소·거절). 시스템 메시지·부활 창은 제목·X가 확인 버튼과 겹쳐 틀을 쓰지 않고 버튼만 주 버튼입니다.
- **이름표**: 다른 플레이어는 `Lv.N 이름`(파티원은 `Name_Party` 색), 몬스터는 HP 바 위에 레벨·이름, 마을 NPC는 표식 + 이름 두 줄. 내 캐릭터에는 붙이지 않습니다. 벽·건물 뒤면 이름표와 몬스터 HP 바를 모두 숨깁니다.

## 새 창 만드는 절차
1. C++ 창 클래스(부모 `UJMUserWidget`)에 `UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWindowFrame> Frame`, `NativeConstruct`에서 `Frame->OnCloseClicked.AddUObject(this, 닫기 함수)`(닫는 길은 창마다 — 매니저 `Close` 또는 `UJMUIManager::SetWidgetVisible(이름, false)`), `NativeDestruct`에서 `Remove`. 제목이 상태에 따라 바뀌면 `Frame->SetTitle`.
2. WBP: 루트(화면 전체, 투명 Border·`SelfHitTestInvisible`) 아래에 `WBP_Window`를 이름 `Frame`으로 넣고 `Title`을 적은 뒤, 내용 칸 `Content`에 세로 상자를 넣어 내용을 둡니다(`UMGToolSet` `SetNamedSlotContent` → `MoveWidget`). 창 안에 따로 `Panel`·`TxtTitle`·닫기 버튼을 두지 않습니다.
3. 목록 줄은 `TSubclassOf<UListRow> RowClass`(WBP 기본값 `WBP_ListRow`) + `CreateWidget<UListRow>(this, RowClass)` → `Setup(번호)` → `OnRowClicked` → `SetRow(글, 고름, 색)`. 글자 크기·색은 토큰만 씁니다(`EditAnywhere` 크기 속성을 만들지 않음).
4. `AIngameGameModeBase`에서 `RegisterWidget`(ZOrder는 다른 창과 겹치지 않게). 단축키로 여는 창이면 HUD 메뉴 버튼과 `AJMMyPlayer::Toggle*Window`도 함께 넣습니다.
5. 아이템 칸을 쓰는 창은 칸을 `CreateWidget(this, …)`로 만듭니다(그래야 툴팁이 창의 `Frame`을 찾아 그 밖에 뜸).

## 구현 메모 (규칙·함정)
- **프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다**(`NativeOnInitialized`에서 트리의 글자에 `UIStyleTable` 글꼴을 입힘 — 크기·굵기는 WBP 값 유지, 이름이 `TxtTitle`로 시작하면 제목 글꼴). C++로 글자(`UTextBlock` 등)를 새로 만들면 `JMUIStyle::ApplyFont(this, Info, JMUIStyle::Body)`를 부릅니다. 위젯 컴포넌트로 만든 위젯은 `NativeOnInitialized`가 불리지 않으므로 직접 부릅니다. 확인 도구는 [CLIENT_INTERNALS.md](CLIENT_INTERNALS.md).
- **WBP 이름 규칙**: 창 바탕 Border는 정확히 `Panel`, 칸 바탕은 정확히 `SlotBg`, 버튼은 `Btn`으로 시작해야 공용 브러시가 입혀집니다(버튼 글자색도 `ButtonText`로 덮음). 이름이 `BtnPrimary`로 시작하는 버튼은 주 버튼으로 입혀집니다(창 코드가 `ApplyButtonStyle(…, true)`로 정할 수도 있음). `WBP_ListRow`의 `RowButton`은 공용 버튼 틀 대신 줄 바탕색을 쓰려고 일부러 `Btn`으로 시작하지 않습니다.
- **토큰 추가**: CSV 행 + `JMUIStyle::Token` 상수 + 읽는 코드를 함께 넣습니다. 쓰지 않는 토큰 행은 두지 않습니다. CSV를 고치면 `reimport_csv`(`DT_UIStyleTable`) — 이미 만들어진 위젯은 다음 생성(레벨 전환·재로그인) 때 반영됩니다.
- 창 위치 기억은 `UJMUIManager::SetWindowOffset`(키 = 창 위젯 클래스 이름)이고 `ReturnToLogin`이 비웁니다. 확인 도구 `world_step` `ui_frame`에서 크기 값은 Python 바인딩에서 0으로 나옵니다.
- **하드웨어 커서**: `Content/Slate/Cursors/*.png` + `DefaultEngine.ini` `HardwareCursors`(Default = 기본, Hand = 클릭 가능한 대상 위, GrabHand = 대화 가능한 NPC 위). 그림은 `SourceArt/Cursors/draw_cursors.py`로 다시 만들고, 설정은 에디터 재시작 때 읽습니다.
- 창 틀 그림은 `SourceArt/UI/draw_ui_frame.py`(PIL)가 만들고 `world_step` `ui_import_texture`로 `/Game/UI/Frame/`에 넣습니다. `UIStyleTable` 브러시 행은 MarginPx > 0이면 9분할입니다.
- 글자 그림자: 창 글자는 약하게, `UseStrongShadow()`가 true인 HUD·채팅·스킬 칸은 진하게. WBP에서 그림자를 준 글자는 덮지 않습니다.
- **창 열림 페이드**(`PlayOpenFade`, 0.1초)는 `NativeTick`이 투명도를 올리므로 **틱이 꺼진 창(`Never`)에는 부르지 않습니다**(0에 남음).
- HP 지연 바(`FBarTrail`): 줄면 0.4초 뒤 초당 0.8씩 따라가고 늘면 바로 맞춥니다. 내 HP와 몬스터 HP가 같이 씁니다.
- 쿨타임 원형은 머티리얼 없이 8×8 아틀라스(`T_UI_CooldownAtlas`, 64칸 = 남은 비율 1 → 0)를 UV 영역으로 고릅니다.
- 아이템 툴팁 자리 = 창 틀 오른쪽 바깥 → 넘치면 왼쪽 바깥 → 화면 안. 커서가 떠나거나 칸이 숨으면 툴팁이 스스로 내려갑니다. 상점 칸은 수량 대신 구매가를 보입니다.
- 시스템 메뉴는 Esc·커서 사라짐에 닫습니다. "로그인 화면으로"는 확인 창 없이 돌아갑니다.
- 로그인 화면: 로그인 창 / 가입 창(체형 선택 포함) 두 모드, 입력칸 Enter = 그 창의 확정, 서버 상태 표시와 다시 연결 버튼. 가입에 성공하면 로그인 창으로 돌아가 아이디를 채웁니다.
- 인벤토리 캐릭터 그림: 창이 `BP_Player`를 z 600m에 하나 더 만들어 찍습니다(무기는 늘 손에 든 Idle). 서버 오브젝트 목록에 없고, 창이 닫히면 찍지 않으며 위젯이 사라질 때 지웁니다.
- **이름표**(`UNameplateComponent`, 화면 공간 위젯 컴포넌트): 숨긴 채 시작한 화면 공간 위젯 컴포넌트는 화면 층에 붙지 않으므로 컴포넌트는 켜 두고 위젯 표시만 바꿉니다. 가림 검사는 0.2초마다 카메라 → 이름표를 WorldStatic만으로 하고, 몬스터 HP 바도 이 결과(`IsOccluded`)로 숨습니다. 다른 플레이어 이름표는 스폰·레벨업·파티 변경 때 다시 칠합니다.
