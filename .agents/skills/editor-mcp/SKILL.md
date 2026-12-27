---
name: editor-mcp
description: UE 에디터 MCP로 에셋·레벨·블루프린트를 다루거나 jm_mcp 툴셋을 고칠 때 사용. 연결과 도구 찾기, 공식 툴셋과 jm_mcp, 에디터 생존 확인, 레벨 열기, 공식 도구로 안 되는 작업의 순서, 위젯 블루프린트 커맨드렛, 리타깃 가져오기, MCP·UE Python 함정.
---

# 에디터 MCP

UE 에디터에 붙은 Epic 공식 MCP 서버로 에셋·레벨·블루프린트를 다룰 때의 연결, 도구 고르기, 절차, 함정입니다. 에셋 수정·PIE 동안 잡는 `ue-editor` 잠금은 [AGENTS.md](../../../AGENTS.md)의 "공유 실행 자원", 클라이언트 코드 규칙은 [UEClient/JM/AGENTS.md](../../../UEClient/JM/AGENTS.md), PIE 확인 절차는 `pie-check` 스킬을 따릅니다.

## 연결

- 에디터가 켜지면 `http://127.0.0.1:8000/mcp`가 자동으로 시작되고 저장소 루트 `.mcp.json`의 `unreal` 서버로 연결됩니다. 세션이 에디터보다 먼저 시작됐으면 Claude Code는 `unreal` 도구를 부르거나 ToolSearch로 찾을 때 다시 연결하므로, `/mcp`는 그래도 안 될 때만 씁니다.
  - Codex는 `.codex/config.toml`의 `[mcp_servers.unreal]`로 같은 주소에 연결합니다.
- 에디터를 다시 띄운 뒤 MCP가 응답할 때까지 기다리는 방법은 `ue-build` 스킬의 마지막 단계에 있습니다.
- 세션 시작 때 `unreal` 연결이 실패해도 에디터 서버는 살아 있을 수 있으므로, `initialize` → `tools/call`(`call_tool`) JSON-RPC로 직접 부릅니다. 같은 순서로 부르는 스크립트가 `python Tools/Editor/call.py <toolset> <tool> '<args json>' <out.json>`이고, `world_step` 하나는 `python Tools/Editor/step.py <step> '<args json>'`으로 부릅니다.

```text
POST http://127.0.0.1:8000/mcp
헤더: Content-Type: application/json
      Accept: application/json, text/event-stream
      Mcp-Session-Id: <initialize 응답 헤더의 값>   (2번부터)

1. {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-03-26", "capabilities": {}, "clientInfo": {"name": "call", "version": "1"}}}
2. {"jsonrpc": "2.0", "method": "notifications/initialized"}
3. {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "call_tool", "arguments": {"toolset_name": "jm_mcp.toolset.WorldTools", "tool_name": "world_step", "arguments": {"name": "continent01", "step": "pie_chars", "args_json": "{}"}}}}
```

## 도구 찾기

