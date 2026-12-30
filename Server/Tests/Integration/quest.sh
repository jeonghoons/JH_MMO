#!/bin/bash
# 퀘스트 원시 소켓 시험 — scenarios/quest_test.py를 묶음마다 포트 8899 Debug 서버로 돌린다(옛 Q1 run_tests.sh를 Tests/로 옮긴 것, GP4).
# 묶음마다 서버를 띄우기 전에 시험 계정을 고정 상태(sql/restore_accounts.sql)로 맞추고, 끝나면 한 번 더 맞춘다 — 돌리기 전에 조회해 둘 것.
# 데이터 테이블 사본이 필요 없는 묶음만 받는다: main cut err fail ladder (dungeon·mail은 옛 실행기 Server/PerfArchive/2026-11-22_Q1).
# 판정: 검사마다 PASS/FAIL과 묶음의 기대 PASS 수(WANT), 묶음 끝 DB 합계(quest_test.py), 마지막 [metrics]의 quest(... save fail/inflight) 0·sessions 0·ERROR 0.
# 사용: bash quest.sh [묶음...]   (생략하면 main ladder)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
WHAT="${*:-main ladder}"
acquire_lock test-accounts "quest.sh $WHAT" || exit 1   # 시험 계정 잠금(D-341)
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_quest}"
PORT=8899
port_free $PORT || exit 1
TOTAL_FAIL=0

for B in $WHAT; do
  RUN="$OUT/$B"; mkdir -p "$RUN/logs"
  DEV=true; DELAY=0; FAILEVERY=0; WANT=0
  case "$B" in
    main) WANT=44 ;;
    ladder) WANT=12 ;;
    cut)  DELAY=1500; WANT=8 ;;
    err)  DEV=false; DELAY=400; WANT=16 ;;
    fail) FAILEVERY=2; WANT=10 ;;
    *) echo "GROUP FAIL $B (이 실행기가 모르는 묶음)"; TOTAL_FAIL=1; continue ;;
  esac
  sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "GROUP FAIL $B (계정 복원 실패)"; TOTAL_FAIL=1; continue; }
  sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=$DEV/" -e "s/^DbSaveDelayMs=.*/DbSaveDelayMs=$DELAY/" \
      -e "s/^DbItemFailEvery=.*/DbItemFailEvery=$FAILEVERY/" -e "s/^Level=.*/Level=Debug/" \
      -e "s#^Dir=.*#Dir=$(winpath "$RUN/logs")#" -e "s/^AllowDummyLogin=.*/AllowDummyLogin=true/" "$CONFIG_SRC" > "$RUN/ServerConfig.ini"
  cd "$SERVER_CWD"
  CTL="$RUN/server_ctl.txt"; : > "$CTL"
  tail -f "$CTL" | "$SERVER_EXE_DEBUG" --config "$(cygpath -w "$RUN/ServerConfig.ini")" > "$RUN/server_console.txt" 2>&1 &
  SPID=$!
  sleep 1
  WPID="$(server_pid_for "$(basename "$OUT")*$B*")"
  wait_port $PORT
  sleep 7
  (cd "$HERE/scenarios" && python -I -X utf8 quest_test.py $PORT $B) 2>&1 | tee "$RUN/test_out.txt"
  TEST_RC=${PIPESTATUS[0]}
  sleep 6   # 마지막 [metrics]에 정리 뒤 상태가 찍히게
  STOP_OK=1; stop_own_server "$WPID" "$(basename "$OUT")*$B*" "$CTL" "$SPID" || STOP_OK=0
  wait $SPID 2>/dev/null
  last="$(grep -h "\[metrics\]" "$RUN/server_console.txt" | tail -1)"
  bad=""
  echo "$last" | grep -q "sessions=0 " || bad="$bad sessions"
  echo "$last" | grep -qE "quest\([^)]*\)=\S+ [0-9]+/0 0 " || bad="$bad questSave"
  grep -q " ERROR " "$RUN/server_console.txt" && bad="$bad ERROR"
  [ "$STOP_OK" = "1" ] || bad="$bad stop"
  why="$(scenario_ok "$TEST_RC" "$RUN/test_out.txt" "$WANT")" || bad="$bad $why"
  if [ -n "$bad" ]; then echo "GROUP FAIL $B:$bad"; TOTAL_FAIL=1; else echo "GROUP PASS $B (PASS $WANT/$WANT)"; fi
done
sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_after.txt" 2>&1 || { echo "계정 복원 실패(끝난 뒤)"; TOTAL_FAIL=1; }
echo "결과: $OUT"
exit $TOTAL_FAIL
