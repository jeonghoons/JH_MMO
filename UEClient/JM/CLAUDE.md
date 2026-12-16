# UEClient/JM/CLAUDE.md

이 문서는 `UEClient/JM/` 디렉토리에서 작업할 때 참고하는 가이드입니다. 프로젝트 전체 구조는 [루트 CLAUDE.md](../../CLAUDE.md)를 참고하세요.
여기에는 빌드 요약·구조 규칙·에디터 MCP·함정과, 기능마다 **지켜야 할 규칙 한 문장 + 상세가 있는 곳**만 둡니다. 공통 기반의 구현 상세는 [Docs/CLIENT_INTERNALS.md](../../Docs/CLIENT_INTERNALS.md), 기능별 상세는 각 설계 문서의 "구현 메모" 절에 있습니다(D-333).

## 빌드 & 실행

빌드는 `ue-build` 스킬을 따릅니다(에디터가 켜져 있으면 Live Coding이 명령줄 빌드를 막음).

프로토콜(생성된 Protobuf 소스)은 `UEClient/JM/ThirdParty/JMProtocol/`에 복사되어 들어오고(UE가 자동 컴파일하지 않는 곳), JM의 `Source/JM/Protocol/JMProtocol_*.cpp`가 감싸서 컴파일합니다. **게임 코드는 `.pb.h`가 아니라 래퍼 `Protocol/JMProtocol.h`를 include합니다**(UE 경고·`check`/`verify` 매크로로부터 보호, CC4f·D-324). protobuf 라이브러리(`Source/ProtobufCore/Include`·`Lib`, git 제외)는 저장소 최상위에서 `powershell -NoProfile -ExecutionPolicy Bypass -File Server\Scripts\Setup\setup_deps.ps1`로 서버와 같은 버전을 복사합니다(없으면 `ProtobufCore.Build.cs`가 빌드를 멈추고 이 명령을 알려 줌). 이 파일들은 [Common/Protocol/CLAUDE.md](../../Common/Protocol/CLAUDE.md)에서 관리하며, 절대 손으로 수정하지 마세요.

## UE 클라이언트 아키텍처 (`UEClient/JM/Source/JM/`)

**구조** (상세 [CLIENT_INTERNALS §1~§3](../../Docs/CLIENT_INTERNALS.md))
- 폴더(CC9, D-327): `Managers/` = 서버 사본을 들고 있는 GameInstanceSubsystem 매니저(+ 전투 연출 `UJMFxManager`, CC12). **매니저의 서버 사본은 private + const 조회 함수로만 내보냅니다**(`UJMObjectManager::GetMyPlayer`·`FindObject`·`GetObjects`·`GetNpcs`·`GetPortals`·`FindPortal` — 값은 그 매니저의 패킷 처리 함수만 바꿈, `Docs/CODING_STYLE.md` §6). const가 막는 것은 매니저의 목록·사본까지이고, 돌려받은 액터의 공개 함수(`SetServerHp` 등)는 여전히 부를 수 있으므로 매니저 밖에서는 액터 상태를 바꾸지 않습니다. 스킬·피격 이펙트는 `UJMObjectManager`가 아니라 `UJMFxManager`에 넣습니다. `Game/` = 게임 모드·GameInstance·드랍·투사체 액터, `Player/Components/` = 내 캐릭터 부품. **내 캐릭터 `AJMMyPlayer`는 입력·카메라·외부 호출 창구만 두고 일은 부품(`UMyMoveSyncComponent`·`UMyCastComponent`·`UMyInteractionComponent`)이 합니다.** BP에 값이 든 입력 UPROPERTY·카메라·범위 표시 데칼은 액터에 둡니다(옮기면 `BP_MyPlayer` 값이 사라짐). 밖에서 부르는 함수는 액터의 래퍼를 씁니다.
- HUD·채팅 갱신(CC9): 패킷 처리·매니저·부품은 HUD·채팅 위젯을 직접 찾지 않습니다. **HUD에 새 표시를 넣으면 같은 방식(매니저 델리게이트 + 위젯이 `NativeConstruct`에서 구독)으로 넣습니다.** 한 곳에서만 쓰는 1:1 창은 `GetWidget`으로 찾습니다.
- `UI/` — 창은 매니저가 가진 서버 사본을 그리기만 하고, 요청만 보낸 뒤 화면은 `SC_INVENTORY_UPDATE` 등 서버 응답이 와야 바뀝니다. `JMUIManager`가 보이게 하는 위젯은 `SelfHitTestInvisible`임(화면 전체를 덮는 위젯 자체가 클릭을 받으면 위 창이 아래 창을 막음 — 창 안의 패널은 `Visible`로 둘 것).
- 공용 UI 스타일(UI1~UI3): **프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다.** C++로 글자(`UTextBlock` 등)를 새로 만들면 `JMUIStyle::ApplyFont`를 부릅니다. **WBP의 창 바탕 Border 이름은 정확히 `Panel`, 칸 바탕은 정확히 `SlotBg`, 버튼은 `Btn`으로 시작하는 이름**이어야 공용 브러시가 입혀집니다. **새 창은 공통 창 틀 `WBP_Window`(이름 `Frame`)를 넣고 내용 칸에 내용을 두며, 글자 크기·간격·색은 `UIStyleTable` 토큰(`JMUIStyle::Token`)으로만 정합니다**(UI9, 절차는 DESIGN_UI "새 창 만드는 절차"). 하드웨어 커서 설정은 에디터 재시작 때 읽습니다. 상세 [DESIGN_UI "구현 메모"](../../Docs/DESIGN_UI.md).

