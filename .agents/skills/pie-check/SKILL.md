---
name: pie-check
description: PIE로 기능·외형·UI를 확인하거나 클라이언트 성능을 잴 때 사용. 서버가 필요한지 판단, TestLevel 시험 명령과 자동 재생, 몬스터 동작 시연, 서버 PIE 자동 로그인, 마우스 없는 조작(pie_*·ui_pie·개발 명령), 숫자 조회 먼저 하는 캡처 순서, 성능 측정.
---

# PIE 확인

PIE로 기능·외형·UI를 확인할 때의 준비, 조작, 조회, 캡처 순서입니다. 에디터 MCP 연결과 도구 찾기, 어느 레벨에서 할지는 `editor-mcp` 스킬을 따르고, `ue-editor`·`test-accounts` 잠금은 [AGENTS.md](../../../AGENTS.md)의 "공유 실행 자원"을 따릅니다.

## 도구 위치

- `world_step(name, step, args_json)`은 `jm_mcp` `WorldTools`의 도구이고, 단계는 `UEClient/JM/Content/Python/jm_kit/world.py`의 `run_step`에서 나뉩니다(`pp_*`는 `pie_probe.py`, `ui_*`는 `ui_kit.py`, `mn_*`는 `monster.py`).
- `name`은 지형 정의 이름(`continent01` 등)입니다. `pie_pawn`·`pie_chars`는 이 정의로 지면 높이를 재고, 맵과 무관한 단계는 비워도 됩니다.
- `pie_*`·`pp_*`·`ui_*` 단계는 `args_json`의 `world`로 PIE 창 번호(0부터)를 고릅니다.
- 개발 명령은 `UEClient/JM/Source/JM/Debug/JMCheatManager.h`, 서버 없는 시험 명령은 `UEClient/JM/Source/JM/Player/TestPlayer.h`에 있습니다.

```text
WorldTools.world_step(name="continent01", step="pie_chars", args_json='{"world": 0}')
```

## 먼저 정할 것: 서버가 필요한가

1. PIE 준비 전에 서버가 있어야만 보이는 것을 적어 보고, 없으면 TestLevel에서 확인합니다.
2. 서버가 주는 데이터로만 적용되는 표시라도 `ATestPlayer`에 시험 명령(`TestFx`·`TestMonster`처럼)을 만들어 TestLevel에서 서버 없이 봅니다.
3. 서버를 붙인 PIE는 항목 마지막에 남은 사용자 PIE와 합쳐 한 번만 합니다.

## 서버 없는 확인 (TestLevel)

- 애니메이션·외형·이펙트는 서버 없이 `TestLevel` + `BP_TestPlayer`로 확인합니다. 서버 없는 시험 명령은 그 부모 `ATestPlayer`에 있습니다: `TestEquip`, `TestFx <이름>`(피격 이펙트는 몸 가운데, 나머지는 몸 메시에 붙여 재생), `TestSkill <칸> [이펙트 경로] [투사체 메시 경로]`(스킬을 이펙트까지 재생), `TestMonster <종류|0> <동작> [값]`, `TestDeath <attack 초|dead|revive>`.
- 몬스터 외형·동작은 서버 없이 TestLevel에서 `TestMonster`로 확인합니다. `TestMonster`는 가짜 `ObjectInfo`로 서버 스폰과 같은 외형 경로를 타므로 서버 없이 본 외형이 게임과 같습니다. 동작 이름은 `TestPlayer.cpp`를 봅니다. 투사체도 보이지만 대상이 없어 유도탄은 곧게 날아갑니다.
- `TestDeath`는 실제 `OnDead`·`OnRevive`를 불러 사망·부활 연출을 게임과 같은 경로로 봅니다.

### 자동 재생 (`TestAuto.txt`)

