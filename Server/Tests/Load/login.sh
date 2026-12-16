#!/bin/bash
# 로그인 처리량(BENCHMARK 4-5, 옛 A5.4b run_login.sh를 옮김 — SV1 비밀번호 해시 뒤 재측정): 계정 봇(--login account, 매번 봇 계정 되돌림) + --profile idle(핑만).
#   속도마다 load.sh를 한 번 부른다(포트 8897, 자기 서버 PID만 끔, 실행기 포트 잠금). 전원 계획 고성능에서 재고 끝나면(중간에 끊겨도) 균형 조정으로 되돌린다.
#   실행 전마다 TIME_WAIT 소켓 수를 보고 3,000을 넘으면 줄 때까지 기다린다(봇이 먼저 닫아 포트가 약 2분 묶임).
# 사용: bash login.sh [속도...]   (생략하면 50 200 800 1600, 0 = 5,000명 한꺼번에). 결과: Server/PerfResults/<날짜_시각>_login/login_<속도>/
#   요약: python -I -X utf8 summarize_load.py <결과 폴더>/login_<속도> <봇 수>
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../env.sh"
BALANCED=381b4222-f694-41f0-9685-ff5bb260df2e
HIGH=8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c
trap 'powercfg //setactive $BALANCED' EXIT
powercfg //setactive $HIGH
sleep 5
export OUT="${OUT:-$RESULTS_ROOT/$(date +%Y-%m-%d_%H%M%S)_login}"

wait_time_wait() {
  while true; do
    local n; n=$(netstat -an | grep -c TIME_WAIT)
    [ "$n" -le 3000 ] && { echo "[login] TIME_WAIT $n"; return; }
    echo "[login] TIME_WAIT $n — 기다림"; sleep 15
  done
}

LOGIN_FAIL=0   # 이번 실행의 단계 실패만 센다(부모 환경 값 무시)
for RATE in ${*:-50 200 800 1600}; do
  case "$RATE" in
    50)  BOTS=1000; DUR=50 ;;
    200) BOTS=4000; DUR=50 ;;
    0)   BOTS=5000; DUR=45; RATE=100000 ;;   # 한꺼번에
    *)   BOTS=5000; DUR=45 ;;
  esac
  wait_time_wait
  LOGIN=account DUMMYROOM=spread bash "$HERE/load.sh" "login_$RATE" $BOTS $RATE $DUR "--login account --profile idle --town-wander" || { echo "[login] $RATE 실패"; LOGIN_FAIL=1; }
done
echo "[login] 결과: $OUT"
exit ${LOGIN_FAIL:-0}   # 한 단계라도 실패하면 1(SV6) — 단계는 끝까지 돈다