**네트워크·Room 이동** (상세 [CLIENT_INTERNALS §3](../../Docs/CLIENT_INTERNALS.md), [DESIGN_PARTY_DUNGEON §4-4a](../../Docs/DESIGN_PARTY_DUNGEON.md))
- 인게임 레벨은 서버가 정합니다(로그인 응답 `map_name`, 클라이언트에 레벨 이름을 적지 않음 — [DESIGN_WORLD §11-7](../../Docs/DESIGN_WORLD.md)).
- 서버 접속(CC2): **연결되지 않은 동안 로그인 화면은 아무 요청도 보내지 않습니다 — 로그인 화면에 서버 요청을 추가하면 `ULoginWidget::GetConnectedNetManager`를 거칩니다.**
- 하트비트는 송신 워커 스레드가 보냅니다. 송신 큐는 생산자 하나·소비자 하나이므로 **워커에서 큐에 넣지 않고 소켓으로 직접** 보냅니다.
- Room 변경(DG3b): 같은 레벨의 Room 변경은 레벨을 다시 열지 않습니다. **Room에 딸린 클라이언트 상태를 추가하면 `UJMObjectManager::HandleRoomChange`(오브젝트, 전투 연출 기록은 거기서 부르는 `UJMFxManager::Clear`)·`AJMMyPlayer::ResetForRoomChange`가 부르는 부품의 정리 함수에 정리 코드를 넣습니다.**
- 레벨이 바뀌는 Room 변경(DG3c-2): **레벨 전환 너머로 이어져야 하는 값은 `UJMObjectManager::FRoomTravelCarry`에 담았다가 `HandleSpawn`이 새 액터에 넣습니다(`AJMMyPlayer::GetTravelState`·`ApplyTravelState`) — 그런 상태를 추가하면 이 세 곳에 함께 넣습니다.** 서버는 보정 순번을 0으로 되돌리지 않으므로 빠뜨리면 이동이 전부 버려집니다.
- **파티·퀘스트 사본은 Room 이동·레벨 전환에 비우지 않고 `UJMNetworkManager::ReturnToLogin`에서만 비웁니다**(서버가 다시 보내지 않음). 인벤토리 사본도 비우지 않습니다.

