#!/bin/bash
# 서버 공통 회귀(원시 소켓) + 정상 종료 shutdown(CC3). 묶음마다 기대하는 PASS 수는 아래 WANT에 있다.
# 옛 실행기 두 개(PerfData 2026-11-22_Q1/run_regress.sh, 2026-11-21_A4.3/run_regress.sh raw)를 하나로 옮긴 것(CC4-0, D-319·D-323). 판정은 그대로.
# 사용: bash regress.sh [growth_main] [growth_err] [auction_plain] [auction_race] [read_err] [raw] [guard] [cut] [net] [move_batch] [login] [db_busy] [exp_save] [shutdown]   (생략하면 전부)
#   결과: Server/PerfResults/<날짜_시각>_regress/<이름>/  (OUT=<폴더>로 바꿀 수 있음)
#   growth_* : 포트 8897. 시험 전에 계정을 되돌린 뒤 sql/growth_pre.sql로 전제(Test1~4 = 1레벨, Test1 HP 300)를 맞춘다.
#   auction_*: 포트 8888(auction_test.py는 기본 포트로 붙는다 — 주 줄 서버가 꺼져 있어야 한다). 시험 전에 계정을 되돌리고 sql/reset_db.sql.
#   read_err : 포트 8888, DbReadFail. DB 읽기가 도중에 끊긴 로그인·경매·수령함(auction_test.py readfail), 커밋된 물약·버리기·퀘스트 완료의 결과(quest_test.py readfail).
#              일부러 낸 오류의 ERROR 로그만 허용하고(ERR_OK), 적은 오류가 모두 났는지 본다.
#   raw      : 포트 8888. DG3b 이동(starts trade height speed) + DG4 던전(solo isolate cut_load dup_load party revive leave_load party4 dead_follow).
#              speed가 일부러 과속하므로 이 묶음만 MoveKick=false(기록만).
#   guard    : 포트 8888. guard_test.py — 막힘·시계 조작·벽 나눠 통과·추방·대량 전송·계정 정지. 기본 추방 설정 그대로.
#   cut      : 포트 8888, MoveHandoffDelayMs 800. Room 이동의 잡 사이에 끊기거나 요청함 — 이동(cut_a cut_b use) + 던전(cut_b party_cut).
#   net      : 포트 8888. SV10 조각 수신(byte_login header_first one_and_half split_header burst) — 더미 로그인만 쓴다. 판정은 raw와 같고 acceptFails=0을 더 본다.
#   move_batch: 포트 8888. move_batch_test.py — 다른 대상의 이동이 틱마다 한 번에 오는지, 공격과의 순서·멈춤·떠난 대상·시야 밖. 더미 로그인만 쓴다. 판정은 raw와 같다.
#   login    : 포트 8888. SV1 로그인 보안(bounds lock busy dummy dup signup) — 입력 규칙·실패 잠금(30초 대기 포함)·진행 중 1건·중복 접속 대기자 응답 1회·가입 왕복.
#              고정 계정 SignupProbe를 쓴다(처음 한 번 만들고 지우지 않음). 판정은 raw와 같다.
#   db_busy  : 포트 8888, Connections 1·DbSaveDelayMs 3000. DB 줄이 밀린 동안 새 요청·로그인·가입만 거부되고 합의된 거래는 성사된다(db_busy_test.py).
#   묶음마다 포트가 비어 있는지 보고, 남의 서버가 쓰고 있으면 그 묶음을 실패로 센다(남의 서버는 끄지 않음 — D-341).
#   shutdown : 포트 8890. shutdown_test.py가 묶음(progress inflight timeout idle)마다 서버를 직접 띄우고 quit으로 끈 뒤 DB를 대조한다(CC3, D-330).
#   exp_save : 포트 8890. exp_save_test.py가 묶음(quest retry levelup leave behind)마다 서버를 직접 띄우고, DB 저장이 실패하거나 서버가 갑자기 꺼져도 경험치가 남는지 본다.
#   서버는 모두 "quit"(표준 입력)으로 끈다 — 40초 안에 끝나지 않으면 강제로 끄고 그 묶음을 실패로 센다(CC3).
# 시험 계정 Test1~4는 끝나면 고정 상태(sql/restore_accounts.sql)로 남는다 — 돌리기 전에 조회해 두고 끝나면 되살릴지 정한다.
# 시험 계정 잠금(test-accounts)과 실행기 포트 잠금(runner-ports — load.sh와 포트 8897 공유)을 잡고 돈다(D-341) — 다른 담당이 잡고 있으면 시작하지 않는다.
# 포트가 차 있어 모든 묶음을 건너뛰면 마지막 계정 복원도 하지 않는다(남이 쓰는 계정을 덮지 않게).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
acquire_lock test-accounts "regress.sh ${*:-전체}" || exit 1
acquire_lock runner-ports "regress.sh ${*:-전체}" || exit 1
WHAT="${*:-growth_main growth_err auction_plain auction_race read_err raw guard cut net move_batch login db_busy exp_save shutdown}"
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_regress}"
mkdir -p "$OUT"
SC="$HERE/scenarios"
TOTAL_FAIL=0
RAN=0   # 계정을 실제로 되돌린 묶음이 있으면 1 — 그때만 끝에서 다시 복원

