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
CONFIG_SRC="$SERVER_ROOT/Data/Config/ServerConfig.ini"   # 실행마다 이 파일을 복사해 고친 뒤 --config로 넘긴다([Paths]는 Server 루트 기준이라 복사해도 같은 곳)
METRICS_CSV="$SERVER_ROOT/Saved/metrics.csv"   # 서버가 [Paths] SavedDir에 이어 쓰는 지표
DATATABLE_DIR="$REPO/Common/DataTable"
RESULTS_ROOT="$SERVER_ROOT/PerfResults"

# 시험 DB(sqlcmd) — 한글 주석이 있는 .sql은 -f 65001이 필요하다
DB_SERVER=".\\SQLEXPRESS"
DB_NAME="GameServer"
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