**기능별 규칙과 상세 위치**
- 스킬·공격 선반영(CP1): **내 시전에 먼저 보이는 것을 추가하면 `UndoPendingCast`에 되돌리는 코드를 함께 넣습니다.** 상세 [DESIGN_COMBAT_SKILL](../../Docs/DESIGN_COMBAT_SKILL.md), 지연 시험 콘솔 변수는 [CLIENT_INTERNALS §4](../../Docs/CLIENT_INTERNALS.md).
- 공격 중 이동 잠금(CB1): 몽타주의 `UAnimNotify_SwingEnd`를 옮기면 `ExportSkillTiming.bat` → `reimport_csv` → 서버 재시작([DESIGN_COMBAT_SKILL](../../Docs/DESIGN_COMBAT_SKILL.md) "공격 중 이동 잠금").
- 몬스터 외형(MN1): 서버가 주는 z는 지면 높이라 `AJMCharacterBase::GetServerZOffset`(기본 0, `ANpcCharacter`가 반높이로 덮어씀)를 더합니다 — 더하지 않으면 서 있는 몬스터가 떱니다([DESIGN_DATA](../../Docs/DESIGN_DATA.md) MonsterTable). **뼈대가 다른 몬스터는 공용 `ABP_MonsterBase` + `MonsterTable` 외형 열로만 붙이고 몬스터별 AnimBP를 만들지 않습니다**(GP1, D-344). **이동 블렌드스페이스 샘플은 손으로 배율을 넣지 않고 `jm_kit` `mn_fit_locomotion`으로 자연 속도에 놓습니다** — 재생 배율은 `UMonsterAnimInstance`가 실제 속도·크기로 계산합니다(D-346). 확인은 서버 없이 `TestMonster`(보스 패턴은 `pattern`·`phase` — 경고 규칙을 서버와 맞춰 둠, [DESIGN_MONSTER_AI](../../Docs/DESIGN_MONSTER_AI.md) 보스 전투 메모).
- 레벨 마커(ED1, D-371): **마커 원본은 레벨입니다 — 고친 뒤 `world_export_markers`로 정의 파일에 되받고, `world_place_markers`는 `force` 없이는 기존 마커를 지우지 않습니다.** 미리보기(`jm.MarkerPreview`)는 `JMEditorTools`의 에디터 전용 부품이라 저장·PIE에 나오지 않습니다. 상세 [DESIGN_WORLD](../../Docs/DESIGN_WORLD.md) "마커 원본은 레벨".
- 몸 충돌(D-376): 서버에는 캐릭터끼리 몸 충돌이 없으므로 **내 캐릭터 위치를 서버 모르게 바꾸는 충돌·밀기(내 캡슐의 Pawn 막기, 밀어내기 힘, 쓸기로 막히는 이동)를 추가하지 않습니다** — 내 캡슐은 `AJMCharacterBase::PreInitializeComponents`에서 Pawn을 무시합니다. 상세 [DESIGN_CONTROL_CAMERA](../../Docs/DESIGN_CONTROL_CAMERA.md) 서버 권위 이동 8.
- 조작(UI6): 커서를 보이게 하는 코드는 `ShowCursorCentered`를 씁니다. **자동 걷기를 멈춰야 하는 새 상태를 추가하면 `StopAutoWalk`(`UMyInteractionComponent`)를 부릅니다.** 상세 [DESIGN_CONTROL_CAMERA "구현 메모 (UI6)"](../../Docs/DESIGN_CONTROL_CAMERA.md).
- 창 등록: 인게임 창은 `AIngameGameModeBase`가 `UJMUIManager::RegisterWidget(PC, 이름, 클래스, bIsWindow = true, ZOrder, bStartVisible)`로 등록합니다(키로 열 때 인벤토리·파티는 `ToggleWidget`, 경매·퀘스트는 매니저의 `Open`·`Close`). ZOrder는 지금 창 120~129(크로스헤어 100 위, 부활 150·시스템 메시지 200 아래)라 새 창은 겹치지 않는 번호를 씁니다. 쓰는 키는 [CLIENT_INTERNALS §7](../../Docs/CLIENT_INTERNALS.md) 키 배치에서 확인합니다.
- HUD 메뉴 버튼 줄(UI8): **단축키로 여는 창을 추가하면 HUD 버튼과 `AJMMyPlayer::Toggle*Window`도 함께 넣습니다.** 로그인 화면(UI7)·인벤토리 캐릭터 그림(UI5)은 [DESIGN_UI "구현 메모"](../../Docs/DESIGN_UI.md).
- 경매장(A6.3b·AU2b): **경매 요청을 보내는 코드를 추가하면 매니저(`UJMAuctionManager`)의 함수를 거치게 하고, 버튼은 `CanSearch`·`CanAct`로 끕니다**(요청 간격은 매니저가 지킴). 인벤토리에서 아이템을 고르는 창을 추가하면 `UInventoryWidget::OnSlotRightClicked`의 분기에 넣고 다른 창과 함께 열리지 않게 합니다. 상세 [DESIGN_ITEMS_TRADE](../../Docs/DESIGN_ITEMS_TRADE.md) "클라이언트 UI (A6.1·…·A6.3b)"·AU2b 구현 메모·수령함 알림 구현 메모.
- 퀘스트(Q1): 확인이 필요 없는 안내는 `UJMUIManager::ShowNotice`, 확인 버튼이 있는 `ShowSystemMessage`는 거부·오류에만 씁니다. **위젯 컴포넌트가 만든 위젯은 `NativeOnInitialized`가 불리지 않으므로 `Initialize`에서 만듭니다.** 상세 [DESIGN_ITEMS_TRADE "Q1 구현 메모"](../../Docs/DESIGN_ITEMS_TRADE.md).
- 상점 NPC(L4)·포털(L5)·파티 창(DG2)·던전 상태: [DESIGN_ITEMS_TRADE](../../Docs/DESIGN_ITEMS_TRADE.md) L4 구현 메모, [DESIGN_PARTY_DUNGEON](../../Docs/DESIGN_PARTY_DUNGEON.md) §4-4a·§5-5a.
- **DataTable이 있는 표(Account·Body·Item·Monster·MonsterPhase·MonsterSkill·Movement·Npc·PlayerStat·Quest·Skill·UIStyle·WeaponType·World)의 CSV를 고치면 `DataTableReimportTools.reimport_csv`로 해당 `DT_*`를 다시 채워야 클라이언트에 반영됩니다**(나머지 표는 서버만 읽음).
- 개발용 자동 로그인(`Saved/TestLogin.txt`)은 `pie-check` 스킬.