- `ATestPlayer`의 `AutoScript`(비어 있으면 `UEClient/JM/Saved/TestAuto.txt`)로 장면을 자동 재생하며, 여기서는 `monster`·`slomo`·`shot`도 씁니다. 항목은 `<초>:<명령>`이고 `;`나 줄바꿈으로 나눕니다. 명령 목록은 `TestPlayer.cpp`의 `RunAutoCommand`에 있습니다.
- 서버 없는 걷기 확인은 아래 순서로 합니다.
  1. `Saved/TestAuto.txt`에 `0.5:move 1 0;3.0:move 0 0`처럼 씁니다.
  2. `StartPIE`(`startTransform`)로 PIE를 띄웁니다.
  3. `world_step pie_pawn`으로 위치를 봅니다.
  4. 끝나면 파일을 지웁니다.

## 동작 시연 (에디터 뷰포트)

- 애니메이션(후보 비교·시안 포함)을 사용자에게 보여 줄 때는 TestLevel에 세워 반복 재생으로 보여 줍니다. 프레임 시트만 보여 주지 않습니다.
- 몬스터 동작과 몸을 크게 쓰는 동작은 `world_step` `mn_showcase`(`jm_kit/monster.py` `showcase`, 원점 Y 3000, 반복 재생 + 이름표)로 세워 에디터 뷰포트에서 보게 하고, 끝나면 `mn_showcase_clear`로 치웁니다.
- 프레임 시트(`mn_sheet`)는 Claude·외부 에이전트의 판정 자료로 쓰고 사용자에게는 보조로만 붙입니다.
- 보여 줄 동작이 원본 그대로가 아니면(구간 자르기 시안 등) 임시 이름 에셋으로 만들어 TestLevel에 세우고, 끝나면 임시 에셋과 배치를 지웁니다.
- 시연·시험용으로 TestLevel에 세운 것은 레벨에 저장하지 않습니다. TestLevel은 git으로 추적하는 공용 레벨입니다.

## 서버 PIE 준비

PIE 화면 확인도 Claude가 Test 계정으로 직접 하고, PIE 로그인을 사용자에게 넘기거나 다시 묻지 않습니다. 개발용 자동 로그인은 아래 순서로 합니다(배포 빌드 제외).

1. 서버를 띄웁니다(`run-server` 스킬).
2. `UEClient/JM/Saved/TestLogin.txt`에 PIE 창 순서대로 줄마다 `Test1 1234`를 씁니다.
3. 2인 PIE면 `LevelEditorPlaySettings.PlayNumberOfClients`를 2로 합니다.
4. 로그인 화면이 있는 `DevMap`에서 `StartPIE`합니다. 로그인 화면이 서버 연결을 확인하는 순간 그 줄의 계정으로 로그인합니다.
   - 레벨을 불러온 뒤에도 에셋 로딩이 끝나야 입장하므로(빌드 직후 첫 PIE는 30초쯤), 서버 로그 `[metrics]`의 `players`가 늘거나 `pie_pawn`이 폰을 돌려줄 때까지 기다린 뒤 조작합니다.
5. 끝나면 `Saved/TestLogin.txt`를 지웁니다. 남기면 사용자 PIE도 Test 계정으로 들어갑니다.
6. 2인 PIE였으면 `UEClient/JM/Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`에서 `PlayNumberOfClients`를 1로 되돌립니다. 되돌리지 않으면 사용자의 다음 PIE가 창 두 개로 뜹니다.

## 조작 (마우스 없이)

PIE 조작·조회는 마우스 대신 `WorldTools.world_step`의 `pie_*` 단계로 합니다.

| 단계 | 하는 일 | `args_json` |
|---|---|---|
| `pie_chars` | 캐릭터 위치·발 높이 조회 | `limit` |
| `pie_pawn` | 플레이어 폰 위치와 그 자리 지면 높이 조회 | 없음 |
| `pie_walk` | 걷기. 입력 처리를 거치지 않아 시전 중에도 움직이므로, 공격하며 움직이는 확인에는 이동 잠금을 지키는 개발 명령 `ApproachMonster`를 씁니다 | `x`·`y` 또는 `path`(m), `tol`, `timeout` |
| `pie_exec` | 콘솔 명령 | `{"cmds": [...]}`. 허용 명령은 `jm_kit/world.py`의 `_PIE_EXEC_EXACT`·`_PIE_EXEC_PREFIX` |
| `pie_view` | 카메라 고정 | `x`·`y`·`z`(m), `pitch`, `yaw`. `{"clear": true}`면 플레이어 시점으로 되돌림 |
| `pie_revive` | 부활 | 없음 |