for W in $WHAT; do
  RUN="$OUT/$W"
  rm -rf "$RUN"; mkdir -p "$RUN"
  PORT=8897; DEV=true; NORANGE=false; HANDOFF=0; KICK=true; READFAIL=""; CONNS=4; DELAY=0; WANT=0; ERR_OK='^$'
  case "$W" in
    growth_main)   WANT=39 ;;
    growth_err)    DEV=false; WANT=9 ;;
    auction_plain) PORT=8888; NORANGE=true; WANT=4 ;;
    auction_race)  PORT=8888; NORANGE=true; WANT=2 ;;
    read_err)      PORT=8888; NORANGE=true; WANT=8
                   READFAIL="Player:5,PlayerQuests:1,AuctionBuy:2,ListingState:1,AuctionRegister:2,SellerListings:1,Mail:1,Use:2,Discard:2,QuestComplete:2"
                   ERR_OK="읽지 못해 로그인을 거부합니다|아이템 작업 실패 .*결과 불명 true|아이템 작업 결과를 알 수 없어 접속을 끊습니다" ;;
    raw)           PORT=8888; NORANGE=true; KICK=false; WANT=13 ;;   # move_test 4 + dg4 9
    guard)         PORT=8888; NORANGE=true; WANT=11 ;;
    cut)           PORT=8888; NORANGE=true; HANDOFF=800; WANT=5 ;;   # move_test 3 + dg4 2
    net)           PORT=8888; NORANGE=true; WANT=5 ;;
    move_batch)    PORT=8888; NORANGE=true; WANT=5 ;;
    login)         PORT=8888; NORANGE=true; WANT=6 ;;
    db_busy)       PORT=8888; CONNS=1; DELAY=3000; WANT=15 ;;
    shutdown|exp_save)
      if [ "$W" = "shutdown" ]; then BUNDLES="progress inflight timeout idle"; WANT=33; else BUNDLES="quest retry levelup leave behind"; WANT=21; fi
      # 서버를 시나리오가 띄우고 끈다 — 계정만 되돌리고 판정은 시나리오의 결과로 한다
      port_free 8890 || { echo "REGRESS FAIL $W (포트 8890 사용 중)"; TOTAL_FAIL=1; continue; }
      RAN=1; sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "REGRESS FAIL $W (계정 복원 실패)"; TOTAL_FAIL=1; continue; }
      sql_file "$HERE/sql/growth_pre.sql" >> "$RUN/restore_before.txt" 2>&1 || { echo "REGRESS FAIL $W (전제 맞추기 실패)"; TOTAL_FAIL=1; continue; }
      unset JH_DATA_DIR
      (cd "$SC" && JH_SERVER_EXE="$(cygpath -w "$SERVER_EXE_DEBUG")" JH_CONFIG_SRC="$(cygpath -w "$CONFIG_SRC")" JH_SERVER_CWD="$(cygpath -w "$SERVER_CWD")" \
        JH_RUN_DIR="$(cygpath -w "$RUN")" python -I -X utf8 ${W}_test.py 8890 $BUNDLES) 2>&1 | tee "$RUN/test_out.txt"
      TEST_RC=${PIPESTATUS[0]}
      if why="$(scenario_ok "$TEST_RC" "$RUN/test_out.txt" "$WANT")"; then
        echo "REGRESS PASS $W (PASS $WANT/$WANT)" | tee -a "$RUN/test_out.txt"
      else
        echo "REGRESS FAIL $W ($why)" | tee -a "$RUN/test_out.txt"; TOTAL_FAIL=1
      fi
      continue ;;
    *) echo "모르는 이름: $W"; TOTAL_FAIL=1; continue ;;
  esac
  sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=$DEV/" -e "s/^PortalNoRange=.*/PortalNoRange=$NORANGE/" -e "s/^MoveHandoffDelayMs=.*/MoveHandoffDelayMs=$HANDOFF/" -e "s/^DbReadFail=.*/DbReadFail=$READFAIL/" -e "s/^MoveKick=.*/MoveKick=$KICK/" -e "s/^Level=.*/Level=Debug/" -e "s/^Connections=.*/Connections=$CONNS/" -e "s/^DbSaveDelayMs=.*/DbSaveDelayMs=$DELAY/" \
      -e "s#^Dir=.*#Dir=$(winpath "$RUN/logs")#" -e "s/^AllowDummyLogin=.*/AllowDummyLogin=true/" "$CONFIG_SRC" > "$RUN/ServerConfig.ini"
  unset JH_DATA_DIR
  port_free $PORT || { echo "REGRESS FAIL $W (포트 $PORT 사용 중)"; TOTAL_FAIL=1; continue; }
  # 묶음마다 시험 계정을 고정 상태로(옛 raw는 Q1 회귀가 끝나 되돌린 상태에서 돌았으므로 같은 전제)
  RAN=1; sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "REGRESS FAIL $W (계정 복원 실패)"; TOTAL_FAIL=1; continue; }
  case "$W" in
    growth_*)  sql_file "$HERE/sql/growth_pre.sql" >> "$RUN/restore_before.txt" 2>&1 || { echo "REGRESS FAIL $W (전제 맞추기 실패)"; TOTAL_FAIL=1; continue; } ;;
    auction_*|read_err) sql_file "$HERE/sql/reset_db.sql" >> "$RUN/restore_before.txt" 2>&1 || { echo "REGRESS FAIL $W (경매 정리 실패)"; TOTAL_FAIL=1; continue; } ;;
  esac
  case "$W" in
  growth_*)
    # 성장 시험은 "한 마리씩 잡는다"가 전제라 무리 호출(D-334)을 끈 사본(MonsterTable.CallRadiusCm 0)으로 돈다
    # (2026-12-06 사용자 결정 — 무리 호출은 monster_ai.sh가 본다).
    # 늑대(1001)의 한 대도 40에서 6으로 낮춘다. 검의 부채꼴이 옆 늑대까지 맞히면 셋이 함께 덤비고, 피격 경직으로 내 공격이 거부돼 그대로면 가끔 죽는다.
    # growth_err는 B2 run_tests.sh의 err 묶음과 같은 SkillTable 사본(2002 MpCost 100·CooldownMs 1)도 더한다.
    cp -r "$DATATABLE_DIR" "$RUN/data"
    python -I -X utf8 - "$RUN/data" "$W" <<'EOF'
