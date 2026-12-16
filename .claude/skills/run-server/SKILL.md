---
name: run-server
description: GameServer를 빌드·실행하거나 종료할 때 사용(PIE 확인, 원시 소켓·DummyClient 봇 시험 준비). Debug 재빌드, Server/GameServer 작업 폴더, 백그라운드 실행, 끝난 뒤 종료까지.
---

# GameServer 빌드·실행

## 빌드 (PIE 전에는 Debug를 반드시 다시 빌드)

Release만 빌드하면 Debug exe가 옛 스키마로 남아 로그인이 `LOGIN_RESULT_SERVER_ERROR`로 실패한다(2026-10-30).

```
msbuild Server/GameServer/GameServer.vcxproj /p:Configuration=Debug /p:Platform=x64
```

출력은 `Server/Binaries/<구성>/`(exe·lib), 중간 파일은 `Server/Intermediate/<프로젝트>/<구성>/`(CC4a, `Server/Directory.Build.props` — `SolutionDir`도 여기서 정하므로 `/p:SolutionDir`는 필요 없다). 다른 프로젝트도 vcxproj를 직접 빌드한다(솔루션 대상 이름은 가상 폴더 때문에 `3_Tools\DummyClient` 꼴). `GameServerLib`(게임 서버 본체 lib)·`ServerCore`는 참조로 함께 빌드된다(SV2, D-367). 실행 중인 서버가 있으면 exe를 덮어쓰지 못하므로 먼저 종료한다.

## 실행

- 작업 폴더는 상관없다(CC4d, D-320) — 서버는 exe 위치의 두 단계 위(`Server/`)를 루트로 `Data/Config/ServerConfig.ini`(+ 같은 폴더의 `ServerConfig.local.ini`)를 읽고, 설정 `[Paths]`로 `Data/Map/<레벨>/`·`Common/DataTable`을 찾으며, 로그·`metrics.csv`는 `Server/Saved/`에 쓴다. 시작 로그의 `Paths.*` 줄로 실제 경로를 확인한다.
- `..\Binaries\Debug\GameServer.exe`를 **Bash `run_in_background`로** 띄운다(세션 종료 훅이 정리할 수 있게, `Start-Process` 분리 금지).
- SQL Server Express가 필요하다.
- 서버를 띄웠으면 사용자에게 알린다. 실행 중에는 사용자가 VS로 빌드할 때 "쓰기용으로 열 수 없습니다" 오류가 난다.

## 종료

서버는 저절로 꺼지지 않는다(DummyClient 봇은 기본 모드에서 `--duration` 뒤 종료). 해당 ROADMAP 항목이 끝나면(커밋 직후) 직접 종료한다.

- **정상 종료(CC3, D-330)**: 접속자의 마지막 저장까지 하고 끝내려면 표준 입력에 `quit` 한 줄(사람은 콘솔에서 Ctrl+C). 백그라운드로 띄울 때 표준 입력을 제어 파일에 이어 둔다: `: > ctl.txt; tail -f ctl.txt | GameServer.exe ... &` → `echo quit >> ctl.txt`(시험 스크립트는 `Tests/env.sh`의 `stop_server_quit <PID> <ctl>`). 로그에 `[Shutdown] 종료 완료`가 남고 코드 0.
- 저장이 필요 없거나 멈췄을 때: **내가 띄운 서버의 PID만** `taskkill /PID <PID> /T /F`(마지막 주기 저장 이후 진행은 사라짐). PID는 명령줄로 찾는다: `Get-CimInstance Win32_Process -Filter "Name='GameServer.exe'" | Select ProcessId, CommandLine`. 같은 작업 트리에서 다른 세션의 서버가 돌 수 있으므로 `/IM GameServer.exe`로 모두 끄지 않는다(D-341).
- Test 계정으로 PIE를 하려고 서버를 띄우면 `bash Server/Tests/lock.sh hold test-accounts "<목적>"`으로 시험 계정 잠금을 잡고, 끝나면 토큰으로 푼다(`AGENTS.md` 작업 절차 7).