### 개발 명령

- 마우스 없이 PIE를 확인할 때는 창·키가 보내는 것과 같은 요청을 내는 `UJMCheatManager` 개발 명령을 `pie_exec`로 보냅니다. 인자는 `JMCheatManager.h`를 봅니다.
- 커서 모드 클릭은 `pie_view`로 카메라를 고정한 뒤 `InteractShow`로 화면 좌표를 얻어 `RClick`합니다. 카메라가 움직이면 화면 좌표가 어긋나 클릭이 빗나갑니다.
- 지연 시험 콘솔 변수 `jm.NetLagMs`(왕복 지연)·`jm.NetLagJitterMs`(흔들림)는 같은 프로세스의 PIE 창 전부에 적용됩니다(출시 빌드 제외).

### UI 조작

- PIE 위젯 조작은 `world_step`의 `ui_pie`(`set`·`type`·`click`·`enter`·`read`)로 합니다.
- `ui_frame`은 창 틀 옮기기·닫기 확인에 쓰고, 돌려주는 크기 값(`frame_size`·`area_size`)은 Python 바인딩에서 0으로 나오므로 쓰지 않고 위치 값(`translation`)만 믿습니다. 창 위치는 종류별로 기억되므로 옮기기 전 위치를 적어 두고, 끝나면 지금 위치와의 차이만큼 옮겨 되돌립니다. 화면 끝에서는 덜 움직이므로 옮긴 거리만큼 되돌리면 어긋납니다.
- UI 확인은 개발 명령 `UIToggle <창 이름>`으로 창을 열고, PIE를 1920×992 별도 창으로 띄워 `Shot showui`로 UI까지 찍습니다.

```text
WorldTools.world_step(name="", step="ui_pie", args_json='{"world": 0, "actions": [["set", "EditSignUpId", "Test1"], ["click", "BtnGoSignUp"], ["read", "TxtServerStatus"]]}')
```

## 조회와 캡처

PIE로 화면 기능이나 외관을 확인할 때는 캡처를 반복하지 않고 숫자 조회 → 카메라 고정 → 판정 장면만 한 번씩 순서로 계획하고, 캡처 수를 보고에 적습니다.

1. 시작 전에 에디터 백그라운드 스로틀(`bThrottleCPUWhenNotForeground`)을 끄고(끝나면 되돌림), 대상이 서버 시야(`WorldTable.ViewRadiusCm` 5000cm) 안인지 숫자로 확인합니다. 끄는 명령은 아래 "함정"에 있습니다.
2. 위치·HP·몬스터 상태·시야 안 여부는 캡처 전에 `pp_probe`·`pie_chars`·`pie_pawn` 숫자 조회로 먼저 확인합니다.
3. 찍기 전에 `pie_view`로 카메라를 판정에 맞는 자리에 고정합니다. 캐릭터 카메라 방향을 짐작해 대상을 옮기며 찍지 않습니다.
4. 판정에 필요한 장면만 한 번씩 찍고, 결과에는 근거가 되는 캡처만 남깁니다.

- `ShowView` 확인은 `LogJMCheat`의 `ShowView: enter`·`leave` 로그로 합니다. `ShowMonsterAi`는 거리 로그가 없어 화면으로 봅니다.
- 화면은 `Tools/Editor/shot.py`로 파일에 저장한 뒤 읽습니다. 빠지면 base64 이미지가 대화에 그대로 들어옵니다.

```text
python Tools/Editor/shot.py <out.png> <x_cm> <y_cm> <z_cm> <pitch> <yaw> [최대 너비] [대기초]
python Tools/Editor/shot.py <out.png> editor
```

## 성능 측정

- PIE 성능은 `Tools/Editor/perf.py`로 재고, 측정 전에 에디터 백그라운드 스로틀을 끕니다. 합격선과 측정 조건은 [Docs/QA/Testing.md](../../../Docs/QA/Testing.md)의 "성능 합격선"에 있습니다.

