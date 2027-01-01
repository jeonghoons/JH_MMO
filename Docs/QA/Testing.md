# 시험

서버·클라이언트 시험의 종류, 완료 기준과 성능 합격선, 시험 계정, PIE 확인 기준을 다룹니다.

실행 절차는 스킬에 있습니다. 회귀·단위·부하 시험은 `load-test`, 서버 빌드·실행·종료는 `run-server`, PIE 확인은 `pie-check` 스킬을 따릅니다. 시험 계정 잠금 같은 공유 자원 규칙은 [AGENTS.md](../../AGENTS.md#공유-실행-자원)에 있습니다.

## 시험 종류

- `Server/Tests`는 서버가 맞게 동작하는지(통합·단위 시험)와 많이 몰려도 버티는지(부하 시험)를 확인하는 곳입니다.
- `Server/Tests/env.sh`에 서버·봇 exe, 실행 폴더, 설정 원본, `metrics.csv`, DataTable, 결과 폴더 경로가 있습니다. 저장소 구조가 바뀌면 이 파일만 고칩니다.
- 시험 결과는 git 제외 폴더 `Server/PerfResults/<날짜_시각>_<실행기 이름>/`(`_regress`·`_load` 등)에 쌓이고, 다른 곳에 두려면 `OUT=<폴더>`를 줍니다.
- 시험 실행기는 서버를 먼저 표준 입력 `quit`으로 끕니다(`Server/Tests/env.sh`의 `stop_own_server`). 그래야 정상 종료 경로도 매번 시험됩니다. 기한(40초) 안에 끝나지 않으면 자기가 띄운 서버만 강제로 끄고 그 시험을 실패로 셉니다. 회귀의 `shutdown` 묶음은 시나리오가 직접 `quit`을 보내고 자기 시한으로 판정합니다.

### 통합 시험

- `Server/Tests/Integration/`은 서버를 띄워 Python 원시 소켓으로 붙는 각본 시나리오입니다(Test1~4 계정, 검사마다 PASS/FAIL, DB 값 대조).
- 실행기(측정용 `pack_size.sh` 제외)는 시나리오의 PASS 수가 실행기에 적힌 기대 수(`WANT`)와 같아야 통과로 봅니다. FAIL 줄이 없다는 것만 보면 시나리오가 시작하다 죽거나 검사를 건너뛰어도 통과로 나옵니다. 검사를 더하거나 빼면 `WANT`도 고칩니다.
- `regress.sh` 묶음은 `growth_main`·`growth_err`·`auction_plain`·`auction_race`·`read_err`·`raw`·`guard`·`cut`·`net`·`move_batch`·`login`·`db_busy`와 서버를 직접 띄우는 `exp_save`(경험치 저장)·`shutdown`(정상 종료)입니다.
- 회귀의 `auction_*`·`read_err`·`raw`·`guard`·`cut`·`net`·`login`·`db_busy` 묶음은 개발 서버 기본 포트 8888을 씁니다. 묶음마다 포트가 비어 있는지 보고 차 있으면 그 묶음을 실패로 세며, 남의 서버는 끄지 않습니다.
- `guard`는 이동 검증과 추방 시험입니다(네트워크 막힘, 시계 조작, 벽 나눠 통과, 추방, 대량 전송, 계정 정지). `raw`는 일부러 과속하는 각본이 있어 추방을 끄고(`MoveKick=false`) 돌립니다.
- `db_busy`는 DB 줄이 밀렸을 때의 시험입니다. DB 스레드를 하나로 줄이고 작업을 3초씩 늦춘 서버에서, 새 요청·로그인·가입은 바로 거부되고 이미 확정한 거래는 성사되는지, 줄이 풀리면 다시 받는지를 봅니다.
- 실제 DB를 건드리지 않고 돌리려면 `python -I -X utf8 Server/Tests/make_test_db.py GameServer_<이름>`으로 시험 DB를 만들고 `JH_TEST_DB=GameServer_<이름>`을 붙입니다.
- `monster_ai.sh`는 몬스터 AI 시험입니다. Test 계정을 사냥터 지정 위치에 바로 넣고, 숲에는 1006만 두고 숲 우두머리 자리에 사제(1008)를 세운 데이터 사본을 씁니다. 여러 마리에게 맞는 동안 누른 공격이 거부되지 않는지도 봅니다.
- `wall_shot.sh`는 벽 너머 공격 시험입니다. 화살비와 몬스터 원거리 공격이 벽(내비메시가 끊긴 곳)을 뚫지 않는지, 가리지 않으면 맞는지, 활 기본 공격은 서버가 사거리만 보는지를 봅니다. 활이 가려진 몬스터를 대상으로 잡지 않는 것은 클라이언트가 하므로 PIE로 봅니다. 벽인지는 `NavGenerator --query`의 `ray`로 시험이 스스로 확인합니다.
- `trade.sh`는 개인 거래 확정 시험입니다. 거래 뒤 두 사람의 화면·DB·`Trade_Log`·재접속 결과가 같은지와, 롤백 때 아무것도 바뀌지 않는지를 봅니다. `speed` 묶음은 거래의 DB 실행 시간을 재며, 전원 관리 옵션을 고성능으로 두고 봐야 합니다. 균형 조정이면 CPU 절전 때문에 같은 쿼리도 4ms에서 20ms까지 흔들립니다.
- `boss.sh`는 보스 전투 시험입니다. `DevCommands=true`와 숲 일반 몬스터를 뺀 데이터 사본으로, 숲 보스 자리를 1003과 1005로 바꿔 두 번 돌립니다. 대상이 끊겨 보스가 복귀할 때 경고 취소가 경고 시간 안에 오는지도 봅니다.
- 시험 클라이언트는 직선으로만 걷습니다. 마을 소품이나 스폰 구역을 옮기면 `NavGenerator --query`의 `move`로 `scenarios/`의 고정 경로(`move_test.py`의 `ROUTE_101`, `quest_test.py`의 `route_to_quest_npc`, `auction_test.py`의 `route_to_npc`, 던전 길은 `dg4_test.py`의 `ROUTE`)와 사냥 자리(`party_test.py`의 `HUNT`)를 확인합니다. 시작 자리는 시작 지점에서 반경 3m(걷는 자리로 보정되면 최대 4m)로 흩어지므로 흩어진 자리에서도 질의합니다. 시험이 받아들이는 상한은 4.5m입니다. 빠지면 "포털까지 걷지 못함"으로 가끔씩만 실패합니다.
- Room 이동·던전·경매·퀘스트 시나리오는 시험 전후 DB의 골드·아이템 합계를 대조해 복사·소실이 없는지 자동으로 판정합니다. 로그인·정상 종료 시험은 합계를 보지 않고 연결·응답 패킷·저장된 값을 확인합니다.

### 단위 시험과 CI

- 단위 시험으로 볼 코드와 회귀에 맡길 코드의 구분, 단위 시험을 쓰는 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#빌드와-프로젝트-구성)에 있습니다.
- CI(`.github/workflows/server-ci.yml`)는 서버·프로토콜 경로가 바뀐 `Jeonghoon`·`main` 푸시와 `main` PR에서 Release 빌드와 단위 시험을 돌립니다.
- 회귀·부하 시험은 DB와 시험 계정이 필요해 로컬에서만 돌립니다.

### 부하 시험

- DummyClient 기본은 창 없는 부하 모드(5초 CSV·요약)이고, `--view`는 OpenGL 창 모드입니다.
- Release 빌드 후 `python -I Server/Tests/Load/test_load_report.py`로 입장 판정과 서버 계측을 점검합니다. 임시 포트에서 로그인과 입장 응답만 돌려주므로 DB와 게임 서버가 필요 없습니다.
- 봇 실행 성공은 목표 전원이 자기 캐릭터의 시작 위치를 받고 종료 직전까지 접속을 유지했음을 뜻합니다. `--chaos`는 의도한 끊김을 허용하므로 전원 입장까지만 요구합니다. 접속 실패·로그인 포기·프로토콜 오류·송신 누락도 실패입니다. 실행 성공과 [성능 합격선](#성능-합격선)은 따로 확인합니다.
- 같은 PC에서 127.0.0.1로 접속하면 해당 포트를 연 서버의 실행 파일 이름(`--server-proc`, 기본 `GameServer.exe`)과 프로세스 번호를 확인합니다. 원격이거나 확인할 수 없는 자원 수치는 CSV에서 비웁니다. `load.sh`는 시작한 서버와 계측 대상이 다르거나 계측이 빠지면 실패합니다. 기존 CPU 열은 논리 코어 하나가 100%이고 `server_cpu_total_pct`는 PC 전체가 100%입니다.
- 아이템·골드·거래·경매·상점·퀘스트 시험은 개별 계정 봇(`--login account`, `bot_` 계정)으로 합니다. 더미 봇은 전원이 DB 한 행이라 이 요청이 경매 조회를 빼고 모두 기능별 `*_NOT_ALLOWED`로 거부됩니다.
- 봇도 `SkillTable`로 시전 이동 잠금 시간을 계산해 그동안 이동을 보내지 않습니다.
- 최대 동접은 저녁 피크형 구성으로 잽니다. 혼자 사냥 35%, 파티 사냥 15%, 던전 10%, 마을 이동·채팅 15%, 상점·가방 정리 5%, 경매 8%, 거래 2%, 잠수 10%이고, 실제 이용자 통계가 아니라 정한 가정값입니다. 사냥·던전 봇은 물약을 쓰고, 12분마다 마을에 들러 퀘스트를 받고 끝내며 주운 것을 팝니다. 계정은 1~30레벨을 고르게 나누고 `Continent01` 채널 정원을 200명으로 낮춘 데이터 사본(`JH_DATA_DIR`)을 씁니다. 정원을 낮추는 이유는 사냥터가 비좁아 시야 안 인원이 비현실적으로 많아지지 않게 하기 위해서입니다.
- 최대 동접은 전원이 들어온 뒤 10분 동안의 5초 구간 값 가운데 중앙값으로 판정하고, 아이템 응답 p99(봇의 `act all`)와 종류별 DB 시간(서버 로그 `[itemop]`)을 함께 적습니다.
- 다른 PC에서 봇을 붙이는 설정은 [Docs/Server/Architecture.md](../Server/Architecture.md#설정)에 있습니다.

### 시나리오를 쓸 때

- 상황이 만들어졌을 때만 부르는 검사(`if hit: check(...)`)를 쓰지 않습니다. 상황을 시험이 직접 만들고, 못 만들면 실패로 적습니다. 검사하지 못한 것과 통과한 것을 구별할 수 없기 때문입니다.
- 시야·검증 작업은 "보여야 하는 경우"와 "보이면 안 되는 경우"를 둘 다 시험합니다. 한쪽만 보면 항상 통과하는 검사를 못 잡습니다.
- 배회하는 몬스터에게 걸어가 때리는 시나리오는 조금씩 끊어 다시 겨누고, 피해가 올 때까지 다시 때립니다. 배회 속도(400)가 시험 걷기(`movekit.walk_to` 380)보다 빨라 한 번에 걸어가면 `ATTACK_RESULT_TOO_FAR`로 거부됩니다.

## 완료 기준

### 서버

서버 코드 항목의 공통 완료 기준은 셋입니다.

- Debug 빌드
- 단위 시험 전부(`ServerUnitTests.exe`)
- 고친 기능의 시험(아래 표). 새 기능이면 오류 시험(비정상 입력, 중간 접속 해제, 중복·상태 불일치 요청)도 넣습니다.

| 고친 기능 | 돌릴 시험 |
|---|---|
| 성장·스탯·경험치 | `regress.sh growth_main growth_err exp_save` |
| 이동·이동 검증 | `regress.sh raw guard move_batch` |
| Room 이동·던전·파티 | `regress.sh raw cut` |
| 패킷 송수신·세션 | `regress.sh net move_batch` |
| 로그인·가입 | `regress.sh login` |
| DB 읽기·저장 | `regress.sh read_err db_busy exp_save` |
| 경매 | `regress.sh auction_plain auction_race read_err` |
| 정상 종료 | `regress.sh shutdown` |
| 거래 / 퀘스트 | `trade.sh` / `quest.sh` |
| 몬스터 AI / 보스 / 벽 너머 공격 | `monster_ai.sh` / `boss.sh` / `wall_shot.sh` |

아래는 항상 하지 않고 정한 때에만 합니다.

- 전체 회귀(`regress.sh`를 인자 없이): [위험한 변경](../../AGENTS.md#작업-절차)을 했을 때와 `main` 병합 전. 위험한 변경이면 위 표의 시험도 함께 돌립니다.
- Release 빌드와 200명 짧은 부하(`Server/Tests/Load/load.sh hunt_200 200 50 75 "--profile hunt"`): 송수신·이동·시야·틱 처리를 고쳤을 때와 `main` 병합 전. 이 부하는 틱 지연과 오류 로그만 보므로 기능 오류를 찾는 데는 쓰지 않습니다.

### 클라이언트와 PIE 확인

- 클라이언트 항목의 완료 기준은 `ue-build` 통과, Claude PIE 확인, 마지막에 사용자 PIE입니다.
  - Claude PIE 확인은 서버가 필요한 기능이면 Test 계정 2인으로, 애니메이션·외형·이펙트면 `TestLevel`에서 합니다.
- 클라이언트 작업이라도 서버가 읽는 데이터가 바뀌면 클라이언트 공통 기준에 서버 재시작과 그 데이터를 쓰는 기능의 시험을 더합니다.

## 성능 합격선

- 서버 합격선은 틱 지연 p99 20ms 이하, 핑 p99 50ms 이하, 서버 CPU 90% 이하입니다.
- 클라이언트 합격선은 20명이 싸우는 화면에서 아래 세 가지를 모두 지키는 것입니다. 목표는 60fps(한 프레임 16.7ms)이고, 기준값은 Epic이 엔진에 넣어 둔 60fps 보고서(`Engine/Binaries/DotNET/CsvTools/ReportTypes.xml`의 `Default60fps`)의 단계 값에서 골랐습니다.

  | 지표 | 뜻 | 합격선 |
  |---|---|---|
  | MVP60 | 60fps에 모자란 프레임 비율 | 5% 이하(평균 57fps 이상) |
  | 분당 멈춤 | 60ms를 넘은 프레임의 1분당 횟수 | 5회 이하 |
  | 멈춤 시간 비율 | 전체 시간 중 60ms를 넘은 프레임이 차지한 비율 | 1% 이하 |

- 하위 1% fps는 기록만 하고 합격 판정에는 쓰지 않습니다.
- 클라이언트 합격 판정은 에디터 밖에서 띄운 게임(독립 실행 창이나 Development 패키지)으로 합니다. PIE에는 에디터가 쓰는 시간이 섞이므로 PIE 측정은 바꾸기 전과 뒤를 비교할 때만 씁니다.
- 클라이언트 측정 조건은 1920×1080, 수직 동기 끔, 30초 구간 2회 이상이고 게임 창을 맨 앞에 둡니다. 기준 PC는 i5-10400F·RTX 2060 SUPER·메모리 32GB입니다.
- 서버와 봇을 한 PC에서 돌린 측정이면 결과에 그 사실을 밝힙니다. 봇이 CPU를 나눠 써서 서버 수치가 나쁘게 나올 수 있습니다.
- 성능 측정은 전원 계획 "고성능"에서 합니다. 바꾸고 되돌리는 방법은 `load-test` 스킬에 있습니다.

### 지표 읽기

- `metrics.csv`(`[Paths] SavedDir`)의 `run_id`는 로그 파일 이름의 시작 시각입니다. 열 구성이 바뀌면 서버가 옛 파일을 `metrics_old_<이번 실행의 run_id>.csv`로 옮기고 새로 씁니다.
- 틱 지연이 크면 `tickSplit`(타이머 늦음·큐 대기·넣을 때 앞에 쌓인 작업 수·직전 틱 이후 받은 이동 수)부터 봅니다.
- 로그인 지연은 `loginMs`(성공한 로그인만, 서버가 `CS_LOGIN` 입력 검사를 마친 때부터 `SC_LOGIN`을 송신에 넣을 때까지)와 `dbWait`(모든 DB 작업의 큐 대기)로 봅니다. 몰린 로그인은 DB 큐에서 기다리다가, 예상 대기가 `MaxQueueWaitMs`를 넘으면 `LOGIN_RESULT_BUSY`로 거부됩니다.
- DB 작업이 느려졌을 때는 먼저 PC 전체 CPU를 봅니다. 서버·봇·SQL Server를 한 PC에서 돌리면 CPU가 꽉 찰 때 SQL Server가 차례를 기다리느라 느려집니다(봇 1,500명에서 다른 프로그램이 CPU를 채우자 작업 평균이 3ms에서 264ms가 됨).
- 지표 `sessions`는 `Disconnect` 순간 줄어드므로, 끊긴 세션이 실제로 사라졌는지는 `sessionObjs`(접속 받기가 정상이면 바닥은 1, Listener가 다음 접속용을 미리 만듦)·핸들 수·`sendQ`로 봅니다.

## 정리 지표

접속이 모두 끝나고 진행 중이던 DB 작업(마지막 저장, 경매 만료 등)까지 끝난 뒤 `[metrics]` 줄을 봅니다. 그 뒤에도 아래 기준과 다르면 정리 경로가 빠졌는지 봅니다. 접속이 0이 된 순간에는 정상이어도 잠깐 남아 있을 수 있습니다.

- `world(channels/roster/chMax)`: `roster`·`chMax`는 0이어야 합니다. 남으면 `OnPlayerClosed`로 가는 정리 신호가 빠진 경로가 있는 것입니다.
- `roomMove(...)`: 뒤 셋 `abortBusy/orphan/ownerBad`는 늘 0이어야 합니다. 차례로 떠나기 직전에 DB 작업이 남음, DB 결과가 옛 Room으로 와서 접속을 끊음, 소유 Room 불일치입니다.
- `party(now parties/members/invites ...)`: 앞의 셋은 0이어야 합니다. 남으면 파티·초대 정리가 빠진 것입니다.
- `roomsAlive`: `rooms`와 같아야 합니다. 다르면 닫은 Room을 누가 잡고 있는 것입니다.
- `dungeon(now/created/closed ...)`: `now`는 0이고 `created`와 `closed`가 같아야 합니다.
- `login`: `forced`(정리 신호가 오지 않아 접속 목록에서 강제로 뺀 횟수)는 0이어야 합니다. 누적값이고 DB가 오래 멈춰 저장이 늦어졌을 때도 오르므로, 올랐으면 정리 신호 누락과 DB 지연을 함께 봅니다.
- `auction`: `dbInFlight`는 0이어야 합니다. 남으면 `TryBeginDbWork`·`EndDbWork` 짝이 빠진 경로가 있는 것입니다. `listings`는 DB의 판매 중 등록 수와 같아야 합니다.
- `quest`: `inflight`는 0이어야 합니다. 남으면 퀘스트 저장 정리 경로가 빠진 것입니다.

## 시험 계정

- Test1~Test4의 체형은 홀수 번호가 남성(`PLAYER_TYPE_MALE`), 짝수 번호가 여성(`PLAYER_TYPE_FEMALE`)입니다.
- 원시 소켓·기능 시험도 [AGENTS.md](../../AGENTS.md#공유-실행-자원)의 고정 계정 규칙을 따릅니다. Test1~Test4가 아닌 계정을 쓰는 예외는 부하 시험 봇 계정(`bot_*`·`fem_*`·더미 로그인)과 가입 시험의 고정 계정 `SignupProbe`입니다.
- `Server/Tests/`의 시험 실행기는 필요한 잠금(`test-accounts`·`runner-ports`)을 `env.sh`의 `acquire_lock`으로 스스로 잡고 끝날 때 풉니다. 다른 담당이 잡고 있으면 시작하지 않습니다.
- `Server/Tests/Integration/`의 실행기는 Test1~4를 고정 상태로 되돌립니다. 그 전에 PIE로 쌓은 장비·레벨·퀘스트는 사라지고, 되살리지 않습니다.
- 실행기 없이 Test 계정으로 시험할 때는 계정 상태(인벤토리·장착)가 앞 시험의 영향을 받았는지 먼저 보고 필요하면 맞춥니다. 실행기는 시작 전에 고정 상태로 되돌리므로 따로 맞추지 않습니다.
- 낮은 레벨의 시험 계정으로 던전을 확인할 때는 개발 지급(`CS_DEV_GIVE`, `[Debug] DevCommands=true`)으로 경험치와 장비를 맞춥니다.
- Test 계정에 `ItemTable`의 모든 종류가 필요하면 서버를 `[Debug] DevCommands=true`로 띄우고 `python -I -X utf8 Server/Tests/Integration/tools/fill_items.py Test1 Test2 Test3 Test4`로 채웁니다.
  - 가진 것은 건너뛰고 장비는 1개, 쌓이는 아이템은 `MaxStack`까지 채웁니다.
  - 이 스크립트는 잠금을 잡지 않으므로 `test-accounts`를 손으로 잡고, 통합 실행기를 돌린 뒤에는 다시 채웁니다.