### 구조 규칙

`#include`는 모듈 루트 기준 경로로 씁니다(`"Managers/JMObjectManager.h"`). `JM.Build.cs`에는 모듈 루트만 등록돼 있어 새 하위 폴더를 만들어도 고칠 것이 없습니다.

- **로그(CC7, D-328)**: `LogTemp`는 쓰지 않습니다. 게임 모듈은 `JMLog.h`의 `LogJMNet`(Network/)·`LogJMData`(JMDataManager)·`LogJMGame`(그 밖 Managers/·Character/)·`LogJMPlayer`(Player/)·`LogJMUI`(UI/)·`LogJMCheat`(개발 명령), 에디터 모듈은 `JMEditorTools.h`의 `LogJMEditor`. 콘솔 `Log LogJMNet Verbose`처럼 영역별로 켜고 끕니다.
- **개발용 콘솔 명령**은 컨트롤러·폰이 아니라 `UJMCheatManager`에 `UFUNCTION(Exec)`로 추가합니다(출시 빌드 제외). 예외: 서버 없는 시험 폰 `ATestPlayer`의 `TestEquip`·`TestFx`·`TestMonster`(시험 레벨 전용). **명령을 추가하면 `jm_kit/world.py`의 `_PIE_EXEC_EXACT`에도 넣습니다**(Claude가 `pie_exec`로 보낼 수 있게). 명령 목록은 [CLIENT_INTERNALS §4](../../Docs/CLIENT_INTERNALS.md).

- `Data/` — DataTable Row 구조체(`<Table>Row.h`, `Common/DataTable/<Table>.csv`와 컬럼 1:1). 규약은 [Docs/DESIGN_DATA.md](../../Docs/DESIGN_DATA.md).
- **판정과 데미지는 서버가 결정**하므로 클라이언트에 판정 로직을 두지 않습니다.
- `UJMDataManager`(GameInstanceSubsystem, `Managers/`에 배치)로만 DataTable을 조회합니다. `IGameBackend`/`ULocalGameBackend`와 예전 `Modular*Component`는 되살리지 않습니다(설계 [Docs/DESIGN_CHARACTER_EQUIPMENT.md](../../Docs/DESIGN_CHARACTER_EQUIPMENT.md)).

