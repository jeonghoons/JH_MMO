#!/bin/bash
# 시험(Integration·Load) 공용 경로 — 저장소 구조가 바뀌면 이 파일만 고친다(CC4, D-319). 실행기는 source로 읽는다.
# Git Bash에서 쓴다(cygpath). 결과는 git 제외 폴더 Server/PerfResults/(D-320·D-322)에 쌓인다.

TESTS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$TESTS_DIR/../.." && pwd)"
SERVER_ROOT="$REPO/Server"

# 서버·봇은 작업 폴더와 무관하게 exe 기준으로 설정·데이터를 찾는다(CC4d, D-320). 실행기는 결과가 섞이지 않게 Server/Saved에서 띄운다
SERVER_CWD="$SERVER_ROOT/Saved"
SERVER_EXE_DEBUG="$SERVER_ROOT/Binaries/Debug/GameServer.exe"      # 빌드 출력(CC4a, Directory.Build.props)
SERVER_EXE_RELEASE="$SERVER_ROOT/Binaries/Release/GameServer.exe"
BOT_EXE="${BOT_EXE:-$SERVER_ROOT/Binaries/Release/DummyClient.exe}"   # 봇(CC4b: 옛 LoadTest.exe = DummyClient 기본 창 없는 모드), BOT_EXE=로 바꿀 수 있음
CONFIG_SRC="${CONFIG_SRC:-$SERVER_ROOT/Data/Config/ServerConfig.ini}"   # 실행마다 이 파일을 복사해 고친 뒤 --config로 넘긴다([Paths]는 Server 루트 기준이라 복사해도 같은 곳)
METRICS_CSV="$SERVER_ROOT/Saved/metrics.csv"   # 서버가 [Paths] SavedDir에 이어 쓰는 지표
DATATABLE_DIR="$REPO/Common/DataTable"
RESULTS_ROOT="$SERVER_ROOT/PerfResults"

# 시험 DB(sqlcmd) — 한글 주석이 있는 .sql은 -f 65001이 필요하다
DB_SERVER=".\\SQLEXPRESS"
# 다른 DB로 돌리려면 JH_TEST_DB=<이름>. 서버도 같은 DB에 붙도록 연결 문자열을 함께 바꾼다(기본은 설정 파일의 GameServer)
export JH_TEST_DB="${JH_TEST_DB:-GameServer}"
DB_NAME="$JH_TEST_DB"
if [ "$DB_NAME" != "GameServer" ]; then
  [[ "$DB_NAME" =~ ^GameServer_[A-Za-z0-9]+$ ]] || { echo "JH_TEST_DB 이름이 잘못됨: $DB_NAME" >&2; exit 1; }
  export JH_DB_CONNECTION="Driver={ODBC Driver 17 for SQL Server};Server=$DB_SERVER;Database=$DB_NAME;Trusted_Connection=Yes;"
fi
sql_file() { sqlcmd -S "$DB_SERVER" -d "$DB_NAME" -E -I -b -f 65001 -h -1 -W -i "$(cygpath -w "$1")"; }

# 로그 폴더처럼 설정 파일에 넣는 경로는 슬래시 Windows 경로로(sed 치환에 역슬래시를 쓰지 않으려고)
winpath() { cygpath -m "$1"; }

# 이 실행이 띄운 GameServer.exe의 Windows PID(명령줄에 이 실행 폴더 이름이 있는 것만 — 다른 서버는 건드리지 않음)
server_pid_for() {
  powershell -NoProfile -Command "(Get-CimInstance Win32_Process -Filter \"Name='GameServer.exe'\" | Where-Object { \$_.CommandLine -like '*$1*' } | Select-Object -First 1).ProcessId" | tr -d '\r'
}

wait_port() {   # wait_port <포트> — 열릴 때까지 최대 60초
  for i in $(seq 1 60); do
    if (exec 3<>/dev/tcp/127.0.0.1/$1) 2>/dev/null; then return 0; fi
    sleep 1
  done
  return 1
}

