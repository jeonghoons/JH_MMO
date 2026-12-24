# 시험

서버·클라이언트 시험의 종류, 완료 기준과 성능 합격선, 시험 계정, PIE 확인 기준을 다룹니다.

실행 절차는 스킬에 있습니다. 회귀·단위·부하 시험은 `load-test`, 서버 빌드·실행·종료는 `run-server`, PIE 확인은 `pie-check` 스킬을 따릅니다. 시험 계정 잠금 같은 공유 자원 규칙은 [AGENTS.md](../../AGENTS.md#공유-실행-자원), 서버 정리 경로와 지표의 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#정리-지표)에 있습니다.

## 시험 종류

- `Server/Tests`는 서버가 맞게 동작하는지(통합·단위 시험)와 많이 몰려도 버티는지(부하 시험)를 확인하는 곳입니다.
- `Server/Tests/env.sh`에 서버·봇 exe, 실행 폴더, 설정 원본, `metrics.csv`, DataTable, 결과 폴더 경로가 있습니다. 저장소 구조가 바뀌면 이 파일만 고칩니다.
- 시험 결과는 git 제외 폴더 `Server/PerfResults/<날짜_시각>_<실행기 이름>/`(`_regress`·`_load` 등)에 쌓이고, 다른 곳에 두려면 `OUT=<폴더>`를 줍니다.
- 시험 실행기는 서버를 강제 종료하지 않고 표준 입력 `quit`으로 끕니다(`Server/Tests/env.sh`의 `stop_own_server`). 그래야 정상 종료 경로도 매번 시험됩니다.

### 통합 시험

- `Server/Tests/Integration/`은 서버를 띄워 Python 원시 소켓으로 붙는 각본 시나리오입니다(Test1~4 계정, 검사마다 PASS/FAIL, DB 값 대조).
- `regress.sh` 묶음은 `growth_main`·`growth_err`·`auction_plain`·`auction_race`·`raw`·`net`·`login`과 정상 종료 `shutdown`입니다. 묶음별 기대 PASS 수는 `regress.sh`의 `WANT`가 정합니다.
- 회귀의 `auction_*`·`raw`·`net`·`login` 묶음은 개발 서버 기본 포트 8888을 씁니다. 묶음마다 포트가 비어 있는지 보고 차 있으면 그 묶음을 실패로 세며, 남의 서버는 끄지 않습니다.
- `monster_ai.sh`는 몬스터 AI 시험입니다. Test 계정을 사냥터 지정 위치에 바로 넣고, 숲에는 1006만 두고 숲 우두머리 자리에 사제(1008)를 세운 데이터 사본을 씁니다.
- `boss.sh`는 보스 전투 시험입니다. `DevCommands=true`와 숲 일반 몬스터를 뺀 데이터 사본으로, 숲 보스 자리를 1003과 1005로 바꿔 두 번 돌립니다.
- 시험 클라이언트는 직선으로만 걷습니다. 마을 소품이나 스폰 구역을 옮기면 `NavGenerator --query`의 `move`로 `scenarios/`의 고정 경로(`move_test.py`의 `ROUTE_101`, `quest_test.py`의 `route_to_quest_npc`)와 사냥 자리(`party_test.py`의 `HUNT`)를 확인합니다. 시작 자리가 최대 4.5m 흩어지므로 흩어진 자리에서도 질의합니다. 빠지면 "포털까지 걷지 못함"으로 가끔씩만 실패합니다.
- 동시 요청·끊김·DB 실패 시나리오는 시험 전후 DB의 골드·아이템 합계를 대조해 복사·소실이 없는지 자동으로 판정합니다.

### 단위 시험과 CI

- DB·`DataManager`가 필요한 코드는 단위 시험 대상이 아니고 회귀(`Server/Tests/Integration`)가 맡습니다.
- 단위 시험에서 protected 상태가 필요하면 시험용 파생 클래스로 넣습니다.
- CI(`.github/workflows/server-ci.yml`)는 서버·프로토콜 경로가 바뀐 `Jeonghoon`·`main` 푸시와 `main` PR에서 Release 빌드와 단위 시험을 돌립니다.
- 회귀·부하 시험은 DB와 시험 계정이 필요해 로컬에서만 돌립니다.

### 부하 시험

- DummyClient 기본은 창 없는 부하 모드(5초 CSV·요약)이고, `--view`는 OpenGL 창 모드입니다.
- 아이템·골드·거래·경매·상점·퀘스트 시험은 개별 계정 봇(`--login account`, `bot_` 계정)으로 합니다. 더미 봇은 전원이 DB 한 행이라 이 요청이 경매 조회를 빼고 모두 기능별 `*_NOT_ALLOWED`로 거부됩니다.
- 다른 PC에서 봇을 붙이는 설정은 [Docs/Server/Architecture.md](../Server/Architecture.md#설정)에 있습니다.

### 시나리오를 쓸 때

- 시야·검증 작업은 "보여야 하는 경우"와 "보이면 안 되는 경우"를 둘 다 시험합니다. 한쪽만 보면 항상 통과하는 검사를 못 잡습니다.
- 배회하는 몬스터에게 걸어가 때리는 시나리오는 조금씩 끊어 다시 겨누고, 피해가 올 때까지 다시 때립니다. 배회 속도(400)가 시험 걷기(`movekit.walk_to` 380)보다 빨라 한 번에 걸어가면 `ATTACK_RESULT_TOO_FAR`로 거부됩니다.

## 완료 기준

### 서버

- 서버 기능 항목은 각 항목의 완료 기준에 더해 오류 시험(비정상 입력, 중간 접속 해제, 중복·상태 불일치 요청)과 200명 짧은 부하 램프를 통과해야 완료입니다. 설계 문서·UI·산출물 항목에는 이 기준을 적용하지 않습니다.
- 서버 코드 항목의 공통 완료 기준은 아래를 모두 통과하는 것입니다. 회귀를 돌리기 전에는 아래 "시험 계정"대로 Test1~4 상태를 조회해 둡니다.
  - Debug·Release 빌드
  - 회귀 전부
  - 정상 종료 `shutdown` 묶음 전부
  - 단위 시험 전부(`ServerUnitTests.exe`)
  - 200명 짧은 램프(`Server/Tests/Load/load.sh hunt_200 200 50 75 "--profile hunt"`)

### 클라이언트와 PIE 확인

- 클라이언트 항목의 완료 기준은 `ue-build` 통과, Claude PIE 확인, 마지막에 사용자 PIE입니다.
  - Claude PIE 확인은 서버가 필요한 기능이면 Test 계정 2인으로, 애니메이션·외형·이펙트면 `TestLevel`에서 합니다.
- 클라이언트 작업이라도 서버가 읽는 데이터가 바뀌면 클라이언트 공통 기준에 서버 재시작과 회귀를 더합니다.

## 성능 합격선

- 서버 합격선은 틱 지연 p99 20ms 이하, 핑 p99 50ms 이하, 서버 CPU 90% 이하입니다.
- 클라이언트 합격선은 20명이 보이는 화면에서 평균 60fps 이상, 하위 1% 45fps 이상입니다. 측정 조건은 PIE 1920×1080, 수직 동기 끔, 30초 구간입니다.
- 서버와 봇을 한 PC에서 돌린 측정이면 결과에 그 사실을 밝힙니다. 봇이 CPU를 나눠 써서 서버 수치가 나쁘게 나올 수 있습니다.
- 성능 측정은 전원 계획 "고성능"에서 합니다. "균형 조정"은 틱 지연을 부풀립니다.

### 지표 읽기

- `metrics.csv`(`[Paths] SavedDir`)의 `run_id`는 로그 파일 이름의 시작 시각입니다. 열 구성이 바뀌면 서버가 옛 파일을 `metrics_old_<이번 실행의 run_id>.csv`로 옮기고 새로 씁니다.
- 틱 지연이 크면 `tickSplit`(타이머 늦음·큐 대기·넣을 때 앞에 쌓인 작업 수·직전 틱 이후 받은 이동 수)부터 봅니다.
- 로그인 지연은 `loginMs`(`CS_LOGIN` → `SC_LOGIN` 전체)와 `dbWait`(모든 DB 작업의 큐 대기)로 봅니다. 몰린 로그인은 DB 큐에서 기다립니다.
- 지표 `sessions`는 `Disconnect` 순간 줄어드므로, 끊긴 세션이 실제로 사라졌는지는 `sessionObjs`(바닥은 1, Listener가 다음 접속용을 미리 만듦)·핸들 수·`sendQ`로 봅니다.

## 정리 지표

- 접속이 모두 끝난 뒤에는 정리 지표가 0이거나 서로 같아야 하고, 어긋나면 정리 경로가 빠진 것입니다. `world`·`roomMove`·`party`·`roomsAlive`·`dungeon`의 기준은 [Server/AGENTS.md](../../Server/AGENTS.md#정리-지표)에 있고, 그 밖의 지표는 아래와 같습니다.
- 접속이 모두 끝난 뒤 `[metrics]` `login`의 `forced`(정리 신호가 오지 않아 접속 목록에서 강제로 뺀 횟수)는 0이어야 합니다.
- 접속이 모두 끝난 뒤 `[metrics]` `auction`의 `dbInFlight`가 0이 아니면 `TryBeginDbWork`·`EndDbWork` 짝이 빠진 경로가 있는 것입니다. `listings`는 DB의 판매 중 등록 수와 같아야 합니다.
- 접속이 모두 끝난 뒤 `[metrics]` `quest`의 `inflight`는 0이어야 합니다. 0이 아니면 퀘스트 저장 정리 경로가 빠진 것입니다.

## 시험 계정

- Test1~Test4의 체형은 홀수 번호가 남성(`PLAYER_TYPE_MALE`), 짝수 번호가 여성(`PLAYER_TYPE_FEMALE`)입니다.
- 원시 소켓·기능 시험도 [AGENTS.md](../../AGENTS.md#공유-실행-자원)의 고정 계정 규칙을 따릅니다. Test1~Test4가 아닌 계정을 쓰는 예외는 부하 시험 봇 계정(`bot_*`·`fem_*`·더미 로그인)과 가입 시험의 고정 계정 `SignupProbe`입니다.
- `Server/Tests/`의 시험 실행기는 필요한 잠금(`test-accounts`·`runner-ports`)을 `env.sh`의 `acquire_lock`으로 스스로 잡고 끝날 때 풉니다. 다른 담당이 잡고 있으면 시작하지 않습니다.
- `Server/Tests/Integration/`의 실행기(`regress.sh`·`monster_ai.sh`·`boss.sh`·`quest.sh`·`pack_size.sh`)는 시작 전과 끝난 뒤 Test1~4를 `sql/restore_accounts.sql`의 고정 상태로 되돌립니다. 돌리기 전에 계정 상태를 조회해 두고, 끝나면 되살릴지 사용자에게 묻습니다. 빠지면 PIE용으로 쌓아 둔 장비·레벨·퀘스트가 사라집니다.
- 실행기 없이 Test 계정으로 시험할 때는 계정 상태(인벤토리·장착)가 앞 시험의 영향을 받았는지 먼저 보고 필요하면 맞춥니다. 실행기는 시작 전에 고정 상태로 되돌리므로 따로 맞추지 않습니다.
- 낮은 레벨의 시험 계정으로 던전을 확인할 때는 개발 지급(`CS_DEV_GIVE`, `[Debug] DevCommands=true`)으로 경험치와 장비를 맞춥니다.
- Test 계정에 `ItemTable`의 모든 종류가 필요하면 서버를 `[Debug] DevCommands=true`로 띄우고 `python -I -X utf8 Server/Tests/Integration/tools/fill_items.py Test1 Test2 Test3 Test4`로 채웁니다.
  - 가진 것은 건너뛰고 장비는 1개, 쌓이는 아이템은 `MaxStack`까지 채웁니다.
  - 이 스크립트는 잠금을 잡지 않으므로 `test-accounts`를 손으로 잡고, 통합 실행기를 돌린 뒤에는 다시 채웁니다.