## 네이밍 컨벤션

`JM`은 프로젝트명(J=개발자 이름, M=MMORPG)이자 클래스 접두사입니다. 규칙 전체(서버·클라이언트·에셋·Python)는 [Docs/CODING_STYLE.md](../../Docs/CODING_STYLE.md)(CC11, D-331)에 있습니다. 요약: **`JM`은 역할로 붙입니다** — 게임 뼈대(GameInstance·PlayerController·CheatManager·캐릭터 베이스와 플레이어·GameInstanceSubsystem 매니저 전부·공용 부모 위젯/애님)에는 붙이고, 개별 위젯·부품·데이터 행·게임 액터에는 붙이지 않습니다. 맵 에셋은 접두 없음, 클래스 이름을 바꾸면 `[CoreRedirects]`와 ini 구역도 함께 바꿉니다.

## 에디터 MCP (Epic 공식 `ModelContextProtocol`)

에디터가 켜지면 `http://127.0.0.1:8000/mcp`가 자동으로 시작되고(`Config/DefaultEditorPerProjectUserSettings.ini`), 저장소 루트 `.mcp.json`의 `unreal` 서버로 연결됩니다(Claude Code는 에디터가 켜진 뒤 시작하거나 `/mcp`로 재연결). 도구는 `list_toolsets` → `describe_toolset` → `call_tool` 순서로 찾아 부릅니다.
- 공식 툴셋 함정: `SceneTools.load_level`은 현재 레벨이 저장돼 있어야 하고, `EditorApp.CaptureViewport`는 `captureTransform`·`annotations`를 값으로 줘야 합니다(실제 PIE는 `StartPIE`/`StopPIE`, 그래프 편집은 Blueprint `write_graph_dsl`). WBP는 공식 `UMGToolSet`으로 만들고 고칠 수 있습니다.
- 프로젝트 툴셋 `jm_mcp`(`Content/Python/jm_mcp/toolset.py`, `Content/Python/init_unreal.py`에서 등록): `KitTools`(jm_kit 함수), `DataTableReimportTools.reimport_csv`(CSV 재임포트, 새 DT는 `create_from_csv`), `AnimBuilderTools`, `WorldTools`, `RetargetTools`. PIE 위젯 조작·UI 확인 도구(`ui_pie`·`ui_tree`·`UIToggle` 등)는 [CLIENT_INTERNALS §5](../../Docs/CLIENT_INTERNALS.md).
- 공식 도구로 안 되는 작업의 순서: ① jm_kit 함수 + `jm_mcp` 툴셋 추가(에디터 재시작) ② 그래도 안 되면 `JMEditorTools`에 임시 커맨드렛 → `UnrealEditor-Cmd.exe <uproject> -run=<Name> -unattended -nopause`(에디터를 닫고, 필요한 모듈은 `Build.cs`에 임시 추가, 끝나면 커맨드렛·`Build.cs`를 되돌리고 다시 빌드). 어느 경우든 먼저 덤프로 현재 상태를 확인하고(사용자가 일부를 이미 해 뒀을 수 있음) 수정 전에 에셋을 백업합니다.
- 서버에 인증이 없으므로 **임의 Python 실행 도구는 두지 않습니다**. 새 자동화가 필요하면 jm_kit 등에 함수를 만들고 `jm_mcp` 툴셋에 감싸 추가합니다. 툴셋 인자는 `X | None = None` 형식(`Optional[X]`는 등록 실패). 툴셋을 고친 뒤에는 에디터를 다시 시작해야 반영됩니다(`KitTools.reload_kit`는 jm_kit만 다시 불러옴).

## 알려진 함정 (Gotcha)

