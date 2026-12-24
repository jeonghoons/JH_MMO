---
name: run-server
description: GameServer를 빌드·실행·종료할 때 사용(PIE 확인, 원시 소켓·봇 시험 준비). 빌드 명령, 백그라운드 실행, 정상 종료와 강제 종료, 시험 계정 잠금.
---

# GameServer 빌드·실행·종료

시험 계정 잠금과 남의 서버를 끄지 않는 규칙은 [AGENTS.md](../../../AGENTS.md)의 "공유 실행 자원"에 있습니다.

## 빌드

1. 실행 중인 서버가 있으면 exe를 덮어쓰지 못하므로 빌드 전에 먼저 끕니다(내가 띄운 서버만).
2. 서버를 빌드합니다. PIE 전에는 Debug를 다시 빌드합니다. Release만 빌드하면 Debug exe가 옛 코드로 남아 스키마 버전이 맞지 않아 시작하지 못하거나 옛 동작으로 돕니다.

   ```bash
   MSB="$("/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" -latest -find 'MSBuild\**\Bin\MSBuild.exe')"
   "$MSB" Server/GameServer/GameServer.vcxproj -p:Configuration=Debug -p:Platform=x64 -m -v:m
   ```

- Git Bash에는 `msbuild`가 PATH에 없어 `vswhere`로 경로를 찾습니다. 스위치는 `-p:`로 씁니다. `/p:`는 Git Bash가 경로로 바꿔 `p:`가 되어 "프로젝트를 하나만 지정할 수 있습니다"(MSB1008)로 실패합니다.
- 빌드 끝에 나오는 `'pwsh.exe'은(는) 내부 또는 외부 명령…` 한 줄은 vcpkg가 시스템 PowerShell로 넘어가는 안내라 무시합니다.
- 출력은 `Server/Binaries/<구성>/`, 중간 파일은 `Server/Intermediate/<프로젝트>/<구성>/`입니다. `Server/Directory.Build.props`가 `SolutionDir`도 정하므로 `-p:SolutionDir`는 필요 없습니다.
- 다른 프로젝트도 vcxproj를 직접 빌드합니다. 솔루션 대상 이름은 가상 폴더 때문에 `3_Tools\DummyClient` 꼴입니다. `GameServerLib`·`ServerCore`는 참조로 함께 빌드됩니다.

## 실행

1. 서버 실행에는 SQL Server Express가 필요합니다.
2. 오래 도는 프로세스(서버·봇·에디터)는 Bash·PowerShell 도구의 `run_in_background`로 띄우고, `GameServer.exe`는 Bash로 띄웁니다. 떼어 내지 않는 규칙은 [AGENTS.md](../../../AGENTS.md#공유-실행-자원)에 있습니다.
   - 백그라운드로 띄울 때는 정상 종료할 수 있게 표준 입력을 제어 파일에 이어 둡니다.

   ```bash
   : > Server/Saved/ctl.txt; tail -f Server/Saved/ctl.txt | Server/Binaries/Debug/GameServer.exe
   ```

3. 서버는 exe 위치의 두 단계 위(`Server/`)를 루트로 설정을 읽으므로 작업 폴더는 무관합니다. 시작 로그의 `Paths.*` 줄로 실제 경로를 확인합니다.
4. 서버를 띄웠으면 사용자에게 알립니다. 실행 중에는 사용자가 VS로 빌드할 때 '쓰기용으로 열 수 없습니다' 오류가 납니다.

## 종료

서버는 저절로 꺼지지 않으므로 해당 ROADMAP 항목이 끝나면(커밋 직후) 직접 끕니다. 봇은 기본 모드에서 `--duration` 뒤 끝납니다.

- 정상 종료는 표준 입력에 `quit` 한 줄(사람은 Ctrl+C)입니다. 백그라운드로 띄웠으면 제어 파일에 `quit`을 씁니다(시험 스크립트는 `Server/Tests/env.sh`의 `stop_server_quit`). 프로세스가 끝나면 로그에 `[Shutdown] 종료 완료`가 남고 종료 코드 0입니다.
  - 저장까지 끝났는지는 `전원 정리·저장 완료` 줄로 봅니다. 대기 시한(`ShutdownWaitSec`)을 넘겨도 `종료 완료`와 종료 코드 0은 같으므로, `안에 끝나지 않은 일이 남은 채 종료합니다`나 `퇴장 저장을 포기합니다` 오류가 없는지 함께 봅니다.

  ```bash
  echo quit >> Server/Saved/ctl.txt
  ```

  서버가 끝난 뒤에도 `tail -f`는 다음 쓰기 전까지 남아 백그라운드 작업이 닫히지 않으므로, 종료 완료를 확인한 뒤 제어 파일에 빈 줄을 한 번 더 씁니다(`echo >> Server/Saved/ctl.txt`).

- 저장이 필요 없거나 서버가 멈췄을 때는 내가 띄운 서버의 PID만 `taskkill /PID <PID> /T /F`로 끕니다(아직 저장하지 못한 레벨·경험치·HP 같은 진행은 사라지고, DB에 확정된 아이템·골드는 남음). `/IM GameServer.exe`로 모두 끄지 않습니다.
- PID는 `Get-CimInstance Win32_Process -Filter "Name='GameServer.exe'"`의 `CommandLine`으로 찾습니다.

  ```powershell
  Get-CimInstance Win32_Process -Filter "Name='GameServer.exe'" | Select-Object ProcessId, CommandLine
  taskkill /PID <PID> /T /F
  ```

## 시험 계정 잠금

Test 계정으로 PIE를 하려고 서버를 띄우면 시험 계정 잠금(`test-accounts`)을 잡고 끝나면 풉니다. 잠금 규칙은 [AGENTS.md](../../../AGENTS.md#공유-실행-자원)에 있습니다.

```bash
JH_LOCK_OWNER="<에이전트> <작업 이름>" bash Server/Tests/lock.sh hold test-accounts "<목적>"
bash Server/Tests/lock.sh release test-accounts <토큰>
```
