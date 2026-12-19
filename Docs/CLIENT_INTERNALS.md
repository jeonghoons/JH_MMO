# CLIENT_INTERNALS

UE 클라이언트(`UEClient/JM/Source/JM/`) 공통 기반의 배경과, 코드만 봐서는 알기 어려운 약속입니다. 작업 때 지킬 규칙·함정은 [UEClient/JM/CLAUDE.md](../UEClient/JM/CLAUDE.md)에 한 번만 적고, 기능별 설계는 각 `DESIGN_*.md`에 있습니다.

## 1. 매니저와 내 캐릭터 부품

- `Managers/`: 서버 사본을 든 GameInstanceSubsystem(`JMDataManager`·`JMObjectManager`·`JMInventoryManager`·`JMTradeManager`·`JMShopManager`·`JMAuctionManager`·`JMPartyManager`·`JMQuestManager`)과 전투 연출 `JMFxManager`. FxManager는 스킬·피격 이펙트, 투사체 연출, 공격자별 마지막 스킬·맞으면 멈출 투사체를 기록하고, 오브젝트는 `UJMObjectManager::FindObject`로 읽기만 합니다. `Game/`은 게임 모드·GameInstance·드랍·투사체 액터입니다.
- 내 캐릭터 부품: `UMyMoveSyncComponent`(이동 송신·보정 순번·레벨 전환 잠금), `UMyCastComponent`(시전 선반영·롤백·조준·쿨타임·이동 잠금·범위 표시), `UMyInteractionComponent`(F 안내·NPC·포털·줍기·커서 피킹·플레이어 메뉴·자동 걷기).
- **Tick 순서**: 부품 Tick은 꺼져 있고 `AJMMyPlayer::Tick`이 상호작용 → 조준 → (사망·전환이면 멈춤) → 자동 공격 → 이동 송신 순서로 부릅니다.
- HUD 갱신 델리게이트 예: `UJMObjectManager`의 `OnMyStatsChanged`·`OnMyQuickSlotsChanged`·`OnMyCooldown`·`OnDungeonStateChanged`·`OnInteractPromptChanged`, 채팅은 `UJMUIManager::AddChatLine`(`OnChatLine`). `GetWidget`으로 찾는 1:1 창은 가입 결과·부활 창·플레이어 메뉴입니다.
- 창 열기: 인벤토리·파티는 `ToggleWidget`, 경매·퀘스트는 그 매니저의 `Open`·`Close`.

## 2. 서버 접속·송신 워커

- 주소·포트·타임아웃은 `Config/DefaultGame.ini` `[/Script/JM.JMNetworkManager]`의 `ServerHost`·`ServerPort`·`ConnectTimeoutSec`이고, 명령줄 `-ServerHost=`·`-ServerPort=`가 우선합니다(다른 PC 서버에 붙을 때).
- 접속은 백그라운드 스레드가 하고 결과만 게임 스레드로 넘깁니다(실패 이유는 로그 `Connect host:port -> refused|timeout|bad address|cancelled`). 시험용 자동 로그인은 연결된 순간 실행됩니다.
- 하트비트(`CS_PING`)를 송신 워커가 보내는 이유: 게임 스레드가 맵 로딩으로 멈춰도 서버의 유휴 타임아웃에 걸리지 않게 하려는 것입니다. 받은 패킷은 게임 스레드(`UJMNetworkManager::Tick`)에서 처리합니다.

## 3. 개발용 콘솔 명령·변수

`UJMCheatManager`(엔진이 출시 빌드에서는 CheatManager를 만들지 않음)의 명령입니다. 인자는 코드를 봅니다. 대부분 창·키가 보내는 것과 같은 요청이라 마우스 없이 PIE를 확인할 때 `pie_exec`로 보냅니다.
- 묶음: 아이템 `Give`·`Equip`·`Shop*`·`QuickSlotSet`·`QuickSlot`·`TradeOffer`, 상호작용 `Interact`·`Portal`, 파티 `Party*`, 경매 `Auction*`·`MailClaim`, 퀘스트 `Quest*`, 커서 조작 `CursorMode`·`FreeLook`·`RClick`·`LClick`·`RClickObject`·`PlayerMenu`·`InteractShow`, 전투 `AutoAttack`·`AttackStats`·`AimProbe`·`ApproachMonster`·`NetMoveStats`, 표시 `ShowView`·`ShowMonsterAi`.
- 함정
  - `Give`는 서버 `[Debug] DevCommands=true`가 필요합니다. `Portal`은 서버가 거리를 검사하므로 포털 반경 안에서 씁니다.
  - 아이템 요청은 서버의 최소 간격(`ItemMinIntervalMs`) 때문에 같은 프레임에 둘을 보내면 뒤의 것이 거부됩니다.
  - 커서 모드 클릭은 고정 카메라(`pie_view`)에서 `InteractShow`로 화면 좌표를 얻은 뒤 `RClick`합니다.
  - `ShowView`(서버 시야 원과 받은 오브젝트 수)·`ShowMonsterAi`(몬스터 AI 반경)는 디버그 캔버스라 MCP·창 캡처에는 원만 찍히고 글자는 안 찍힙니다. 엔진 디버그 글꼴에 한글이 없어 화면 글자는 영문입니다. 확인은 `LogJMCheat`의 들어옴·나감 로그로 합니다. 배회·추격 제한 원의 중심은 처음 받은 자리라 시야 밖에서 움직이다 들어온 몬스터는 어긋납니다(서버 홈은 패킷에 없음).
  - `ApproachMonster`는 높낮이를 바꾸지 않으므로 먼 활 시험은 카메라 높이를 따로 맞춥니다.
