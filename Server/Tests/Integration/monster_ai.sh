#!/bin/bash
# 몬스터 AI 유형(D-334~337) 원시 소켓 시험 — scenarios/monster_ai_test.py를 포트 8896 서버로 돌린다.
# Test 계정을 사냥터 지정 위치에 바로 넣는다: BotAccountPrefix=Test(이름이 Test로 시작하는 캐릭터 = 배치만 봇처럼)·DummyRoom=field·
# DummySpawnZone = 입장 순서대로 ① 숲(Test1) ② 초원 북(Test3) ③ 초원 북 다른 지점(Test2·Test4) ④ 숲 다른 지점(Test3 재입장)
# ⑤ 고블린 지점 ⑥ 숲 우두머리 자리(둘 다 Test1 재입장) ⑦ 같은 자리(Test2가 때리고 나갔다가 다시 들어옴)
# ⑧ 고블린 지점(Test1이 맞으면서 공격).
# 숲 구역은 1006만 두는 데이터 사본(SpawnTable 1004 행 삭제)을 써서 근접 1002의 피해가 섞이지 않게 하고, 숲 우두머리 자리에
# 사제 1008을 둔다(던전 입장 절차 없이 본다). Test1은 앞 시험에서 깎인 HP로 들어와 오래 서서 맞으므로
# 고블린·사제의 공격력은 사본에서만 10으로 낮춘다. 도중에 죽으면 사제가 잠들어 "시전하지 않음·물러나지 않음"으로 잘못 실패한다.
# ⑧은 여러 고블린이 계속 때려야 볼 수 있으므로, 서로 오래 버티게 고블린의 HP는 더 올리고 공격력은 1로 더 낮춘다.
# 시험 계정은 시작 전·끝난 뒤 고정 상태(sql/restore_accounts.sql)로 맞춘다 — 돌리기 전에 조회해 둘 것.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
acquire_lock test-accounts "monster_ai.sh" || exit 1   # 시험 계정 잠금(D-341)
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_monster_ai}"
RUN="$OUT"; mkdir -p "$RUN"
PORT=8896
port_free $PORT || exit 1

sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_before.txt" 2>&1 || { echo "FAIL 계정 복원 실패"; exit 1; }
cp -r "$DATATABLE_DIR" "$RUN/data"
python -I -X utf8 - "$RUN/data/SpawnTable.csv" <<'PY'
import csv, os, sys
p = sys.argv[1]
lines = open(p, encoding="utf-8").read().splitlines()
lines = [l.replace("forest_boss,1003,", "forest_boss,1008,") for l in lines if not l.startswith("1004,")]
open(p, "w", encoding="utf-8", newline="\n").write("\n".join(lines) + "\n")
m = os.path.join(os.path.dirname(p), "MonsterTable.csv")
rows = list(csv.reader(open(m, encoding="utf-8", newline="")))
for r in rows:
    if r[0] in ("1007", "1008"):
        r[rows[0].index("AttackDamage")] = "10"
    if r[0] == "1007":
        r[rows[0].index("MaxHp")] = "20000"
        r[rows[0].index("AttackDamage")] = "1"
with open(m, "w", encoding="utf-8", newline="") as f:
    csv.writer(f, lineterminator="\n").writerows(rows)
PY
export JH_DATA_DIR="$(cygpath -w "$RUN/data")"
ZONES="8409,1285,150,1;-213,1274,150,1;3994,1965,150,2;12877,6504,150,1;131,-6187,150,1;19300,6600,100,3;131,-6187,150,1"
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
(cd "$HERE/scenarios" && python -I -X utf8 monster_ai_test.py $PORT) 2>&1 | tee "$RUN/test_out.txt"
TEST_RC=${PIPESTATUS[0]}   # tee가 아니라 시나리오의 종료값(SV6)
sleep 3
STOP_OK=1; stop_own_server "$WPID" "$(basename "$OUT")*" "$CTL" "$SPID" || STOP_OK=0
wait $SPID 2>/dev/null
unset JH_DATA_DIR
RESTORE_OK=1; sql_file "$HERE/sql/restore_accounts.sql" > "$RUN/restore_after.txt" 2>&1 || RESTORE_OK=0
grep -c "^PASS" "$RUN/test_out.txt" | xargs echo "PASS 수:"
echo "결과: $RUN"
RC=0
[ "$STOP_OK" = "1" ] || { echo "FAIL 서버 정상 종료 실패"; RC=1; }
[ "$TEST_RC" = "0" ] || { echo "FAIL 시나리오 종료값 $TEST_RC(FAIL 줄 $(grep -c "^FAIL" "$RUN/test_out.txt"))"; RC=1; }
[ "$RESTORE_OK" = "1" ] || { echo "FAIL 계정 복원 실패(끝난 뒤)"; RC=1; }
exit $RC
