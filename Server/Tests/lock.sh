#!/bin/bash
# 공유 실행 자원 잠금을 손으로 잡고 푼다(AI 협업 기반, D-341) — 사람·대화형 작업(PIE, 에디터 에셋 수정 등)용. 시험 스크립트는 env.sh의 acquire_lock을 쓴다.
# 사용: JH_LOCK_OWNER="<담당>" bash lock.sh hold <자원> "<목적>"   → 토큰을 출력(풀 때 필요하니 기억해 둔다)
#       bash lock.sh release <자원> <토큰>                       → 그 토큰으로 잡은 잠금만 풂
#       bash lock.sh status
#       bash lock.sh force-release <자원>                         → 담당이 사라졌을 때만, 사용자 확인 뒤(손으로 잡은 잠금은 PID가 없어 자동 정리되지 않음)
# 자원: test-accounts, ue-editor, runner-ports
set -u
source "$(cd "$(dirname "$0")" && pwd)/env.sh"
case "${1:-status}" in
  hold)    t="$(acquire_lock "$2" "${3:-}" hold)" && echo "잡음: $2 — 토큰 $t (풀 때: bash Server/Tests/lock.sh release $2 $t)" ;;
  release) if release_lock "$2" "${3:-}"; then echo "풂: $2"; else echo "토큰이 다름 — $2는 다른 담당이 잡고 있음(풀지 않음)"; exit 1; fi ;;
  force-release) lock_name_ok "$2" || exit 1; echo "강제로 풂: $2 — $(lock_info "$2" | grep -v '^token=' | tr '\n' ' ')"; rm -rf "$LOCK_DIR/$2.lock" "$LOCK_DIR/$2.reap" ;;
  status)
    mkdir -p "$LOCK_DIR"; found=0
    for d in "$LOCK_DIR"/*.lock "$LOCK_DIR"/*.reap; do
      [ -e "$d" ] || continue; found=1; n="$(basename "$d" .lock)"
      case "$d" in *.reap) echo "$(basename "$d") [정리 중 — 60초 넘게 남으면 다음 시도 때 치워짐]"; continue ;; esac
      [ -f "$d" ] && { echo "$n [옛 형식 파일 — 담당이 없으면 사용자 확인 뒤 force-release]"; continue; }
      if [ ! -f "$d/info" ]; then echo "$n [정보 없음 — 잡는 중이거나 잡다 죽음. 오래 남으면 사용자 확인 뒤 force-release]"; continue; fi
      if lock_alive "$n"; then s="유효"; else s="죽음(다음 시도 때 지워짐)"; fi
      echo "$n [$s] $(lock_info "$n" | grep -v '^token=' | tr '\n' ' ')"
    done
    [ "$found" = "1" ] || echo "잡힌 잠금 없음" ;;
  *) echo "사용: lock.sh hold <자원> <목적> | release <자원> <토큰> | status | force-release <자원>"; exit 1 ;;
esac
