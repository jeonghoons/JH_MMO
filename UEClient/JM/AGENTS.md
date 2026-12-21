# UEClient/JM/AGENTS.md

`UEClient/JM/` 작업 때 지키는 규칙·함정입니다. 배경과 공통 기반 상세(매니저 목록·콘솔 명령·키 배치·UI 확인 도구)는 [Docs/CLIENT_INTERNALS.md](../../Docs/CLIENT_INTERNALS.md), 기능 설계는 각 `Docs/DESIGN_*.md`에 있습니다.

## 빌드 & 실행

- 빌드는 `ue-build` 스킬(에디터가 켜져 있으면 Live Coding이 명령줄 빌드를 막음).
- 생성된 Protobuf 소스는 `ThirdParty/JMProtocol/`에 복사되어 들어오고 `Source/JM/Protocol/JMProtocol_*.cpp`가 감싸 컴파일합니다. **게임 코드는 `.pb.h`가 아니라 `Protocol/JMProtocol.h`를 include합니다**(UE 경고·`check` 매크로 보호). 생성 코드를 별도 UE 모듈로 빼지 않습니다(별도 DLL이면 protobuf 전역 상태가 두 벌). 손으로 고치지 않습니다.
- protobuf 라이브러리(`Source/ProtobufCore/`, git 제외)는 저장소 최상위에서 `powershell -NoProfile -ExecutionPolicy Bypass -File Server\Scripts\Setup\setup_deps.ps1`로 받습니다.

## 구조 규칙 (`Source/JM/`)

- `#include`는 모듈 루트 기준(`"Managers/JMObjectManager.h"`)입니다.
- **매니저의 서버 사본은 private + const 조회 함수로만 내보내고, 값은 그 매니저의 패킷 처리 함수만 바꿉니다.** 돌려받은 액터의 공개 함수(`SetServerHp` 등)는 부를 수 있어도 매니저 밖에서 액터 상태를 바꾸지 않습니다. **판정·데미지는 서버가 정하므로 클라이언트에 판정 로직을 두지 않습니다.**
- 스킬·피격 이펙트는 `UJMObjectManager`가 아니라 `UJMFxManager`에 넣습니다.
- **`AJMMyPlayer`는 입력·카메라·외부 호출 창구만 두고 일은 부품(`Player/Components/`)이 합니다.** BP에 값이 든 입력 UPROPERTY·카메라·범위 표시 데칼은 액터에 둡니다(옮기면 `BP_MyPlayer` 값이 사라짐). 밖에서는 액터의 래퍼를 부릅니다.
- **HUD에 새 표시를 넣으면 매니저 델리게이트 + 위젯이 `NativeConstruct`에서 구독하는 방식으로 넣습니다**(패킷 처리·매니저·부품은 HUD·채팅 위젯을 직접 찾지 않음). 한 곳에서만 쓰는 1:1 창만 `GetWidget`으로 찾습니다.
- **UI 창**은 매니저의 서버 사본을 그리기만 하고, 요청 뒤 화면은 서버 응답이 와야 바뀝니다. `JMUIManager`가 보이게 하는 위젯은 `SelfHitTestInvisible`이고 창 안의 패널은 `Visible`로 둡니다(화면 전체 위젯이 클릭을 받으면 위 창이 아래 창을 막음).
- **공용 UI 스타일**: 프로젝트 UI 위젯은 `UJMUserWidget`을 부모로 둡니다. C++로 글자를 만들면 `JMUIStyle::ApplyFont`. **WBP의 창 바탕 Border 이름은 정확히 `Panel`, 칸 바탕은 `SlotBg`, 버튼은 `Btn`으로 시작**해야 공용 브러시가 입혀집니다. **새 창은 공통 창 틀 `WBP_Window`(이름 `Frame`)를 넣고, 글자 크기·간격·색은 `UIStyleTable` 토큰(`JMUIStyle::Token`)으로만 정합니다**([DESIGN_UI.md](../../Docs/DESIGN_UI.md)). 하드웨어 커서 설정은 에디터 재시작 때 읽습니다.
- **DataTable**은 `UJMDataManager`로만 조회합니다. `Data/<Table>Row.h`는 CSV와 열 1:1입니다([DESIGN_DATA.md](../../Docs/DESIGN_DATA.md)). `IGameBackend`·`ULocalGameBackend`·옛 `Modular*Component`는 되살리지 않습니다.
- **로그**: `LogTemp`를 쓰지 않습니다. `JMLog.h`의 `LogJMNet`(Network/)·`LogJMData`(JMDataManager)·`LogJMGame`(그 밖 Managers/·Character/)·`LogJMPlayer`(Player/)·`LogJMUI`(UI/)·`LogJMCheat`(개발 명령), 에디터 모듈은 `LogJMEditor`.
- **개발용 콘솔 명령**은 `UJMCheatManager`에 `UFUNCTION(Exec)`로 추가합니다(출시 빌드 제외). 예외: 서버 없는 시험 폰 `ATestPlayer`의 `Test*` 명령(TestLevel 전용). **명령을 추가하면 `jm_kit/world.py`의 `_PIE_EXEC_EXACT`에도 넣습니다**(`pie_exec`로 보낼 수 있게).
- 이름 규칙은 [Docs/CODING_STYLE.md](../../Docs/CODING_STYLE.md). `JM` 접두는 역할로 붙이고(뼈대·매니저·공용 부모), 클래스 이름을 바꾸면 `[CoreRedirects]`와 ini 구역도 바꿉니다.