import csv, io, os, sys
d, w = sys.argv[1], sys.argv[2]
def edit(name, fn):
    p = os.path.join(d, name)
    rows = list(csv.reader(open(p, encoding="utf-8-sig", newline="")))
    h = rows[0]
    for r in rows[1:]:
        if r:
            fn(h, r)
    out = io.StringIO(); csv.writer(out, lineterminator="\n").writerows(rows)
    open(p, "w", encoding="utf-8", newline="").write(out.getvalue())
def one_by_one(h, r):
    r[h.index("CallRadiusCm")] = "0"
    if r[0] == "1001":
        r[h.index("AttackDamage")] = "5"
def weak_bite(h, r):
    if r[0] == "9001":
        r[h.index("BaseDamage")] = "1"
def err(h, r):
    if r[0] == "2002":
        r[h.index("MpCost")] = "100"; r[h.index("CooldownMs")] = "1"
edit("MonsterTable.csv", one_by_one)
edit("SkillTable.csv", weak_bite)
if w == "growth_err":
    edit("SkillTable.csv", err)
EOF
    export JH_DATA_DIR="$(cygpath -w "$RUN/data")" ;;
  esac

  cd "$SERVER_CWD"
  CTL="$RUN/server_ctl.txt"; : > "$CTL"
  tail -f "$CTL" | "$SERVER_EXE_DEBUG" --config "$(cygpath -w "$RUN/ServerConfig.ini")" > "$RUN/server_console.txt" 2>&1 &
  SPID=$!
  sleep 1
  WPID="$(server_pid_for "$(basename "$OUT")*$W*")"
  wait_port $PORT
  sleep 7
  echo "== regress $W (server pid $WPID, port $PORT, DevCommands=$DEV PortalNoRange=$NORANGE, data ${JH_DATA_DIR:-repo})" | tee "$RUN/test_out.txt"
  case "$W" in
    growth_main)   (cd "$SC" && python -I -X utf8 growth_test.py $PORT main) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    growth_err)    (cd "$SC" && python -I -X utf8 growth_test.py $PORT err) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    auction_plain) (cd "$SC" && JH_RUN_DIR="$(cygpath -w "$RUN")" python -I -X utf8 auction_test.py basic partial rejects dungeon) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    auction_race)  (cd "$SC" && JH_RUN_DIR="$(cygpath -w "$RUN")" python -I -X utf8 auction_test.py race cancelrace) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    read_err)      (cd "$SC" && JH_RUN_DIR="$(cygpath -w "$RUN")" python -I -X utf8 auction_test.py readfail; python -I -X utf8 quest_test.py $PORT readfail) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    raw)
      # DG3b: 시작 지점·거래 중 이동(PortalNoRange를 켜면 거리 거부를 보는 basic의 일부가 달라지므로 거리와 무관한 것만), SV8: 어긋난 z 바로잡기, 속도 상한
      (cd "$SC" && python -I -X utf8 move_test.py starts trade height speed) 2>&1 | tee -a "$RUN/test_out.txt"
      # DG4: 혼자 입장·격리·로딩 대기 중 끊김·중복 로그인·파티 동반 입장·던전 안 부활·로딩 대기 중 탈퇴·4인 입장·죽은 채 동반 입장
      (cd "$SC" && python -I -X utf8 dg4_test.py solo isolate cut_load dup_load party revive leave_load party4 dead_follow) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    guard)
      (cd "$SC" && python -I -X utf8 guard_test.py stall stall_mix late fastclock wall kick_speed kick_wall kick_nan flood backlog ban) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    cut)
      # 이동을 물어본 뒤·떠난 뒤에 접속이 끊겨도 마지막 저장이 정리 신호보다 먼저이고, 이동 중 물약은 거부된다
      (cd "$SC" && python -I -X utf8 move_test.py cut_a cut_b use) 2>&1 | tee -a "$RUN/test_out.txt"
      (cd "$SC" && python -I -X utf8 dg4_test.py cut_b party_cut) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    net)
      # SV10: 패킷을 여러 곳에서 잘라 보내도 응답이 그대로이고 연결이 유지되는지(수신 버퍼 정리)
      (cd "$SC" && python -I -X utf8 net_test.py byte_login header_first one_and_half split_header burst) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    move_batch)    (cd "$SC" && python -I -X utf8 move_batch_test.py tick attack stop leave far) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    login)
      # SV1: 입력 규칙·실패 잠금·같은 계정 진행 중 1건·더미 예외·중복 접속 대기자·가입 왕복
      # 가입 시험 계정 SignupProbe를 지우고 시작한다(매번 가입 성공 경로까지 확인 — 사용자 승인 2026-12-17). 지우지 못하면 signup이 실패로 드러난다.
      sql_file "$HERE/sql/reset_signup_probe.sql" 2>&1 | tee -a "$RUN/test_out.txt"
      (cd "$SC" && JH_SIGNUP_FRESH=1 python -I -X utf8 login_test.py $PORT bounds lock busy dummy dup signup) 2>&1 | tee -a "$RUN/test_out.txt" ;;
    db_busy)       (cd "$SC" && python -I -X utf8 db_busy_test.py $PORT) 2>&1 | tee -a "$RUN/test_out.txt" ;;
  esac
  # 시나리오가 닫은 접속의 정리(마지막 저장)를 기다린 뒤 quit(CC3) — 마지막 [metrics] 줄은 종료 대기 뒤에 쓰인다
  sleep 3
  quit_ok=1
  stop_own_server "$WPID" "$(basename "$OUT")*$W*" "$CTL" "$SPID" || quit_ok=0
  wait $SPID 2>/dev/null
  unset JH_DATA_DIR
  cd "$HERE"

  pick="sessions=[0-9]+|rooms=[0-9]+|players=[0-9]+|itemOp\([^)]*\)=\S+ \S+|login\(total kick/busy/forced\)=\S+|world\(channels/roster/chMax\)=\S+|roomMove\([^)]*\)=\S+ \S+|party\([^)]*\)=\S+ \S+ \S+|roomsAlive=[0-9]+|dungeon\([^)]*\)=\S+ \S+|auction\([^)]*\)=\S+ \S+ \S+ \S+|quest\([^)]*\)=\S+ \S+ \S+|mailNotice=[0-9]+|acceptFails=[0-9]+"
  last="$(grep -h "\[metrics\]" "$RUN"/logs/*.log | tail -1 | grep -oE "$pick" | tr '\n' ' ')"
  echo "$last" | tee "$RUN/metrics_last.txt"
  bad=0; why=""
  echo "$last" | grep -q "sessions=0 " || { bad=1; why="$why sessions"; }
  echo "$last" | grep -q "players=0 " || { bad=1; why="$why players"; }
  echo "$last" | grep -qE "forced\)=[0-9]+/[0-9]+/0 " || { bad=1; why="$why forced"; }
  echo "$last" | grep -qE "chMax\)=[0-9]+/0/0 " || { bad=1; why="$why roster"; }
  echo "$last" | grep -qE "ownerBad\)=\S+ 0/0/0" || { bad=1; why="$why roomMove"; }
  echo "$last" | grep -qE "dungeon\([^)]*\)=0/([0-9]+)/\1 0" || { bad=1; why="$why dungeon"; }
  # 쓰는 중인 몬스터 id 수 = 월드의 몬스터 수(SV6) — 다르면 id를 돌려주지 않은 제거 경로가 있다. 워커가 멈춘 뒤 찍는 종료 줄로 본다(마지막 [metrics]는 스폰 중간을 읽을 수 있음). 줄이 없어도 실패
  monLine="$(grep -h "몬스터 id 점검" "$RUN"/logs/*.log | tail -1)"; echo "$monLine" | grep -oE "monsters=[0-9]+ monsterIds=[0-9]+" | tee -a "$RUN/metrics_last.txt"
  mon="$(echo "$monLine" | grep -oE "monsters=[0-9]+" | cut -d= -f2)"; monIds="$(echo "$monLine" | grep -oE "monsterIds=[0-9]+" | cut -d= -f2)"
  [ -n "$mon" ] && [ "$mon" = "$monIds" ] || { bad=1; why="$why monsterIds"; }
  if [ "$W" != "raw" ] && [ "$W" != "net" ] && [ "$W" != "move_batch" ] && [ "$W" != "login" ]; then
    # 옛 A4.3 raw 판정에는 아래 셋이 없었다(그대로 둠). net·move_batch·login도 raw와 같은 판정
    echo "$last" | grep -qE "itemOp\([^)]*\)=\S+ 0 " || { bad=1; why="$why itemOpInflight"; }
    echo "$last" | grep -qE "auction\([^)]*\)=[0-9]+/0 " || { bad=1; why="$why auctionDbInFlight"; }
    echo "$last" | grep -qE "quest\([^)]*\)=\S+ [0-9]+/0 0 " || { bad=1; why="$why questSave"; }
  fi
  if [ "$W" = "read_err" ]; then
    # 적은 읽기 오류가 하나도 빠지지 않고 나야 한다 — 빠지면 그 경로를 시험하지 못한 것이다
    injected="$(cat "$RUN"/logs/*.log | grep -c "시험용 읽기 오류를 냅니다")"
    [ "$injected" = "$(echo "$READFAIL" | tr ',' '\n' | grep -c :)" ] || { bad=1; why="$why readFail($injected)"; }
  fi
  if [ "$W" = "cut" ]; then
    # 들어오기 잡보다 퇴장 잡이 먼저 온 경우를 실제로 거쳤는지 — 없으면 출발 전에 끊긴 것이라 시험이 되지 않는다
    grep -qh "들어오기 전에 끊김" "$RUN"/logs/*.log || { bad=1; why="$why cutBeforeArrive"; }
  fi
  if [ "$W" = "net" ]; then
    # 접속 받기를 걸지 못한 적이 없어야 한다(SV10) — 열이 없어도 실패
    echo "$last" | grep -q "acceptFails=0 " || { bad=1; why="$why acceptFails"; }
  fi
  [ "$quit_ok" = "1" ] && grep -qh "종료 완료" "$RUN"/logs/*.log || { bad=1; why="$why shutdown"; }
  errs="$(cat "$RUN"/logs/*.log | grep -E " ERROR " | grep -cvE "$ERR_OK")"
  [ "$errs" = "0" ] || { bad=1; why="$why ERROR"; grep -hE " ERROR " "$RUN"/logs/*.log | grep -vE "$ERR_OK" | cut -c1-240 | head -5; }
  fails="$(grep -c "^FAIL" "$RUN/test_out.txt")"
  passes="$(grep -c "^PASS" "$RUN/test_out.txt")"
  echo "ERROR 줄 수: $errs" | tee -a "$RUN/test_out.txt"
  if [ "$bad" = "0" ] && [ "$fails" = "0" ] && [ "$passes" = "$WANT" ]; then
    echo "REGRESS PASS $W (PASS $passes/$WANT)" | tee -a "$RUN/test_out.txt"
  else
    echo "REGRESS FAIL $W (잔류·오류:$why, PASS $passes/$WANT, FAIL $fails, ERROR 로그 $errs)" | tee -a "$RUN/test_out.txt"; TOTAL_FAIL=1
  fi
done

if [ "$RAN" = "1" ]; then sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_after_regress.txt" 2>&1 || { echo "계정 복원 실패"; TOTAL_FAIL=1; }; fi
echo "결과: $OUT"
exit $TOTAL_FAIL
