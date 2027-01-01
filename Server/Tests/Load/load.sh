#!/bin/bash
# 200명 짧은 부하(돌릴 때는 Docs/QA/Testing.md "완료 기준"): bash load.sh hunt_200 200 50 75 "--profile hunt"
# 옛 실행기 PerfData/2026-11-22_Q1/run_load.sh를 옮긴 것(CC4-0, D-319·D-323) — 포트 8897, 이 스크립트가 띄운 서버 PID만 끄고 그 PID의 CPU만 잰다.
# 사용: [SERVER_EXE=<Release exe>] [DATA=<DataTable 폴더>] [DUMMYROOM=field] [LOGIN=account] load.sh <이름> <봇 수> <초당 접속> <지속 초> [봇 추가 인자]
#   LOGIN=account(SV1): 서버를 띄우기 전에 봇 계정 bot_0~(make_bot_accounts.py가 만든 SQL)을 처음 상태로 되돌리고 설정에 BotAccountPrefix=bot_를 넣는다.
#     봇 인자에 --login account를 함께 준다. SQL은 PerfResults/bot_accounts.sql에 한 번 만들고 PasswordHash.h가 더 새로우면 다시 만든다(해시 5,000개 약 40초).
#   결과: Server/PerfResults/<날짜_시각>_load/<이름>/ (OUT=<폴더>로 바꿀 수 있음) → 요약 python -I -X utf8 summarize_load.py <결과 폴더> <봇 수> [비교 결과 폴더]
set -u
source "$(cd "$(dirname "$0")" && pwd)/../env.sh"
NAME="$1"; BOTS="$2"; RAMP="$3"; DUR="$4"; EXTRA="${5:-}"
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_load}"
RUN="$OUT/$NAME"
PORT=8897
acquire_lock runner-ports "load.sh $NAME" || exit 1   # 회귀와 같은 포트 8897을 쓰므로 실행기 포트 잠금(봇 계정만 쓰므로 시험 계정 잠금은 잡지 않음, D-341)
port_free $PORT || exit 1   # 남의 서버가 쓰고 있으면 시작하지 않음
rm -rf "$RUN"; mkdir -p "$RUN"

sed -e "s/^Port=.*/Port=$PORT/" \
    -e "s/^DummyRoom=.*/DummyRoom=${DUMMYROOM:-field}/" \
    -e "s#^Dir=.*#Dir=$(winpath "$RUN/logs")#" \
    -e "s/^AllowDummyLogin=.*/AllowDummyLogin=true/" "$CONFIG_SRC" > "$RUN/ServerConfig.ini"
if [ "${LOGIN:-dummy}" = "account" ]; then
  sed -i "s/^BotAccountPrefix=.*/BotAccountPrefix=bot_/" "$RUN/ServerConfig.ini"
  BOT_SQL="$RESULTS_ROOT/bot_accounts.sql"
  if [ ! -f "$BOT_SQL" ] || [ "$SERVER_ROOT/GameServer/Db/PasswordHash.h" -nt "$BOT_SQL" ]; then
    python -I -X utf8 "$(cd "$(dirname "$0")" && pwd)/make_bot_accounts.py" 5000 "$(cygpath -w "$BOT_SQL")" > "$RUN/bot_sql_make.txt" 2>&1 || { echo "봇 계정 SQL 만들기 실패"; cat "$RUN/bot_sql_make.txt"; exit 1; }
  fi
  sql_file "$BOT_SQL" > "$RUN/db_reset.txt" 2>&1 || { echo "봇 계정 되돌리기 실패"; tail -5 "$RUN/db_reset.txt"; exit 1; }
fi

cd "$SERVER_CWD"
if [ -n "${DATA:-}" ]; then export JH_DATA_DIR="$(cygpath -w "$DATA")"; else unset JH_DATA_DIR; fi
CTL="$RUN/server_ctl.txt"; : > "$CTL"
CONFIG_PATH="$(cygpath -w "$RUN/ServerConfig.ini")"
tail -f "$CTL" | "${SERVER_EXE:-$SERVER_EXE_RELEASE}" --config "$CONFIG_PATH" > "$RUN/server_console.txt" 2>&1 &
SPID=$!
if ! wait_port $PORT; then
  echo "FAIL 서버 포트 열기 실패"
  stop_own_server "" "$CONFIG_PATH" "$CTL" "$SPID"
  exit 1
