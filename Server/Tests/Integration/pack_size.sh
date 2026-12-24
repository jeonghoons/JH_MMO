#!/bin/bash
# 사냥터 세 갈래 길(GP4, D-349) 무리 합류 측정 — scenarios/pack_size_probe.py를 포트 8897 서버로 돌린다.
# Test 계정을 서·동 초원 스폰 지점 한가운데에 번갈아 넣는다: BotAccountPrefix=Test·DummyRoom=field·
# DummySpawnZone = 서·동 지점을 번갈아 ROUNDS 바퀴(입장 순서 = 구역 순서, 한 바퀴 22회).
# 무리 규모는 지금 Common/DataTable/SpawnTable.csv의 CountPerSpawn 그대로다(서 4·동 6 실험).
# 시험 계정은 시작 전·끝난 뒤 고정 상태(sql/restore_accounts.sql)로 맞춘다 — 돌리기 전에 조회해 둘 것.
# 사용: bash pack_size.sh [바퀴 수, 기본 3 = 서·동 각 33회]
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
ROUNDS="${1:-3}"
acquire_lock test-accounts "pack_size.sh" || exit 1   # 시험 계정 잠금(D-341)
acquire_lock runner-ports "pack_size.sh" || exit 1   # 회귀·load.sh와 같은 포트 8897(D-341)
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_pack_size}"
RUN="$OUT"; mkdir -p "$RUN/logs"
PORT=8897
port_free $PORT || exit 1
LOGIC="$SERVER_ROOT/Data/Map/Continent01/Continent01_Logic.json"

sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "FAIL 계정 복원 실패"; exit 1; }
ZONES="$(cd "$HERE/scenarios" && python -I -X utf8 -c "
import sys; sys.path.insert(0, '.')
import pack_size_probe as p
order = p.trial_order(p.spawn_points(sys.argv[1]), int(sys.argv[2]))
print(';'.join(f'{x:.0f},{y:.0f},150,1' for _, (x, y) in order))
" "$(cygpath -w "$LOGIC")" "$ROUNDS")"
[ -n "$ZONES" ] || { echo "FAIL 스폰 지점을 못 읽음"; exit 1; }
sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=false/" -e "s/^Level=.*/Level=Debug/" \
    -e "s#^Dir=.*#Dir=$(winpath "$RUN/logs")#" -e "s/^BotAccountPrefix=.*/BotAccountPrefix=Test/" -e "s/^DummyRoom=.*/DummyRoom=field/" \
    -e "s/^DummySpawnZone=.*/DummySpawnZone=$ZONES/" "$CONFIG_SRC" > "$RUN/ServerConfig.ini"

cd "$SERVER_CWD"
CTL="$RUN/server_ctl.txt"; : > "$CTL"
tail -f "$CTL" | "$SERVER_EXE_DEBUG" --config "$(cygpath -w "$RUN/ServerConfig.ini")" > "$RUN/server_console.txt" 2>&1 &
SPID=$!
sleep 1
WPID="$(server_pid_for "$(basename "$OUT")*")"
wait_port $PORT
sleep 7
(cd "$HERE/scenarios" && python -I -X utf8 pack_size_probe.py $PORT "$(cygpath -w "$LOGIC")" "$(cygpath -w "$RUN/logs")" "$ROUNDS") 2>&1 | tee "$RUN/test_out.txt"
TEST_RC=${PIPESTATUS[0]}   # tee가 아니라 시나리오의 종료값
sleep 3
STOP_OK=1; stop_own_server "$WPID" "$(basename "$OUT")*" "$CTL" "$SPID" || STOP_OK=0
wait $SPID 2>/dev/null
RC=0
sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_after.txt" 2>&1 || { echo "FAIL 계정 복원 실패(끝난 뒤)"; RC=1; }
grep "^SUMMARY" "$RUN/test_out.txt"
echo "결과: $RUN"
[ "$STOP_OK" = "1" ] || { echo "FAIL 서버 정상 종료 실패"; RC=1; }
[ "$TEST_RC" = "0" ] || { echo "FAIL 시나리오 종료값 $TEST_RC"; RC=1; }
exit $RC
