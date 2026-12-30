#!/bin/bash
# 보스 전투(D-338) 원시 소켓 시험 — scenarios/boss_test.py를 포트 8896 서버로 두 번 돌린다(1차 1003, 2차 1005).
# 데이터 사본(JH_DATA_DIR): 숲 일반 몬스터(SpawnTable 1004·1009 — forest_n)를 빼서 피해가 섞이지 않게 하고, 2차는 숲 우두머리 자리(forest_boss)에 1005를 둔다
# (던전 입장 절차 없이 1005의 단계·패턴을 본다 — 던전 클리어 경로는 바뀌지 않음).
# Test 계정 배치: BotAccountPrefix=Test·DummyRoom=field·DummySpawnZone = 입장 순서대로 ① Test1 보스 옆(약 500cm) ② Test3 보스에서 약 2,500cm(추격 제한 밖 관찰자).
# DevCommands=true(CS_DEV_MONSTER로 HP%·다음 패턴 지정). 시험 계정은 시작 전·끝난 뒤 고정 상태(sql/restore_accounts.sql)로 맞춘다 — 돌리기 전에 조회해 둘 것.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
acquire_lock test-accounts "boss.sh" || exit 1   # 시험 계정 잠금(D-341)
OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_boss}"
mkdir -p "$OUT"
PORT=8896
ZONES="19300,6600,100,1;17000,6000,100,1"
TOTAL_FAIL=0

sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_before.txt" 2>&1 || { echo "FAIL 계정 복원 실패"; exit 1; }

for BOSS in 1003 1005; do
  WANT=12; [ "$BOSS" = "1005" ] && WANT=11
  port_free $PORT || { echo "FAIL 포트 $PORT 사용 중"; TOTAL_FAIL=1; break; }
  RUN="$OUT/$BOSS"; mkdir -p "$RUN"
  cp -r "$DATATABLE_DIR" "$RUN/data"
  python -I -X utf8 - "$RUN/data/SpawnTable.csv" "$BOSS" <<'PY'
import sys
p, boss = sys.argv[1], sys.argv[2]
out = []
for l in open(p, encoding="utf-8").read().splitlines():
    if l.startswith("1004,") or l.startswith("1009,"):
        continue   # 숲 일반 몬스터(forest_n) 빼기
    if l.startswith("1005,Continent01,forest_boss,"):
        l = f"1005,Continent01,forest_boss,{boss},1,0"
    out.append(l)
open(p, "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
PY
  export JH_DATA_DIR="$(cygpath -w "$RUN/data")"
  sed -e "s/^Port=.*/Port=$PORT/" -e "s/^DevCommands=.*/DevCommands=true/" -e "s/^Level=.*/Level=Debug/" \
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
  (cd "$HERE/scenarios" && python -I -X utf8 boss_test.py $PORT $BOSS) 2>&1 | tee "$RUN/test_out.txt"
  TEST_RC=${PIPESTATUS[0]}
  sleep 3
  stop_own_server "$WPID" "$(basename "$OUT")*" "$CTL" "$SPID" || { echo "FAIL 서버 정상 종료 실패($BOSS)"; TOTAL_FAIL=1; }
  wait $SPID 2>/dev/null
  unset JH_DATA_DIR
  why="$(scenario_ok "$TEST_RC" "$RUN/test_out.txt" "$WANT")" && echo "[$BOSS] PASS $WANT/$WANT" || { echo "FAIL [$BOSS] $why"; TOTAL_FAIL=1; }
  # 서버 로그의 오류·경고(거부 시험의 Dev 경고와, 사본에서 일부러 뺀 forest_n 구역의 스폰 오류는 기대값이라 뺌)
  grep -h -E " (ERROR|WARN) " "$RUN"/logs/*.log 2>/dev/null | grep -v "\[Dev\] 몬스터 조작 거부" | grep -v "구역 'forest_n' 이 SpawnTable" > "$RUN/server_warn_error.txt"
  echo "[$BOSS] 서버 오류·경고(Dev 거부 제외): $(wc -l < "$RUN/server_warn_error.txt")줄"
  grep -q " ERROR " "$RUN/server_warn_error.txt" && { echo "FAIL [$BOSS] 서버 ERROR"; TOTAL_FAIL=1; }
done

sql_file "$HERE/sql/restore_accounts.sql" > "$OUT/restore_after.txt" 2>&1 || { echo "FAIL 계정 복원 실패(끝난 뒤)"; TOTAL_FAIL=1; }
echo "결과: $OUT"
[ "$TOTAL_FAIL" = "0" ] || { echo "BOSS FAIL"; exit 1; }
echo "BOSS OK"
