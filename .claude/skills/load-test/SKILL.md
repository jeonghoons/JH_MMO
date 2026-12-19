---
name: load-test
description: 회귀 시험·단위 시험·DummyClient 봇 부하 시험·원시 소켓 시험·드랍 롤 시험을 돌릴 때 사용. 실행기 위치, 서버 [Debug] 시험 키, 봇 인자, 측정 환경.
---

# 시험 실행

서버 빌드·실행·종료는 `run-server` 스킬. 시험용 설정은 커밋하지 않는 `Server/Data/Config/ServerConfig.local.ini`나 `--config <경로>`로 줍니다. 실행기 사용법은 `Server/Tests/README.md`.

## 실행기

- 회귀: `bash Server/Tests/Integration/regress.sh [묶음...]` — 끝나면 Test1~4를 고정 상태로 되돌립니다. 돌리기 전에 계정 상태를 조회해 둡니다.
- 단위: `Server/Binaries/<구성>/ServerUnitTests.exe`
- 짧은 부하: `bash Server/Tests/Load/load.sh hunt_200 200 50 75 "--profile hunt"` → `python -I -X utf8 Server/Tests/Load/summarize_load.py <결과 폴더> 200`
- 경로는 `Server/Tests/env.sh` 한 곳, 결과는 git 밖 `Server/PerfResults/`.
- 원시 소켓 공용 모듈은 `Server/Tests/Integration/lib/movekit.py`입니다.
- 드랍 롤: `GameServer.exe --roll-drops <횟수>` (DB·포트를 열지 않음)
- 한글 주석이 있는 `.sql`은 `sqlcmd ... -f 65001`로 실행합니다(빠지면 다음 줄 문장이 조용히 빠질 수 있음).

## `[Debug]` 시험 키

- `AllowDummyLogin=true` — 봇(`is_dummy`) 로그인에 필요합니다. 새 시험 스크립트에도 넣습니다.
- `BotAccountPrefix=bot_` — 계정 봇(`bot_0`~`bot_4999`, 생성 `python -I Server/Tests/Load/make_bot_accounts.py`)
- `DummyRoom=town|field|split|spread`, `DummySpawnZone=x,y,r[,n];...` — 봇 첫 배치
- `ViewAudit=true` — 시야 목록 전수 검사(부하 측정 때는 끔)
- `DbSaveDelayMs`, `DbItemFailEvery`, `MoveHandoffDelayMs` — DB 지연·실패·Room 이동 지연 시험
- `PortalNoRange=true`, `DevCommands=true`

## 봇 인자 (DummyClient)

- 로그인: `--login account [--account-start N]`, 프로필 `--profile idle|move|turn|chat|hunt|loot|trade|auction` 또는 `--mix a=..,b=..`(합 100)
- 기능: `--party-size`·`--party-churn-sec`, `--dungeon`·`--dungeon-stay-sec`, `--shop-interval`, `--portal-interval`, `--give-gear`, `--town-wander`
- 출력: `--out <경로>.csv` (옆에 `.summary.csv`), 내비 `--nav-dir`, 데이터 `--data-dir`

## 측정 환경

- 성능 수치는 전원 계획 "고성능"(`powercfg //setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c`)에서 재고, 끝나면 "균형 조정"(`381b4222-f694-41f0-9685-ff5bb260df2e`)으로 되돌립니다. 실행기에 `trap`을 둡니다.
- 다른 PC 봇은 `Tools/BotPack/make_botpack.ps1`로 만든 zip을 사용자가 옮깁니다.

## 읽는 법

- 접속이 모두 끝난 뒤 0이어야 하는 지표(`roomMove` 뒤 셋, `dungeon now`, `party` 앞 셋, `auction dbInFlight`, `quest inflight`, `login forced`, `world roster`)가 남으면 정리 경로가 빠진 것입니다.
- 사냥 봇의 공격 거부가 많은 것과 이동 보정 `move(speed)` 증가는 정상입니다.
