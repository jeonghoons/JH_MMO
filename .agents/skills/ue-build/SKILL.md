---
name: ue-build
description: UE 클라이언트 C++를 고친 뒤 명령줄로 컴파일할 때 사용. 에디터가 켜져 있으면 저장·닫기·빌드·재실행·MCP 재연결까지 묻지 않고 직접 처리합니다.
---

# UE 클라이언트 빌드

에디터가 켜져 있으면 Live Coding 때문에 `Unable to build while Live Coding is active`로 빌드가 막힙니다. 에디터 닫기·빌드·재실행은 묻지 않고 Claude가 직접 합니다.

## 순서

1. `Get-Process UnrealEditor`로 에디터가 켜져 있는지 확인합니다. 없으면 묻지 않고 바로 4번(빌드)으로 갑니다.

   ```powershell
   Get-Process UnrealEditor -ErrorAction SilentlyContinue
   ```

2. 에디터가 켜져 있으면 MCP `AssetTools.save_assets([])`로 저장되지 않은 에셋을 모두 저장하고, MCP가 안 되면 사용자에게 저장 여부를 확인합니다.
3. 에디터는 `CloseMainWindow()`로 닫고 90초 안에 끝나지 않으면 `taskkill /PID <PID> /T /F`로 끕니다.

   ```powershell
   $p = Get-Process UnrealEditor; $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(90000)) { taskkill /PID $p.Id /T /F }
   ```

4. 빌드합니다. 새 모듈(UMG, AssetTools 등)이 필요하면 `UEClient/JM/Source/JM/JM.Build.cs`·`UEClient/JM/Source/JMEditorTools/JMEditorTools.Build.cs`를 먼저 고칩니다.

   ```text
   "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" JMEditor Win64 Development -Project="<저장소>\UEClient\JM\JM.uproject" -WaitMutex
   ```

5. 에디터는 Bash `run_in_background`로 다시 띄웁니다. `Start-Process`나 `cmd /c start`로 분리하면 세션 종료 훅이 정리하지 못합니다.

   ```bash
   "/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe" "<저장소>/UEClient/JM/JM.uproject"
   ```

6. 에디터를 다시 띄운 뒤 `curl -s -X POST http://127.0.0.1:8000/mcp`가 응답할 때까지 2초 간격으로 확인하고(보통 10~30초, 빌드 직후 첫 실행이 더 김) 바로 도구를 부릅니다. 첫 호출이 ECONNRESET이면 한 번만 다시 하고, `/mcp` 재연결은 필요 없습니다.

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