- **소스 인코딩**: 한글 주석이 있는 C++ 파일은 UTF-8 **BOM을 유지**합니다(BOM 없는 UTF-8이면 MSVC가 다음 줄을 삼킬 수 있음, `JMEditorTools/*.cpp`는 예외로 BOM 없이도 컴파일됨). CP949 파일은 Edit 도구가 거부하므로 바이트 단위로 고칩니다(고치기 전에 인코딩을 한 번 확인). Bash 히어독으로 한글을 넘기면 CP949로 깨지므로, 한글이 든 스크립트는 파일로 만든 뒤 `python -I -X utf8`로 실행합니다.
- **위젯 블루프린트 C++ 조작**(커맨드렛): 새 위젯은 변수 여부와 관계없이 **모두** `WidgetBP->OnVariableAdded(Name)`로 GUID를 등록해야 컴파일 ensure가 나지 않습니다. 생성·삭제·텍스처 가져오기 절차는 [CLIENT_INTERNALS §6](../../Docs/CLIENT_INTERNALS.md).
- **BP 기본값을 MCP로 고친 뒤에는 컴파일 필수**: `ObjectTools.set_properties`로 블루프린트 CDO(`Default__X_C`)를 바꾸면 CDO에는 값이 보이지만, 새 인스턴스는 **마지막 컴파일 때 C++ 부모와 다르다고 기록된 속성만** 복사하므로 값이 빠진 채 생성된다(2026-11-16 `BP_MyPlayer.QuickSlotActions`가 PIE에서 빈 배열, 11-15 `BP_TestPlayer.AutoScript`도 같은 원인). 바꾼 뒤 `BlueprintTools.compile_blueprint` → 저장하고, 확인은 CDO가 아니라 새로 배치한 인스턴스 값으로 한다.
- **GameMode 상속 확인**: 맵이 쓰는 GameMode가 C++ 클래스를 실제로 상속하는지 먼저 봅니다(2026-10-28 `BP_GameMode`의 부모가 엔진 `GameModeBase`라 HUD 등록 코드가 실행되지 않았음).
- **MCP 연결**: 세션 시작 때 `unreal` MCP 연결이 실패해도 에디터 서버(127.0.0.1:8000)는 살아 있을 수 있습니다 → JSON-RPC(`initialize` → `tools/call` `call_tool`)로 직접 호출할 수 있습니다.
- **백그라운드 스로틀**: 에디터가 뒤에 있으면 "Use Less CPU when in Background"로 프레임이 초당 3~4로 떨어지고 GPU 파티클·풀이 진행되지 않습니다 — 측정·촬영 전에 `ObjectTools.set_properties("/Script/UnrealEd.Default__EditorPerformanceSettings", {"bThrottleCPUWhenNotForeground": false})`(또는 `Saved/Config/WindowsEditor/EditorSettings.ini`의 같은 값, 로컬)로 끄고 끝나면 되돌립니다.
- **사용자 안내**: 에디터 수동 작업을 안내할 때는 UE 5.8 UI 이름을 기준으로 합니다. 사용자가 "그 항목이 없다"고 하면 5.8에서의 표시 위치를 설명합니다. 안내에 포함할 것: 애셋 종류와 부모 클래스, 저장 경로·이름, 에디터 조작 순서, 설정할 프로퍼티와 값, 다른 곳에 연결하는 방법, 완료 확인 방법, C++가 Blueprint에 노출하는 프로퍼티/함수(루트 CLAUDE.md "작업 절차 규칙" 5).

## 에디터 Python 도구 (`Content/Python/`)

에셋 제작 도구는 `Content/Python/<패키지>/`에 둡니다(에디터 Python 경로에 자동 포함, 게임 빌드 제외). 에디터를 켠 뒤 폴더를 처음 만들었다면 재시작 전까지 `sys.path`에 직접 추가해야 합니다.
- `jm_kit` — 키트 구성 캐릭터·장비 도구, 사용법은 `kit-gear` 스킬. **장비를 만들면 `skeleton_check`를 반드시 통과시킵니다. `ItemTable.csv` 외형 열과 `BodyTable.csv`는 손으로 고치지 않고 `item_table_export` → `reimport_csv`로 만듭니다.**
- 그 밖의 `jm_kit` 도구 사용법은 작업별 스킬에 있습니다: 리타깃 `retarget` → `mixamo-lookup`, 참조 검사·팩 정리 `refs`와 텍스처 줄이기 `tex` → `asset-cleanup`, FX 시트·손질 `fx_sheet`·`fx_fix` → `fx-tools`, 맵 제작 `world`·`props` → `world-build`(맵 작업의 필수 규칙도 이 스킬에 먼저 적혀 있음).
