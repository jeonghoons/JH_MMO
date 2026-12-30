#!/bin/bash
# 벽 너머 공격 원시 소켓 시험 — scenarios/wall_shot_test.py를 포트 8894 Debug 서버로 돌린다.
# Test1(활)을 처음에는 숲 우두머리 자리 옆 제단 화로 뒤에, 다시 들어올 때는 얇은 바위가 많은 숲 자리에 바로 넣는다(BotAccountPrefix=Test·DummySpawnZone).
# 데이터 사본에서만 우두머리 대신 사제 1008을 세우고 숲을 근접 몬스터로 채운다. 모두 움직이지 않고 맞기 전에는 덤비지 않으며, 오래 버티고 약하다.
# 근접 몬스터 자리는 무작위라 벽 뒤에 선 것이 거의 늘 있도록 지점마다 60마리를 둔다.
# 시험 계정은 시작 전·끝난 뒤 고정 상태(sql/restore_accounts.sql)로 맞춘다 — 돌리기 전에 조회해 둘 것.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
acquire_lock test-accounts "wall_shot.sh" || exit 1
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_wall_shot}"
mkdir -p "$OUT/logs"
PORT=8894
port_free $PORT || exit 1

sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_before.txt" 2>&1 || { echo "FAIL 계정 복원 실패"; exit 1; }
cp -r "$DATATABLE_DIR" "$OUT/data"
python -I -X utf8 - "$OUT/data" <<'PY'
import csv, os, sys
def edit(name, change):
    path = os.path.join(sys.argv[1], name)
    with open(path, encoding="utf-8", newline="") as f:
        head, *rows = list(csv.reader(f))
    rows = change(head, rows)
    with open(path, "w", encoding="utf-8", newline="") as f:
        csv.writer(f, lineterminator="\n").writerows([head] + rows)
def spawns(head, rows):
    zone, monster, count = head.index("Zone"), head.index("MonsterTemplateId"), head.index("CountPerSpawn")
    field = next(r for r in rows if r[zone] == "forest_n")
    rows = [r for r in rows if r[zone] != "forest_n"]
    for r in rows:
        if r[zone] == "forest_boss": r[monster] = "1008"
    for i, kind in enumerate(("1001", "1002", "1007")):   # 한 행은 지점마다 20마리까지, 같은 종류는 한 행만
        row = list(field)
        row[0], row[monster], row[count] = str(9001 + i), kind, "20"
        rows.append(row)
    return rows
def monsters(head, rows):
    for r in rows:
        if r[0] in ("1001", "1002", "1007", "1008"):
            for column, value in {"MaxHp": 20000, "AttackDamage": 10, "WanderRadiusCm": 0, "AggroRangeCm": 0, "CallRadiusCm": 0}.items():
                r[head.index(column)] = str(value)
    return rows
edit("SpawnTable.csv", spawns)
edit("MonsterTable.csv", monsters)
PY
export JH_DATA_DIR="$(cygpath -w "$OUT/data")"
sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=false/" -e "s/^Level=.*/Level=Debug/" \
    -e "s#^Dir=.*#Dir=$(winpath "$OUT/logs")#" -e "s/^BotAccountPrefix=.*/BotAccountPrefix=Test/" -e "s/^DummyRoom=.*/DummyRoom=field/" \
    -e "s/^DummySpawnZone=.*/DummySpawnZone=20340,6787,10,1;15878,-6236,100,0/" "$CONFIG_SRC" > "$OUT/ServerConfig.ini"

cd "$SERVER_CWD"
CTL="$OUT/server_ctl.txt"; : > "$CTL"
tail -f "$CTL" | "$SERVER_EXE_DEBUG" --config "$(cygpath -w "$OUT/ServerConfig.ini")" > "$OUT/server_console.txt" 2>&1 &
SPID=$!
sleep 1
WPID="$(server_pid_for "$(basename "$OUT")*")"
while ! grep -q "접속 대기 시작" "$OUT/server_console.txt"; do
  grep -q " ERROR " "$OUT/server_console.txt" && { echo "FAIL 서버가 시작하지 못함: $OUT/server_console.txt"; echo quit >> "$CTL"; exit 1; }
  sleep 0.5
done
wait_port $PORT
sleep 3
(cd "$HERE/scenarios" && python -I -X utf8 wall_shot_test.py $PORT) 2>&1 | tee "$OUT/test_out.txt"
TEST_RC=${PIPESTATUS[0]}
RC=0
stop_own_server "$WPID" "$(basename "$OUT")*" "$CTL" "$SPID" || { echo "FAIL 서버 정상 종료 실패"; RC=1; }
wait $SPID 2>/dev/null
unset JH_DATA_DIR
sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_after.txt" 2>&1 || { echo "FAIL 계정 복원 실패(끝난 뒤)"; RC=1; }
WANT=10; why="$(scenario_ok "$TEST_RC" "$OUT/test_out.txt" "$WANT")" && echo "PASS $WANT/$WANT" || { echo "FAIL $why"; RC=1; }
grep -q " ERROR " "$OUT/server_console.txt" && { echo "FAIL 서버 ERROR"; RC=1; }
echo "결과: $OUT"
exit $RC