```text
python Tools/Editor/perf.py <라벨> <x_m> <y_m> <z_m> <pitch> <yaw> [대기초] [측정초]
```

- 합격 판정은 에디터 밖에서 `UnrealEditor.exe <JM.uproject 전체 경로> -game -windowed -ResX=1920 -ResY=1080 -NoVSync -csvCaptureFrames=<프레임 수>`로 띄워 잽니다. 측정 파일은 `python Tools/Editor/perf.py`의 `analyze`나 엔진의 `PerfreportTool.exe -reportType Default60fps`로 봅니다.
  - Git Bash에서 맵 이름(`/Game/...`)을 인자로 주지 않습니다. 윈도우 경로로 바뀌어 맵을 못 찾고 확인 창에서 멈춥니다. 빼면 로그인 맵으로 시작합니다.
  - 측정 파일은 `%LOCALAPPDATA%/UnrealEngine/5.8/Saved/Profiling/CSV`에 저장되고, 자동 로그인 파일 `TestLogin.txt`도 `%LOCALAPPDATA%/UnrealEngine/5.8/Saved`에 둬야 읽습니다. 끝나면 지웁니다.

## 함정

### 개발 명령

- `Give`와 `DevMonster <오브젝트 id> <HP%> [패턴 행]`(보스 단계 전환·다음 패턴 지정)은 서버 `ServerConfig.ini`의 `[Debug] DevCommands=true`가 필요합니다. 꺼진 채 보내면 거부돼 시험이 막힙니다.
- `Portal`은 서버가 거리를 검사하므로 포털 반경 안에서 씁니다.
- 아이템 요청은 서버 최소 간격(`EconomyTable.ItemMinIntervalMs`)보다 띄워 보냅니다. 앞 요청이 끝나야 하는 요청은 응답까지 기다립니다. 이르면 `TOO_FREQUENT`, 앞 작업이 진행 중이면 `BUSY`로 거부됩니다.
  - 장착은 따로 `MovementTable.ServerEquipMinIntervalMs`를 봅니다.
- `ApproachMonster`는 높낮이를 바꾸지 않으므로 먼 활 시험은 카메라 높이를 따로 맞춥니다.
- `ApproachMonster`는 도착할 때 좌우(yaw)만 몬스터 쪽으로 돌립니다. 조준 결과가 `target=0`이면 `pp_aim`의 `pitch`로 높낮이를 맞춘 뒤 다시 봅니다.
- 같은 던전에 다시 들어간 뒤에는 `pp_rec_start`로 녹화를 새로 시작해야 내 HP 글자가 기록됩니다.

### UI 조작

- `ui_pie`는 한 호출 안에서 프레임이 진행되지 않으므로 서버 응답은 다음 호출에서 읽습니다.
- 2인 PIE에서 같은 이름의 위젯이 여러 창에 있으면 `ui_pie`에 `"owner": "WBP_Auction"`처럼 창을 정합니다.

### 화면과 캡처

- 에디터가 뒤에 있으면 초당 3~4프레임으로 떨어지고 GPU 파티클·풀이 진행되지 않으므로, 측정·촬영 전에 아래 명령으로 끄고 끝나면 되돌립니다.

  ```text
  ObjectTools.set_properties(instance={"refPath": "/Script/UnrealEd.Default__EditorPerformanceSettings"}, values='{"bThrottleCPUWhenNotForeground": false}')
  ```

- 풀은 카메라 주변에 천천히 생기므로 스로틀을 끄고 카메라를 옮긴 뒤 10초쯤 기다렸다 찍습니다.
- `ShowView`·`ShowMonsterAi`는 디버그 캔버스라 MCP·창 캡처에는 원만 찍히고 글자는 안 찍힙니다. 화면 글자는 엔진 디버그 글꼴에 한글이 없어 영문입니다.
- `ShowMonsterAi`의 배회·추격 제한 원 중심은 처음 받은 자리라, 시야 밖에서 움직이다 들어온 몬스터는 어긋납니다. 서버 홈은 패킷에 없습니다.