## 네트워크·Room 이동

- 인게임 레벨은 서버가 정합니다(로그인 응답 `map_name`, 클라이언트에 레벨 이름을 적지 않음).
- **로그인 화면에 서버 요청을 추가하면 `ULoginWidget::GetConnectedNetManager`를 거칩니다**(연결 전에는 아무 요청도 보내지 않음).
- 하트비트는 송신 워커 스레드가 보냅니다. 송신 큐는 생산자 하나·소비자 하나이므로 **워커에서는 큐에 넣지 않고 소켓으로 직접** 보냅니다.
- **Room에 딸린 클라이언트 상태를 추가하면** `UJMObjectManager::HandleRoomChange`(전투 연출 기록은 `UJMFxManager::Clear`)와 `AJMMyPlayer::ResetForRoomChange`가 부르는 부품 정리 함수에 정리 코드를 넣습니다. 같은 레벨의 Room 변경은 레벨을 다시 열지 않습니다.
- **레벨 전환 너머로 이어져야 하는 값은 `FRoomTravelCarry`·`GetTravelState`·`ApplyTravelState` 세 곳에 함께 넣습니다.** 서버는 보정 순번을 0으로 되돌리지 않으므로 빠뜨리면 이동이 전부 버려집니다.
- **파티·퀘스트·인벤토리 사본은 Room 이동·레벨 전환에 비우지 않고 `ReturnToLogin`에서만 비웁니다**(서버가 다시 보내지 않음).

## 기능별 규칙