# 정상 종료(CC3, D-330): 서버 표준 입력을 제어 파일에 이어 두고 "quit" 한 줄로 끈다(taskkill /F 대신 — 종료 경로도 매번 시험된다).
#   띄울 때: : > "$CTL"; tail -f "$CTL" | "$EXE" ... > 콘솔.txt 2>&1 &
#   stop_server_quit <Windows PID> <CTL> [상한 초=40] — quit을 쓰고 프로세스가 끝나기를 기다린다. 상한을 넘기면 강제로 끄고 1(실패)을 돌려준다.
#   끝난 뒤 제어 파일에 한 줄을 더 써서 tail이 닫힌 파이프에 쓰다 끝나게 한다(그래야 wait가 돌아온다).
stop_server_quit() {
  local wpid="$1" ctl="$2" limit="${3:-40}" i rc=1
  echo quit >> "$ctl"
  for i in $(seq 1 $((limit * 4))); do
    if ! tasklist //FI "PID eq $wpid" //NH 2>/dev/null | grep -q GameServer.exe; then rc=0; break; fi
    sleep 0.25
  done
  [ "$rc" = "0" ] || taskkill //F //PID "$wpid" > /dev/null 2>&1
  sleep 1.2; echo >> "$ctl"
  return $rc
}

# ── 공유 실행 자원 잠금(AI 협업 기반, D-341) ─────────────────────────────────────────────
# 여러 세션(Claude·Codex·사용자)이 시험 계정·UE 에디터·시험 포트를 동시에 쓰지 않게 한다.
# 잠금 = 디렉터리 Server/Saved/locks/<자원>.lock/ (mkdir은 원자적이라 동시에 잡아도 하나만 성공), 안의 info = 담당·목적·시작·PID·프로그램·토큰.
#   자원: test-accounts(시험 계정 Test1~4), ue-editor(UE 에디터 — 에셋 수정·PIE), runner-ports(회귀·부하 실행기의 포트 8888·8890·8897)
#   스크립트: acquire_lock <자원> <목적> || exit 1  — 이 셸이 끝날 때(EXIT) 잡은 잠금을 모두 푼다. 담당 이름은 JH_LOCK_OWNER(없으면 "셸").
#   사람·대화형 작업(PIE 등)은 Server/Tests/lock.sh hold|release|status (hold가 출력한 토큰으로만 풀림).
#   죽은 잠금(잡은 프로세스가 없음)은 다음 시도 때 정리한다 — 정리는 <자원>.reap 디렉터리를 잡은 한 명만, 다시 확인한 뒤에 한다.
#   프로세스 조회가 실패하면 살아 있는 것으로 본다(잘못 지우는 것보다 기다리는 편이 안전).
#   남은 위험(협력하는 시험 도구 수준이라 받아들임): 같은 프로그램(bash.exe)이 죽은 담당의 PID를 재사용하면 그 잠금이 유효로 남음 — 시작 시각은 대조하지 않음
#   (status로 보고 사용자 확인 뒤 force-release), 같은 토큰으로 동시에 두 번 풀면 그 사이 새 담당의 잠금이 지워질 수 있음,
#   죽은 잠금을 정리하던 담당이 토큰 확인 뒤 60초 넘게 멈췄다 깨어나면 그 사이 새로 잡힌 잠금을 지울 수 있음(막으려면 세대 번호가 필요 — 과함).
# git worktree에서 불러도 메인 작업 폴더의 잠금을 쓴다(공통 .git의 부모 = 메인 작업 폴더). git을 못 쓰면 이 작업 트리
MAIN_REPO="$(git -C "$REPO" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)" && MAIN_REPO="$(cygpath -u "$(dirname "$MAIN_REPO")")" || MAIN_REPO="$REPO"
LOCK_DIR="$MAIN_REPO/Server/Saved/locks"
LOCK_NAMES="test-accounts ue-editor runner-ports"
_HELD_LOCKS=""
lock_name_ok() { local n; for n in $LOCK_NAMES; do [ "$1" = "$n" ] && return 0; done; [[ "$1" =~ ^zz-[A-Za-z0-9_-]+$ ]] && return 0; echo "모르는 잠금 이름: $1 (쓸 수 있는 것: $LOCK_NAMES)" >&2; return 1; }   # zz-* = 잠금 자체 시험용
lock_info() { cat "$LOCK_DIR/$1.lock/info" 2>/dev/null; }
lock_field() { lock_info "$1" | sed -n "s/^$2=//p"; }
lock_alive() {   # lock_alive <자원> — 0 = 유효(또는 판단 불가), 1 = 죽음
  local d="$LOCK_DIR/$1.lock" pid image out
  [ -d "$d" ] || return 1
  [ -f "$d/info" ] || return 0   # info가 없음 = 쓰는 중이거나 쓰다 죽음 — 자동으로 지우지 않는다(늦게 게시한 담당과 겹치지 않게). 오래 남으면 status로 보고 사용자 확인 뒤 force-release
  pid="$(lock_field "$1" pid)"; image="$(lock_field "$1" image)"
  [ "$pid" = "0" ] && return 0
  [ -z "$pid" ] && return 1
  out="$(tasklist //FI "PID eq $pid" //FO CSV //NH 2>&1)" || return 0
  echo "$out" | grep -qi "^\"$image\",\"$pid\"" && return 0   # PID와 프로그램 이름이 모두 같아야 유효(PID 재사용 대비)
  return 1   # 명령은 성공했는데 PID·프로그램이 맞는 줄이 없음 = 그 PID가 없거나 다른 프로그램이 씀(안내 문구는 CP949라 글자로 비교하지 않음)
}
_release_held() { local e n t; for e in $_HELD_LOCKS; do n="${e%%:*}"; t="${e#*:}"; release_lock "$n" "$t"; done; }
acquire_lock() {   # acquire_lock <자원> <목적> [hold] — hold면 PID 0(손으로 풀 때까지)·토큰을 출력
  local name="$1" purpose="$2" mode="${3:-}" d pid image token stale r
  lock_name_ok "$name" || return 1
  mkdir -p "$LOCK_DIR"; d="$LOCK_DIR/$name.lock"; r="$LOCK_DIR/$name.reap"
  if [ -f "$d" ]; then echo "잠김: $name — 옛 형식(파일) 잠금이 남아 있음. 담당이 없으면 사용자 확인 뒤 bash Server/Tests/lock.sh force-release $name" >&2; return 1; fi
  if [ "$mode" = "hold" ]; then pid=0; image="-"
  else
    pid="$(cat /proc/$$/winpid 2>/dev/null)"
    [ -n "$pid" ] || { echo "잠금 실패: 이 셸의 Windows PID를 알 수 없음(Git Bash에서 실행)" >&2; return 1; }
    image="$(tasklist //FI "PID eq $pid" //FO CSV //NH 2>/dev/null | head -1 | cut -d'"' -f2)"
    [ -n "$image" ] || { echo "잠금 실패: 이 셸(PID $pid)의 프로그램 이름을 조회하지 못함" >&2; return 1; }
  fi
  token="$(date +%s%N | tail -c 9)$RANDOM"
  for try in 1 2 3; do
    if mkdir "$d" 2>/dev/null; then
      # info는 임시 파일에 다 쓴 뒤 이름 바꾸기로 넣는다(반쯤 쓴 info를 남이 읽지 않게), 실패하면 잠금을 거둔다
      # 이미 info가 있으면 덮지 않는다(mv -n) — 오래 멈췄다 깨어난 담당이 그 사이 남이 다시 잡은 잠금을 가로채지 못하게, 넣은 뒤 토큰으로 다시 확인
      printf 'owner=%s\npurpose=%s\nsince=%s\npid=%s\nimage=%s\ntoken=%s\n' "${JH_LOCK_OWNER:-셸}" "$purpose" "$(date '+%Y-%m-%d %H:%M:%S')" "$pid" "$image" "$token" > "$d/.info.$token" 2>/dev/null \
        && mv -n "$d/.info.$token" "$d/info" 2>/dev/null; rm -f "$d/.info.$token" 2>/dev/null
      if [ "$(lock_field "$name" token)" != "$token" ]; then
        echo "잠금 실패: $name — 정보를 쓰지 못했거나 다른 담당이 먼저 잡음" >&2; return 1
      fi
      if [ "$mode" = "hold" ]; then echo "$token"
      else _HELD_LOCKS="$_HELD_LOCKS $name:$token"; trap _release_held EXIT; fi
      return 0
    fi
    if lock_alive "$name"; then
      echo "잠김: $name — $(lock_info "$name" | grep -v '^token=' | tr '\n' ' ')" >&2
      echo "  다른 담당이 쓰는 중입니다. 끝나기를 기다리거나 담당에게 확인하세요(bash Server/Tests/lock.sh status)." >&2
      return 1
    fi
    # 죽은 잠금 정리 — 정리 권한(reap)을 잡은 한 명만, 잡은 뒤 다시 확인하고 지운다
    stale="$(lock_field "$name" token)"
    [ -n "$stale" ] || continue   # 그 사이 담당이 풀어 잠금이 사라짐(토큰 없음) — 지우지 않고 다시 잡기만 시도
    if mkdir "$r" 2>/dev/null; then
      if ! lock_alive "$name" && [ "$(lock_field "$name" token)" = "$stale" ]; then
        echo "죽은 잠금을 지움: $(lock_info "$name" | grep -v '^token=' | tr '\n' ' ')" >&2
        rm -rf "$d"
      fi
      rmdir "$r"
    else
      # 정리하던 담당이 중간에 죽어 .reap이 60초 넘게 남았으면 치운다
      [ $(( $(date +%s) - $(stat -c %Y "$r" 2>/dev/null || date +%s) )) -gt 60 ] && rmdir "$r" 2>/dev/null
      sleep 1
    fi
  done
  echo "잠김: $name — 다른 담당과 동시에 잡는 중(잠시 뒤 다시 시도)" >&2
  return 1
}
release_lock() {   # release_lock <자원> <토큰> — 그 토큰으로 잡은 잠금만 푼다(스크립트는 잡을 때 받은 토큰으로 EXIT에서 자동)
  lock_name_ok "$1" || return 1
  local d="$LOCK_DIR/$1.lock"
  [ -d "$d" ] || return 0
  if [ -n "${2:-}" ] && [ "$(lock_field "$1" token)" = "$2" ]; then rm -rf "$d"; return 0; fi
  return 1
}
port_free() {   # port_free <포트> — 이미 열려 있으면 그 프로세스를 출력하고 1(남의 서버를 끄지 않는다)
  if (exec 3<>/dev/tcp/127.0.0.1/$1) 2>/dev/null; then
    echo "포트 $1 사용 중: $(powershell -NoProfile -Command "\$c = Get-NetTCPConnection -LocalPort $1 -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1; if (\$c) { \$p = Get-CimInstance Win32_Process -Filter \"ProcessId=\$(\$c.OwningProcess)\"; \"PID \$(\$p.ProcessId) \$(\$p.CommandLine)\" }" | tr -d '\r')" >&2
    return 1
  fi
}
# 시나리오가 할 검사를 다 하고 모두 통과했는지. 아니면 이유를 출력하고 1.
# PASS 수까지 보는 이유: 시나리오가 시작하다 죽거나 검사를 건너뛰면 FAIL 줄이 없어 통과로 보인다. 검사를 더하거나 빼면 실행기의 기대 수도 고친다.
scenario_ok() {   # scenario_ok <시나리오 종료값> <출력 파일> <기대 PASS 수>
  local fails passes
  fails="$(grep -c "^FAIL" "$2")"; passes="$(grep -c "^PASS" "$2")"
  [ "$1" = "0" ] && [ "$fails" = "0" ] && [ "$passes" = "$3" ] && return 0
  echo "시나리오 종료값 $1, PASS $passes/$3, FAIL $fails"
  return 1
}
# 이 실행이 띄운 서버를 끈다: PID를 못 찾았으면 다시 찾고, 그래도 없으면 이 실행의 bash 파이프라인만 끊고 1(남의 서버는 건드리지 않음)
stop_own_server() {   # stop_own_server <WPID 또는 빈 값> <찾을 이름 패턴> <CTL> <SPID>
  local wpid="$1"
  [ -n "$wpid" ] || wpid="$(server_pid_for "$2")"
  if [ -n "$wpid" ]; then stop_server_quit "$wpid" "$3" 40; return $?; fi
  echo "서버 PID를 찾지 못함 — quit을 보내고 이 실행의 파이프라인만 끊음(남은 GameServer가 있으면 직접 확인)" >&2
  echo quit >> "$3"; sleep 5; kill "$4" 2>/dev/null; echo >> "$3"
  return 1
}