- 에디터 MCP 도구는 `list_toolsets` → `describe_toolset` → `call_tool` 순서로 찾아 부릅니다.
- 툴셋의 전체 이름에는 모듈 경로가 붙습니다(`EditorToolset.EditorAppToolset`, `editor_toolset.toolsets.scene.SceneTools`, `jm_mcp.toolset.WorldTools`). `call_tool`의 `toolset_name`에는 전체 이름을 넣고, 스킬 문서에서는 `SceneTools.load_level`처럼 줄여 씁니다.
- PIE는 `EditorAppToolset.StartPIE`/`StopPIE`, 블루프린트 그래프 편집은 `BlueprintTools.write_graph_dsl`, WBP는 `UMGToolSet`으로 합니다.
- 프로젝트 툴셋은 `UEClient/JM/Content/Python/jm_mcp/toolset.py`에 있습니다. CSV를 고친 뒤 DT를 다시 채우거나 새로 만드는 방법은 [UEClient/JM/AGENTS.md](../../../UEClient/JM/AGENTS.md#데이터-표)에 있습니다.
- `Content/Python/jm_kit`은 캐릭터·장비·맵·FX·리타깃·몬스터 에셋 도구입니다.
- 에셋 제작 도구는 `Content/Python/<패키지>/`에 둡니다(에디터 Python 경로에 자동 포함).
- 에디터 Python에는 PIL이 없으므로 이미지·GLB 처리는 에디터 밖 Python 스크립트(`Tools/Varco/`·`Tools/Gear/`·`Tools/World/`)로 합니다.

## 에디터 생존 확인

- 레벨을 열고 닫거나 액터를 대량으로 만드는 MCP 호출 뒤에는 `UnrealEditor` 프로세스와 `Saved/Logs/JM.log`의 `Fatal`로 에디터가 살아 있는지 한 번 확인합니다. 빠지면 크래시를 모른 채 결과만 기다립니다.
- 에디터 MCP 호출이 2분을 넘겨 백그라운드로 넘어가면 결과만 기다리지 말고, 바로 `Get-Process UnrealEditor`·`CrashReportClientEditor`와 `UEClient/JM/Saved/Logs/JM.log`의 `Fatal`·`Critical error`로 에디터가 살아 있는지 확인합니다.
- `CrashReportClientEditor`는 에디터가 정상일 때도 감시 프로세스로 함께 떠 있다가 에디터와 같이 끝나므로, 있다는 것만으로 크래시로 보지 않고 `UnrealEditor`가 사라졌는지와 `Fatal`로 판단합니다.
- 에디터가 크래시났으면 사용자에게 먼저 알리고 원인(로그 직전 줄)과 피해 범위(저장된 것·잃은 것)를 보고합니다.

```powershell
Get-Process -Name UnrealEditor, CrashReportClientEditor -ErrorAction SilentlyContinue
Select-String -Path UEClient\JM\Saved\Logs\JM.log -Pattern 'Fatal|Critical error' | Select-Object -Last 5
```
- 에디터를 `taskkill`로 끈 뒤 다시 켜면 `Restore Packages`(자동 저장본 복구) 창이 떠 포트만 열리고 MCP 호출은 모두 시간 초과될 수 있습니다. `UEClient/JM/Saved/Autosaves/PackageRestoreData.json`에서 복구 대상을 보고, 버려도 되는 것뿐이면 에디터를 켜기 전에 그 파일을 치웁니다.

## 레벨

- 에셋 배치·비교 전시·장비 착용·촬영 같은 서버 없는 확인은 `/Game/Maps/TestLevel`에서만 합니다. 맵 제작은 그 맵 레벨에서, 서버 PIE는 `DevMap`에서 시작합니다.
- 액터를 배치하기 전에 지금 열린 레벨을 확인하고, TestLevel이 아니면 먼저 TestLevel을 엽니다. 에디터를 다시 켜면 시작 레벨 `DevMap`이 열립니다.
- 저장하지 않고 레벨을 바꿀 때는 `LevelEditorSubsystem.load_level`을 씁니다. 공식 `SceneTools.load_level`은 지금 레벨이 저장돼 있어야 하므로 먼저 저장합니다.

## 에셋 작업

- 에셋을 자동으로 고치기 전에 덤프로 지금 상태를 확인하고 에셋을 백업합니다. 사용자가 일부를 이미 해 뒀을 수 있습니다.
- 에셋을 Move한 뒤에는 Fix Up Redirectors를 반드시 실행합니다.
- AnimBP를 자동 편집할 때 기존 AnimBP는 복제본에서 먼저 컴파일하고 덤프로 확인한 뒤 원본에 적용합니다.

### 공식 도구로 안 되는 작업

1. 먼저 `jm_kit` 함수와 `jm_mcp` 툴셋을 더합니다(에디터 재시작).
2. 그래도 안 되면 `JMEditorTools`에 임시 커맨드렛을 만들고, 에디터를 닫은 뒤 실행합니다. `<Name>`은 클래스 이름에서 `Commandlet`을 뺀 것입니다(`MapExportCommandlet`이면 `MapExport`).

   ```text
   "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<저장소>\UEClient\JM\JM.uproject" -run=<Name> -unattended -nopause
   ```

3. 끝나면 커맨드렛과 `Build.cs` 임시 변경을 되돌리고 다시 빌드합니다(`ue-build` 스킬).

### jm_mcp 툴셋 고치기

- 에디터 MCP 서버에는 인증이 없으므로 `jm_mcp` 툴셋에 임의 Python 실행 도구를 두지 않습니다.
- 인자 형식과 반영 시점은 아래 "함정"의 툴셋을 봅니다.

### 위젯 블루프린트를 C++로 다루기 (임시 커맨드렛)

- WBP는 `FKismetEditorUtilities::CreateBlueprint(Parent, Package, Name, BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass())`로 만듭니다.
- 위젯 블루프린트에서 위젯을 지울 때는 `WidgetTree->RemoveWidget` → `Rename(nullptr, GetTransientPackage())` → `OnVariableRemoved` 순서로 합니다.
- 텍스처 가져오기는 `UAssetImportTask`와 AssetTools로 하고, 위젯을 다루면 `JMEditorTools.Build.cs`에 `UMG`·`UMGEditor`·`Slate`를 임시로 넣습니다.

### Mixamo 동작 가져오기

Mixamo 동작은 에디터를 켜고 PIE·Simulate를 끈 채 아래 순서로 가져옵니다.

1. `RetargetTools.retarget_import_source_mesh`(처음 한 번)
2. `retarget_import_anims`
3. `retarget_ensure_rigs`(처음 한 번)
4. `retarget_run`
5. 이동이 든 동작은 `retarget_strip_drift`로 제자리로 만듭니다.

## 함정

### 툴셋

- 툴셋 인자의 선택값은 `X | None = None`으로 씁니다. `Optional[X]`는 등록에 실패합니다. 선택 목록 인자 `list[str] | None`도 값 변환에 실패하므로 쉼표로 구분한 문자열로 받습니다(`KitTools.icon_shoot`의 `item_keys`).
- `jm_mcp` 툴셋을 고치면 에디터를 다시 시작해야 반영됩니다. `KitTools.reload_kit`는 `jm_kit`만 다시 불러옵니다.

### 레벨

- 레벨 에셋을 `duplicate_asset`으로 복제한 직후 `load_level`로 열면 World Memory Leaks 치명 오류로 에디터가 죽습니다. 새 레벨은 템플릿에서 만듭니다(`jm_kit.preview.setup_level`).
- 화면이 이상하면(어두움 등) 그 레벨에서 조명을 더하며 고치지 말고 열린 레벨이 맞는지부터 확인합니다.

### 블루프린트·위젯

- 위젯 블루프린트를 C++로 고칠 때 새 위젯은 변수 여부와 관계없이 모두 `WidgetBP->OnVariableAdded(Name)`로 등록합니다. 빠지면 컴파일 ensure가 납니다.
- BP 기본값을 MCP `set_properties`로 CDO에 고친 뒤에는 `compile_blueprint` → 저장하고, 새로 배치한 인스턴스 값으로 확인합니다. 컴파일하지 않으면 새 인스턴스에 반영되지 않습니다.
- HUD나 창이 안 뜨면 맵의 GameMode가 프로젝트 C++ 게임 모드를 실제로 상속하는지 먼저 봅니다. 엔진 `GameModeBase`면 창 등록 코드가 돌지 않습니다.

### 캡처

- `EditorAppToolset.CaptureViewport`는 `captureTransform`·`annotations`를 비우지 말고 값으로 줍니다.
- 마커 미리보기 이름표는 디버그 캔버스로 그려 MCP `CaptureViewport`·`CaptureEditorImage`에 찍히지 않습니다. 확인은 `jm.MarkerPreview.Stats` 집계 로그로 합니다.

### 메시·머티리얼

- 보이는 메시의 충돌은 프로필을 `NoCollision`으로 바꿔서 끕니다. `set_collision_enabled`만 쓰면 PIE·맵 로드 때 다시 켜집니다.
- `MaterialEditingLibrary.delete_all_material_expressions`는 한 번에 일부만 지우므로 직접 부르지 않고 0이 될 때까지 반복하는 `jm_kit.material_graph.clear`를 씁니다. 남은 노드가 새 그래프와 섞입니다.

### 나이아가라

- 새 속성(`Particles.Scale`·`DecalSize`·`LightRadius` 등)을 쓰는 렌더러를 붙인 뒤에는 입력 식을 한 번 바꿔 다시 컴파일하게 합니다. 렌더러보다 먼저 컴파일된 속성은 안 쓰는 것으로 잘려, 오류 없이 기본값(크기 1배, 흰색)으로 그려집니다. 렌더러 데이터의 `bBindingExistsOnSource`가 false면 이 상태입니다.
- CPU 이미터의 HLSL 식에는 `smoothstep`을 쓸 수 없고, 변수 이름 바로 뒤에 `%`를 붙이면 이름으로 읽혀 실패합니다. `saturate`와 `fmod`로 씁니다.
- 데칼 렌더러의 `DecalSize`는 X가 투영 깊이입니다. 데칼 머티리얼은 `ParticleColor`·`DynamicParameter`를 받지 못하므로 진행률 같은 값은 `DecalColor`(= `Particles.Color`)의 채널로 넘깁니다.
- `HighResShot`으로 연속 촬영하면 기록이 게임 시간보다 훨씬 오래 걸립니다. `pp_rec_read`의 `running`이 false가 되고 `pp_probe`의 `time_s`가 앞 이펙트 수명만큼 지난 뒤 다음을 찍습니다. 빠지면 앞 이펙트가 다음 화면에 섞입니다.

### Cascade

- 모듈 값은 `KitTools.fx_inspect`의 `module_objects`로 모듈 이름을 찾아 `ObjectTools.set_properties`로 고칩니다. 분포 객체(`constant`·`min`·`max`)만 고치면 미리 구운 표가 그대로라 옛 값으로 재생되므로, 모듈의 `table` 값도 함께 고칩니다.

### UE Python

- Python `unreal.Rotator`의 위치 인자 순서는 (roll, pitch, yaw)이므로 이름으로 넘깁니다.