- **선반영**: 내 시전에 먼저 보이는 것을 추가하면 `UndoPendingCast`에 되돌리는 코드를 함께 넣습니다. [DESIGN_COMBAT_SKILL.md](../../Docs/DESIGN_COMBAT_SKILL.md)
- **공격 중 이동 잠금**: 몽타주의 `UAnimNotify_SwingEnd`를 옮기면 `ExportSkillTiming.bat` → `reimport_csv` → 서버 재시작.
- **몬스터 외형**: 서버 z는 지면 높이라 `GetServerZOffset`(`ANpcCharacter`는 반높이)를 더합니다(빼면 몬스터가 떪). **뼈대가 다른 몬스터도 공용 `ABP_MonsterBase` + `MonsterTable` 외형 열로만 붙이고 몬스터별 AnimBP를 만들지 않습니다.** **이동 블렌드스페이스 샘플은 손으로 배율을 넣지 않고 `jm_kit` `mn_fit_locomotion`으로 자연 속도에 놓습니다**(재생 배율은 `UMonsterAnimInstance`가 계산). 확인은 서버 없이 `TestMonster`, 보스 경고 규칙은 서버와 맞춰 둡니다([DESIGN_MONSTER_AI.md](../../Docs/DESIGN_MONSTER_AI.md)).
- **레벨 마커**: 원본은 레벨입니다. 고친 뒤 `world_export_markers`로 정의 파일에 되받고, `world_place_markers`는 `force` 없이는 기존 마커를 지우지 않습니다. 미리보기(`jm.MarkerPreview`)는 에디터 전용이라 저장·PIE에 나오지 않습니다.
- **몸 충돌**: 서버에는 캐릭터끼리 충돌이 없으므로 **내 캐릭터 위치를 서버 모르게 바꾸는 충돌·밀기(Pawn 막기, 밀어내기, 쓸기로 막히는 이동)를 추가하지 않습니다.** 내 캡슐은 `PreInitializeComponents`에서 Pawn을 무시합니다.
- **조작**: 커서를 보이게 하는 코드는 `ShowCursorCentered`. **자동 걷기를 멈춰야 하는 새 상태는 `StopAutoWalk`를 부릅니다.**
- **창 등록**: 인게임 창은 `AIngameGameModeBase`가 `UJMUIManager::RegisterWidget`으로 등록합니다. ZOrder는 창 120~129(크로스헤어 100 위, 부활 150·시스템 메시지 200 아래)라 새 창은 겹치지 않는 번호를 씁니다. 새 키는 CLIENT_INTERNALS의 키 배치 표와 `IMC_Default`를 함께 보고 정합니다. **단축키로 여는 창을 추가하면 HUD 메뉴 버튼과 `AJMMyPlayer::Toggle*Window`도 넣습니다.**
- **경매장**: 경매 요청은 `UJMAuctionManager` 함수를 거치고 버튼은 `CanSearch`·`CanAct`로 끕니다(요청 간격은 매니저가 지킴). 인벤토리에서 아이템을 고르는 창을 추가하면 `UInventoryWidget::OnSlotRightClicked` 분기에 넣고 다른 창과 함께 열리지 않게 합니다.
- **알림**: 확인이 필요 없는 안내는 `ShowNotice`, 확인 버튼이 있는 `ShowSystemMessage`는 거부·오류에만. **위젯 컴포넌트가 만든 위젯은 `NativeOnInitialized`가 불리지 않으므로 `Initialize`에서 만듭니다.**
- **DataTable 표 목록**: Account·Body·Item·Monster·MonsterPhase·MonsterSkill·Movement·Npc·PlayerStat·Quest·Skill·UIStyle·WeaponType·World의 CSV를 고치면 **`DataTableReimportTools.reimport_csv`로 해당 `DT_*`를 다시 채워야** 클라이언트에 반영됩니다(나머지 표는 서버만 읽음).
- 개발용 자동 로그인: 서버를 띄우고 `Saved/TestLogin.txt`에 줄마다 `Test1 1234`(PIE 창 순서)를 쓴 뒤 `DevMap`에서 `StartPIE` → 1초 뒤 자동 로그인합니다(`ULoginWidget::TryTestAutoLogin`, 배포 빌드 제외). **끝나면 파일을 지웁니다**(남기면 사용자 PIE도 Test 계정으로 들어감). 2인 PIE는 `LevelEditorPlaySettings.PlayNumberOfClients`를 2로 했다가 끝나면 `Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`에서 1로 되돌립니다. PIE 조작·조회는 `WorldTools.world_step`의 `pie_*` 단계(`pie_chars`·`pie_walk`·`pie_exec`·`pie_revive`).

## 에디터 MCP (Epic 공식 `ModelContextProtocol`)

에디터가 켜지면 `http://127.0.0.1:8000/mcp`가 자동으로 시작되고 저장소 루트 `.mcp.json`의 `unreal` 서버로 연결됩니다(에디터가 켜진 뒤 시작하거나 `/mcp`로 재연결). 도구는 `list_toolsets` → `describe_toolset` → `call_tool` 순서로 찾습니다.
- 공식 툴셋 함정: `SceneTools.load_level`은 현재 레벨이 저장돼 있어야 하고, `EditorApp.CaptureViewport`는 `captureTransform`·`annotations`를 값으로 줘야 합니다. PIE는 `StartPIE`/`StopPIE`, 그래프 편집은 Blueprint `write_graph_dsl`, WBP는 `UMGToolSet`.
- 프로젝트 툴셋 `jm_mcp`(`Content/Python/jm_mcp/toolset.py`): `KitTools`·`DataTableReimportTools`(`reimport_csv`, 새 DT는 `create_from_csv`)·`AnimBuilderTools`·`WorldTools`·`RetargetTools`.
- 공식 도구로 안 되는 작업: ① jm_kit 함수 + `jm_mcp` 툴셋 추가(에디터 재시작) ② 그래도 안 되면 `JMEditorTools`에 임시 커맨드렛 → `UnrealEditor-Cmd.exe <uproject> -run=<Name> -unattended -nopause`(에디터를 닫고, 끝나면 커맨드렛·`Build.cs` 임시 변경을 되돌리고 다시 빌드). 어느 경우든 먼저 덤프로 현재 상태를 확인하고(사용자가 일부를 해 뒀을 수 있음) 수정 전에 에셋을 백업합니다.
- 서버에 인증이 없으므로 **임의 Python 실행 도구는 두지 않습니다.** 툴셋 인자는 `X | None = None` 형식(`Optional[X]`는 등록 실패). 툴셋을 고치면 에디터를 다시 시작해야 반영됩니다(`KitTools.reload_kit`는 jm_kit만).

