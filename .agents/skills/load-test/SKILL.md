---
name: load-test
description: 회귀·단위·DummyClient 봇 부하·원시 소켓·드랍 롤 시험을 돌릴 때 사용. 실행기, 서버 [Debug] 시험 키, 봇 인자, 측정 환경, 지표 읽는 법.
---

# 시험 실행

시험 계정과 공유 자원 잠금 규칙은 [AGENTS.md](../../../AGENTS.md)의 "공유 실행 자원", 시험 기준은 [Docs/QA/Testing.md](../../../Docs/QA/Testing.md)에 있습니다. 서버를 띄우고 끄는 법은 `run-server` 스킬에 있습니다.

## 공통

- 시험용 설정은 커밋하지 않는 `Server/Data/Config/ServerConfig.local.ini`나 `--config <경로>`로 줍니다.
- 시험 경로는 `Server/Tests/env.sh` 한 곳에서 정하고, 결과는 git 밖 `Server/PerfResults/`에 쌓입니다.

## 회귀

1. 실행기는 끝나면 Test1~4를 고정 상태로 되돌리므로, 돌리기 전에 `Server/Tests/Integration/sql/restore_accounts.sql`이 덮는 표를 모두 조회해 둡니다.
   - `Player_Info`(Level·Exp·Hp·Gold)
   - `Player_Item`(ItemId·Count·Location·EquipSlot·BagSlot)
   - `Player_Quest`, `Player_QuickSlot`, `Player_Mail`
   - 판매 중 `Auction_Listing`
2. 회귀를 돌립니다.

   ```bash
   bash Server/Tests/Integration/regress.sh [묶음...]
   ```

## 단위

- 단위 시험은 `Server/Binaries/<구성>/ServerUnitTests.exe`를 실행합니다.

## 봇 부하

- `load.sh`는 Release `GameServer.exe`·`DummyClient.exe`를 쓰므로 먼저 두 프로젝트를 Release로 빌드합니다(`run-server` 스킬의 빌드 명령에서 `-p:Configuration=Release`). 빠지면 옛 코드를 잽니다. 다른 exe는 `SERVER_EXE=`·`BOT_EXE=`로 줍니다.

1. 짧은 부하를 돌리고 결과 폴더(`Server/PerfResults/<날짜_시각>_load/hunt_200/`)를 요약합니다.

   ```bash
   bash Server/Tests/Load/load.sh hunt_200 200 50 75 "--profile hunt"
   python -I -X utf8 Server/Tests/Load/summarize_load.py <결과 폴더> 200
   ```

- 봇도 채널 자동 배정(`WorldTable.ChannelCapacity` 500)을 따르므로, 한 채널에 몰아넣는 부하 시험은 정원을 올린 표 사본을 `JH_DATA_DIR`로 지정해서 합니다.
  - `load.sh`로 돌릴 때는 `DATA=<사본 폴더>`로 줍니다. `load.sh`는 이 값만 `JH_DATA_DIR`에 넣고, 없으면 `JH_DATA_DIR`을 지웁니다.
- 다른 PC 봇은 `Tools/BotPack/make_botpack.ps1`로 만든 zip을 사용자가 옮깁니다.

## 원시 소켓

- 원시 소켓 공용 모듈은 `Server/Tests/Integration/lib/movekit.py`입니다.
- 더미 로그인 봇(`is_dummy`)이 잡은 몬스터의 드랍은 소유권이 없으므로 파티 공유 줍기는 원시 소켓 시험으로 확인합니다. 계정 봇(`BotAccountPrefix`)의 드랍에는 소유권이 붙습니다.

## 드랍 롤

드랍 빈도 확인은 `GameServer.exe --roll-drops <횟수>`로 합니다. DataTable만 읽어 몬스터마다 굴린 결과(행별 비율·평균 수량)를 로그에 남기고 끝나며 DB·포트를 열지 않습니다. 값을 바꾼 표 사본은 `JH_DATA_DIR`로 지정합니다.

```bash
Server/Binaries/<구성>/GameServer.exe --roll-drops <횟수>
```

## `[Debug]` 시험 키

- `AllowDummyLogin=true`는 봇(`is_dummy`) 로그인에 필요하므로 새 시험 스크립트의 설정 사본에도 넣습니다.
- `BotAccountPrefix=bot_`는 계정 봇(`bot_0`~`bot_4999`)용이고, 계정은 `Server/Tests/Load/make_bot_accounts.py`로 만듭니다.
- `DummyRoom=town|field|split|spread`와 `DummySpawnZone=x,y,r[,n];...`는 봇 첫 배치를 정합니다.
- `ViewAudit=true`는 시야 목록을 전수 검사하므로 부하 측정 때는 끕니다.
- `DbSaveDelayMs`, `DbItemFailEvery`, `MoveHandoffDelayMs`는 DB 지연·실패·Room 이동 지연 시험에 씁니다.
- `PortalNoRange=true`, `DevCommands=true`

## 봇 인자(DummyClient)

- 로그인은 `--login account [--account-start N]`, 프로필은 `--profile idle|move|turn|chat|hunt|loot|trade|auction` 또는 `--mix a=..,b=..`(합 100)로 줍니다.
- 기능 인자는 `--party-size`, `--party-churn-sec`, `--dungeon`, `--dungeon-stay-sec`, `--shop-interval`, `--portal-interval`, `--give-gear`, `--town-wander`입니다.
- 출력은 `--out <경로>.csv`(옆에 `.summary.csv`), 내비는 `--nav-dir`, 데이터는 `--data-dir`로 줍니다.

## 측정 환경

- 성능 수치는 전원 계획 '고성능'에서 재고 끝나면 '균형 조정'으로 되돌립니다. 측정 실행기에는 `Server/Tests/Load/login.sh`처럼 `trap`으로 되돌림을 겁니다.

  ```bash
  powercfg //setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c   # 고성능
  powercfg //setactive 381b4222-f694-41f0-9685-ff5bb260df2e   # 균형 조정
  ```

## 지표 읽는 법

- 접속이 모두 끝난 뒤 로그의 `[metrics]` 줄에서 정리 지표를 봅니다. 0이어야 할 값이 남거나 같아야 할 값이 다르면 정리 경로가 빠진 것이고, 지표별 기준은 [Server/AGENTS.md](../../../Server/AGENTS.md#정리-지표)와 [Docs/QA/Testing.md](../../../Docs/QA/Testing.md#정리-지표)에 있습니다.
- 사냥 봇의 공격 거부가 많은 것과 이동 보정 `move(speed)` 증가는 정상입니다.

## 함정

- 한글 주석이 있는 `.sql`은 `sqlcmd`에 `-f 65001`을 붙여 실행합니다. 빠지면 다음 줄 문장이 조용히 빠질 수 있습니다.