- 지연 시험 콘솔 변수 `jm.NetLagMs`(왕복 지연)·`jm.NetLagJitterMs`(흔들림)는 같은 프로세스의 PIE 창 전부에 적용됩니다(출시 빌드 제외).
- 서버 없는 시험 명령(`ATestPlayer`, TestLevel 전용): `TestEquip`·`TestFx`·`TestMonster <종류|0> <동작> [값]`(가짜 `ObjectInfo`로 서버 스폰과 같은 외형 경로를 탐 — `spawn`·`attack`·`hit`·`dead`·`move`·`stop`·`scale`·`clear`, 보스 패턴 미리보기 `pattern`·`phase`·`reset`), `TestDeath <attack 초|dead|revive>`(실제 `OnDead`·`OnRevive`). `AutoScript`(또는 `Saved/TestAuto.txt`)에서는 `monster`·`slomo`·`shot`도 씁니다. `ATestPlayer`는 `IA_Skill1`·`IA_QuickSlot2`를 스킬 1·2로 따로 받습니다.

## 4. UI 확인 도구 (`WorldTools.world_step`)

- `ui_pie`: PIE 위젯 조작(`set`·`type`·`click`·`enter`·`read`). 한 호출 안에서는 프레임이 진행되지 않으므로 서버 응답은 다음 호출에서 읽습니다. 꺼진 버튼은 누르지 않습니다. 2인 PIE에서 같은 이름의 위젯이 있으면 `"owner": "WBP_Auction"`처럼 창을 정합니다.
- `ui_frame`: 창 틀 옮기기·닫기 확인(크기 값은 0으로 나와 쓰지 않음). `ui_tree`: WBP 위젯 이름·색 덤프. `ui_shot`: 에디터 월드 촬영. `ui_import_texture`: PNG → UI 텍스처. `pp_fonts`: 글꼴 확인.
- 개발 콘솔 `UIToggle <창 이름>`, `Shot showui`(UI 포함 캡처, PIE를 1920×992 별도 창으로).

## 5. 위젯 블루프린트 C++ 조작 (커맨드렛)

- 삭제 순서: `WidgetTree->RemoveWidget` → `Rename(nullptr, GetTransientPackage())` → `OnVariableRemoved`.
- WBP 생성: `FKismetEditorUtilities::CreateBlueprint(Parent, Package, Name, BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass())`.
- 텍스처 가져오기: `UAssetImportTask` + AssetTools. `Build.cs`에 `AssetTools`(위젯이면 `UMG`·`UMGEditor`·`Slate`·`SlateCore`)를 임시로 넣습니다.

## 6. 키 배치

키 이름은 `Content/Input/IMC_Default`에 있고 받는 함수는 C++입니다. 새 키를 쓰기 전에 이 표와 `IMC_Default`를 함께 보고, 키를 바꾸거나 더하면 이 표도 고칩니다.

| 키 | 입력 | 받는 곳 | 하는 일 |
|---|---|---|---|
| W·A·S·D | `IA_Move` | `AJMMyPlayer::Move` | 이동(자동 걷기를 멈춤) |
| 마우스 이동 | `IA_MouseLook`·`IA_Look` | `AJMMyPlayer::Look` | 카메라 회전 |
| 좌클릭 | `IA_Attack` | `AJMMyPlayer::OnAttackInput` | 기본 공격(커서 모드에서는 없음) |
| 우클릭 | `IA_CancelAim` | `AJMMyPlayer::OnRightClickInput` | 조준 취소, 커서 모드면 NPC·포털 자동 걷기·플레이어 메뉴 |
| 1~5 | `IA_Skill1`·`IA_QuickSlot2`~`5` | `AJMMyPlayer::OnQuickSlotInput` | 액티브 칸(스킬·소비 아이템) |
| F | `IA_Interact` | `AJMMyPlayer::OnInteractInput` | 줍기·NPC·포털 |
| I | `IA_Inventory` | `AJMMyPlayer::OnInventoryInput` | 인벤토리 창 |
| P | `IA_Party` | `AJMMyPlayer::OnPartyInput` | 파티 창 |
| K | `IA_Auction` | `AJMMyPlayer::OnAuctionInput` | 경매 창 조회 모드 |
| L | `IA_Quest` | `AJMMyPlayer::OnQuestInput` | 퀘스트 목록 |
| 왼쪽 Ctrl | (BindKey) | `AJMPlayerController::OnCursorModeToggle` | 커서 모드 켜고 끄기 |
| 왼쪽 Alt(누르는 동안) | (BindKey) | `AJMPlayerController::OnFreeLookPressed`·`Released` | 둘러보기 |
| Esc | (BindKey) | `AJMPlayerController::OnEscapePressed` | 플레이어 메뉴·시스템 메뉴 닫기 |

- `IA_Trade`·`IA_PartyInvite` 에셋은 남아 있지만 바인딩하지 않습니다(거래·파티 초대는 플레이어 메뉴).
