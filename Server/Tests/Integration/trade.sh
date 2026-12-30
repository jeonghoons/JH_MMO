#!/bin/bash
# 개인 거래 원시 소켓 시험 — scenarios/trade_test.py를 묶음마다 포트 8898 Debug 서버로 돌린다. 묶음 설명은 그 파일 머리에 있다.
# 묶음마다 서버를 띄우기 전에 시험 계정을 고정 상태(sql/restore_accounts.sql)로 맞추고, 끝나면 한 번 더 맞춘다 — 돌리기 전에 조회해 둘 것.
# 판정: 검사마다 PASS/FAIL과 묶음의 기대 PASS 수(WANT), 서버 정상 종료, ERROR 0. speed의 시간은 MEASURE 줄로 적고 합격선은 두지 않는다(PC마다 다름).
# 사용: bash trade.sh [check] [fail] [speed]   (생략하면 check fail)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
WHAT="${*:-check fail}"
acquire_lock test-accounts "trade.sh $WHAT" || exit 1
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_trade}"
PORT=8898
port_free $PORT || exit 1
TOTAL_FAIL=0

for B in $WHAT; do
  RUN="$OUT/$B"; mkdir -p "$RUN/logs"
  FAILEVERY=0
  case "$B" in
    check) WANT=46 ;;
    fail)  FAILEVERY=1; WANT=5 ;;
    speed) WANT=1 ;;
    *) echo "GROUP FAIL $B (이 실행기가 모르는 묶음)"; TOTAL_FAIL=1; continue ;;
  esac
  sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "GROUP FAIL $B (계정 복원 실패)"; TOTAL_FAIL=1; continue; }
  sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=true/" -e "s/^DbItemFailEvery=.*/DbItemFailEvery=$FAILEVERY/" \
      -e "s/^Level=.*/Level=Debug/" -e "s#^Dir=.*#Dir=$(winpath "$RUN/logs")#" "$CONFIG_SRC" > "$RUN/ServerConfig.ini"
  cd "$SERVER_CWD"
  CTL="$RUN/server_ctl.txt"; : > "$CTL"
  tail -f "$CTL" | "$SERVER_EXE_DEBUG" --config "$(cygpath -w "$RUN/ServerConfig.ini")" > "$RUN/server_console.txt" 2>&1 &
  SPID=$!
  sleep 1
  WPID="$(server_pid_for "$(basename "$OUT")*$B*")"
  wait_port $PORT
  sleep 3
  (cd "$HERE/scenarios" && JH_RUN_DIR="$(cygpath -w "$RUN")" python -I -X utf8 trade_test.py $PORT $B) 2>&1 | tee "$RUN/test_out.txt"
  TEST_RC=${PIPESTATUS[0]}
  sleep 2
  STOP_OK=1; stop_own_server "$WPID" "$(basename "$OUT")*$B*" "$CTL" "$SPID" || STOP_OK=0
  wait $SPID 2>/dev/null
  bad=""
  why="$(scenario_ok "$TEST_RC" "$RUN/test_out.txt" "$WANT")" || bad="$bad $why"
  [ "$STOP_OK" = "1" ] || bad="$bad stop"
  grep -q " ERROR " "$RUN/server_console.txt" && bad="$bad ERROR"
  if [ -n "$bad" ]; then echo "GROUP FAIL $B:$bad"; TOTAL_FAIL=1; else echo "GROUP PASS $B (PASS $WANT/$WANT)"; fi
done
sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_after.txt" 2>&1 || { echo "계정 복원 실패(끝난 뒤)"; TOTAL_FAIL=1; }
echo "결과: $OUT"
exit $TOTAL_FAIL
