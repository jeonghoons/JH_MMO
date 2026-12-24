---
name: ue-build
description: UE 클라이언트 C++를 고친 뒤 명령줄로 컴파일할 때 사용. 에디터가 켜져 있으면 저장·닫기·빌드·재실행·MCP 재연결까지 묻지 않고 직접 처리합니다.
---

# UE 클라이언트 빌드

에디터가 켜져 있으면 Live Coding 때문에 `Unable to build while Live Coding is active`로 빌드가 막힙니다. 에디터 닫기·빌드·재실행은 묻지 않고 Claude가 직접 합니다.

## 순서

1. 에디터가 켜져 있는지, 어느 프로젝트를 열었는지 확인합니다. 켜진 에디터가 없으면 묻지 않고 바로 4번(빌드)으로 갑니다.

   ```powershell
   Get-CimInstance Win32_Process -Filter "Name='UnrealEditor.exe'" | Select-Object ProcessId, CommandLine
   ```

   - 닫는 것은 빌드할 `JM.uproject`를 연 에디터 하나뿐입니다. 다른 작업 트리나 다른 프로젝트를 연 에디터, 어느 프로젝트인지 알 수 없는 에디터는 닫지 않고 사용자에게 알립니다.
   - 닫기 전에 `ue-editor` 잠금을 잡고(내가 이미 잡았으면 그대로) 6번의 재연결까지 마친 뒤 풉니다. 다른 담당이 잡고 있으면 에디터를 저장하지도 닫지도 않고 사용자에게 알립니다. 잡는 법은 [AGENTS.md](../../../AGENTS.md#공유-실행-자원)에 있습니다.
2. 저장합니다. 먼저 아래를 확인하고, 내가 시연·시험용으로 세운 배치를 `pie-check` 스킬대로 치운 뒤 MCP `AssetTools.save_assets([])`로 저장되지 않은 에셋을 모두 저장합니다.
   - 내가 만들지 않은 저장 안 된 변경이 있으면 저장하지도 닫지도 않고 사용자에게 알립니다. MCP가 안 되면 사용자에게 저장 여부를 확인합니다.
   - 저장 명령은 PID가 아니라 MCP가 연결된 에디터로 갑니다. 에디터가 둘 이상 켜져 있고 MCP가 1번의 에디터에 연결됐는지 알 수 없으면 저장하지도 닫지도 않고 사용자에게 알립니다.
3. 1번에서 확인한 PID의 에디터를 `CloseMainWindow()`로 닫고 90초 안에 끝나지 않으면 `taskkill /PID <PID> /T /F`로 끕니다.

   ```powershell
   $p = Get-Process -Id <PID>; $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(90000)) { taskkill /PID $p.Id /T /F }
   ```

4. 빌드합니다. 새 모듈(UMG, AssetTools 등)이 필요하면 `UEClient/JM/Source/JM/JM.Build.cs`·`UEClient/JM/Source/JMEditorTools/JMEditorTools.Build.cs`를 먼저 고칩니다.

   ```text
   "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" JMEditor Win64 Development -Project="<저장소>\UEClient\JM\JM.uproject" -WaitMutex
   ```

5. 에디터는 Bash `run_in_background`로 다시 띄웁니다. 떼어 내지 않는 규칙은 [AGENTS.md](../../../AGENTS.md#공유-실행-자원)에 있습니다.

   ```bash
   "/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe" "<저장소>/UEClient/JM/JM.uproject"
   ```

6. 에디터를 다시 띄운 뒤 `curl -s -X POST http://127.0.0.1:8000/mcp`가 응답할 때까지 2초 간격으로 확인하고(보통 10~30초, 빌드 직후 첫 실행이 더 김) 도구를 부릅니다. 에디터가 둘 이상 켜져 있으면 2번처럼 연결된 에디터가 방금 띄운 것인지 먼저 확인하고, 알 수 없으면 도구를 부르지 않고 사용자에게 알립니다. 첫 호출이 ECONNRESET이면 한 번만 다시 하고, `/mcp` 재연결은 필요 없습니다.

## 함정

- 컴파일러 버전 판정은 MSVC 폴더 이름이 아니라 `cl.exe` ProductVersion 기준입니다.
  - UE 5.8은 MSVC 14.44.35210 이하를 금지하는데(`Windows_SDK.json` `BannedVisualCppVersions`) UBT는 폴더 이름이 아니라 `cl.exe` ProductVersion으로 판정합니다.
  - 이 PC의 MSVC 폴더 이름은 `VC\Tools\MSVC\14.44.35207`이지만 안의 `cl.exe`는 14.44.35228이라 VS 업데이트가 필요 없습니다. 폴더 이름만 보고 "VS 업데이트가 필요하다"고 판단하지 않습니다.
  - 컴파일러 버전은 `(Get-Item ...\cl.exe).VersionInfo.ProductVersion`으로 확인합니다.

    ```powershell
    (Get-Item "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe").VersionInfo.ProductVersion
    ```

- MSVC 툴셋 폴더 `VC/Tools/MSVC/14.44.35207`은 UE 클라이언트(UBT)와 서버(v143)가 함께 쓰는 유일한 툴셋이라 용량 확보를 위해 지우지 않습니다. 지우면 클라이언트·서버 빌드가 모두 깨집니다.
- 소스 인코딩(UTF-8·BOM)은 [UEClient/JM/AGENTS.md](../../../UEClient/JM/AGENTS.md)의 "빌드와 소스"를 봅니다.
- 서버·DummyClient 봇은 에디터와 무관하게 MSBuild로 빌드합니다(`run-server` 스킬).
