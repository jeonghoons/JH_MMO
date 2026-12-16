# Server/Tests — 서버 시험

서버가 **맞게 동작하는지**(통합 시험), **많이 몰려도 버티는지**(부하 시험)를 확인하는 곳입니다(D-319·D-323). 서버 공통 완료 기준인 "회귀 67/67 + 단위 시험 + 200명 짧은 램프"도 여기서 돌립니다. 옛 `Server/PerfData/<날짜>_<ID>/` 폴더에 흩어져 서로 빌려 쓰던 실행기를 모았고, 그 폴더들은 그때의 측정 기록이라 그대로 둡니다.

| 경로 | 내용 |
|---|---|
| `env.sh` | 서버·봇 exe, 실행 폴더, 설정 원본(`Server/Data/Config/ServerConfig.ini`), `metrics.csv`, DataTable, 결과 폴더 경로. **저장소 구조가 바뀌면 이 파일만 고칩니다** |
| `Integration/` | 서버를 띄워 Python 원시 소켓으로 붙는 **각본 시나리오**(Test1~4 계정, 검사마다 PASS/FAIL, DB 값 대조) |
| `Integration/regress.sh` | 회귀 67개: `growth_main` 39 · `growth_err` 9 · `auction_plain` 4 · `auction_race` 2 · `raw` 8 · `net` 5(조각 수신, SV10) + 정상 종료 `shutdown` 묶음 4 |
| `Integration/scenarios/` | `move_test`(DG3b) · `party_test`(DG2) · `dungeon_test`(DG3c) · `dg4_test`(DG4) · `auction_test`(A4.3) · `growth_test`(A2.3b) · `quest_test`(Q1) · `net_test`(SV10 조각 수신) |
| `Integration/lib/` | `rawsock.py`(패킷 틀) · `movekit.py`(protobuf 해석·클라이언트 상태·걷기·DB 합계) |
| `Integration/sql/` | `restore_accounts.sql`(Test1~4 고정 상태) · `growth_pre.sql` · `reset_db.sql`(경매 흔적 정리) |
| `Integration/tools/fill_items.py` | Test1~4에 모든 아이템 지급(`DevCommands=true` 서버) |
| `Load/` | 봇 프로그램 `DummyClient.exe`(기본 창 없는 모드)로 거는 **부하 시험** |
| `Load/load.sh` | 짧은 부하: `bash load.sh hunt_200 200 50 75 "--profile hunt"` → `python -I -X utf8 summarize_load.py <결과 폴더> 200 [비교 폴더]` |
| `Load/make_bot_accounts.py` · `db_check.sql` | 봇 계정 `bot_0`~ SQL 생성(→ `Server/PerfResults/bot_accounts.sql`) · 계정 봇 실행 전후 판정 |
| `Unit/` | GoogleTest 단위 시험 `ServerUnitTests`(SV10 — `RecvBufferTest`·`ListenerTest`, SV2에서 넓힘). 빌드 뒤 `Server/Binaries/<구성>/ServerUnitTests.exe` |

- 결과는 git 제외 폴더 `Server/PerfResults/<날짜_시각>_regress|load/`에 쌓입니다(D-322). 다른 곳에 두려면 `OUT=<폴더>`를 줍니다.
- **회귀는 시험 계정 Test1~4를 고정 상태로 되돌립니다.** 돌리기 전에 상태를 조회해 두고, 끝나면 되살릴지 정합니다.
- 회귀의 `auction_*`·`raw`·`net`은 포트 8888을 씁니다. 묶음마다 포트가 비어 있는지 보고, 차 있으면 그 묶음을 실패로 셉니다. 남의 서버는 끄지 않습니다(D-341).
- **공유 자원 잠금(D-341)**: `regress.sh`·`monster_ai.sh`는 `test-accounts`, `regress.sh`·`load.sh`는 `runner-ports` 잠금을 잡고 돌며, 다른 담당이 잡고 있으면 시작하지 않습니다. 확인은 `bash lock.sh status`, 손으로 잡기는 `lock.sh hold <자원> "<목적>"`(토큰 출력) → `lock.sh release <자원> <토큰>`.
- 옛 폴더 대비 바뀐 점
  - 경로만 바뀌었고, 서버 설정 사본·판정은 그대로입니다.
  - `movekit.py`·`quest_test.py`는 P2 이동 묶음 `SC_MOVE_BATCH`(D-307)를 읽습니다. 옛 모듈은 이 패킷을 읽지 않아 몬스터 위치가 옛 값으로 남았고, 그래서 P2 뒤 `growth_main`의 2002 피해 검사가 실패했습니다(CC4-0에서 발견).
  - `dungeon_test.py`의 "로딩 중 받으면 안 되는 패킷"에 `SC_MOVE_BATCH`를 더했습니다.