fi
WPID="$(server_pid_for "$CONFIG_PATH")"
if ! [[ "$WPID" =~ ^[0-9]+$ ]]; then
  echo "FAIL 서버 PID 확인 실패"
  stop_own_server "" "$CONFIG_PATH" "$CTL" "$SPID"
  exit 1
fi
sleep 3

powershell -NoProfile -Command "\$p = Get-Process -Id $WPID -ErrorAction SilentlyContinue; if (\$p) { 'epoch_ms,user_ms,kernel_ms'; while (-not \$p.HasExited) { '{0},{1},{2}' -f [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds(), [int64]\$p.UserProcessorTime.TotalMilliseconds, [int64]\$p.PrivilegedProcessorTime.TotalMilliseconds; Start-Sleep -Milliseconds 1000; \$p.Refresh() } }" > "$RUN/server_cpu.csv" 2>/dev/null &

ARGS="--bots $BOTS --ramp-rate $RAMP --duration $DUR --port $PORT --threads 4 --move-interval 200 --body male $EXTRA --out $(cygpath -w "$RUN/loadtest.csv")"
echo "$(date +%s) $ARGS" > "$RUN/args.txt"
echo "exe ${SERVER_EXE:-after} data ${DATA:-repo} pid $WPID bot $BOT_EXE" >> "$RUN/args.txt"
"$BOT_EXE" $ARGS > "$RUN/loadtest_console.txt" 2>&1
BOT_RC=$?
echo "loadtest exit $BOT_RC" >> "$RUN/args.txt"

sleep 2
# 정상 종료(CC3, D-330): quit → 걸린 시간을 남긴다(상한을 넘겨 강제로 끄면 shutdown forced)
T_QUIT=$(date +%s%N)
if stop_own_server "$WPID" "$CONFIG_PATH" "$CTL" "$SPID"; then echo "shutdown ok $(( ($(date +%s%N) - T_QUIT) / 1000000 ))ms" >> "$RUN/args.txt"; else echo "shutdown forced" >> "$RUN/args.txt"; STOP_FAIL=1; fi
wait

# 이 실행의 metrics.csv 행만 server_metrics.csv로 뽑아 둔다(run_id = 로그 파일 이름의 시작 시각)
LOG="$(ls "$RUN/logs"/GameServer_*.log 2>/dev/null | head -1)"
RID="$(basename "$LOG" .log)"; RID="${RID#GameServer_}"
if [ -n "$RID" ]; then
  head -1 "$METRICS_CSV" > "$RUN/server_metrics.csv"
  grep "^$RID," "$METRICS_CSV" >> "$RUN/server_metrics.csv"
  echo "run_id $RID" >> "$RUN/args.txt"
fi
echo "done $NAME → $RUN"
# 실패는 종료값으로 알린다(SV6): 서버 정상 종료 실패, 봇 실패(접속·로그인 포기·프로토콜 오류·예상 밖 끊김 — 봇의 [summary] result 줄)
RC=0
[ -z "${STOP_FAIL:-}" ] || { echo "FAIL 서버 정상 종료 실패(shutdown forced)"; RC=1; }
# 프로세스가 사라진 것만으로는 정상 종료가 아니다(먼저 죽었을 수 있음) — 서버 로그의 "종료 완료"까지 본다
grep -qh "종료 완료" "$RUN"/logs/*.log 2>/dev/null || { echo "FAIL 서버 로그에 종료 완료 없음(비정상 종료)"; RC=1; }
[ "$BOT_RC" = "0" ] || { echo "FAIL 봇 종료값 $BOT_RC: $(grep -h "^\[summary\] result=" "$RUN/loadtest_console.txt" | tail -1)"; RC=1; }
grep -qF "[summary] server_pid=$WPID complete=1 " "$RUN/loadtest_console.txt" || { echo "FAIL 서버 PID 불일치 또는 자원 계측 누락 (대상 $WPID)"; RC=1; }
echo "load exit $RC" >> "$RUN/args.txt"
exit $RC