## 알려진 함정 (Gotcha)

- **소스 인코딩**: 한글 주석이 있는 C++ 파일은 UTF-8 **BOM을 유지**합니다(BOM이 없으면 MSVC가 다음 줄을 삼킬 수 있음, `JMEditorTools/*.cpp`만 예외). CP949 파일은 Edit 도구가 거부하므로 바이트 단위로 고칩니다. Bash 히어독으로 한글을 넘기면 깨지므로 파일로 만든 뒤 `python -I -X utf8`로 실행합니다.
- **위젯 블루프린트 C++ 조작**(커맨드렛): 새 위젯은 변수 여부와 관계없이 **모두** `WidgetBP->OnVariableAdded(Name)`로 GUID를 등록해야 컴파일 ensure가 나지 않습니다(삭제·생성 순서는 CLIENT_INTERNALS).
- **BP 기본값을 MCP로 고친 뒤에는 컴파일 필수**: `set_properties`로 CDO를 바꿔도 새 인스턴스는 마지막 컴파일 때 C++ 부모와 다르다고 기록된 속성만 복사합니다. 바꾼 뒤 `compile_blueprint` → 저장하고, 새로 배치한 인스턴스 값으로 확인합니다.
- **GameMode 상속 확인**: 맵의 GameMode가 C++ 클래스를 실제로 상속하는지 먼저 봅니다(엔진 `GameModeBase`면 HUD 등록 코드가 돌지 않음).
- **MCP 연결**: 세션 시작 때 `unreal` 연결이 실패해도 에디터 서버는 살아 있을 수 있습니다 → JSON-RPC(`initialize` → `tools/call` `call_tool`)로 직접 부릅니다.
- **백그라운드 스로틀**: 에디터가 뒤에 있으면 초당 3~4프레임으로 떨어지고 GPU 파티클·풀이 진행되지 않습니다. 측정·촬영 전에 `ObjectTools.set_properties("/Script/UnrealEd.Default__EditorPerformanceSettings", {"bThrottleCPUWhenNotForeground": false})`로 끄고 끝나면 되돌립니다.
- **사용자 안내**: 에디터 수동 작업은 UE 5.8 UI 이름으로 안내합니다("그 항목이 없다"고 하면 5.8에서의 위치를 설명). 포함할 것: 애셋 종류와 부모 클래스, 저장 경로·이름, 조작 순서, 설정할 프로퍼티와 값, 다른 곳에 연결하는 방법, 완료 확인 방법, C++가 Blueprint에 노출하는 프로퍼티/함수.
- **외부 팩 에셋**: 원본을 직접 고치지 않고 Duplicate해 새 이름으로 씁니다. 에셋을 Move한 뒤에는 Fix Up Redirectors를 반드시 실행합니다.
- **충돌 끄기**: 보이는 메시의 충돌은 프로필을 `NoCollision`으로 바꿔서 끕니다. `set_collision_enabled`만 쓰면 PIE·맵 로드 때 다시 켜집니다.
- **AnimBP 자동 편집**(`UAnimAssetBuilder` + `AnimBuilderTools`): 기존 AnimBP는 복제본에서 먼저 컴파일하고 덤프로 확인한 뒤 원본에 적용합니다.
- **텍스처 크기**: 저장소는 Git LFS를 쓰지 않고 GitHub는 파일당 100MiB를 넘으면 받지 않습니다. 커밋하는 팩 텍스처는 긴 변 2048 이하로 줄이고, 눈에 띄는 것만 4096까지 둡니다.

## 에디터 Python 도구 (`Content/Python/`)

- 에셋 제작 도구는 `Content/Python/<패키지>/`에 둡니다(에디터 Python 경로에 자동 포함). 에디터를 켠 뒤 폴더를 처음 만들었다면 재시작 전까지 `sys.path`에 직접 추가합니다.
- `jm_kit` — 캐릭터·장비·맵·FX·리타깃 도구. **장비를 만들면 `skeleton_check`를 반드시 통과시킵니다. `ItemTable.csv` 외형 열과 `BodyTable.csv`는 손으로 고치지 않고 `item_table_export` → `reimport_csv`로 만듭니다.** 맵 제작은 `world-build` 스킬.
- 에디터 Python에는 PIL이 없습니다. 이미지·GLB 처리 같은 바깥 스크립트는 `Tools/Varco/`·`Tools/Gear/`·`Tools/World/`에 있습니다.
