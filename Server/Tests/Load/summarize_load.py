# load.sh 결과 요약: 봇이 다 들어온 구간(players >= 봇 수)의 틱 지연·틱 본문·잡 대기를 (있으면) 비교 실행과 나란히 본다.
# 사용: python -I -X utf8 summarize_load.py <결과 폴더> <봇 수> [비교 결과 폴더]   → <결과 폴더>/summary.txt에도 남긴다
# 옛 PerfData/2026-11-22_Q1/summarize_load.py(Q1·B2 폴더를 고정으로 비교)를 폴더 인자로 바꾼 것(CC4-0, D-319).
import csv, os, re, statistics, sys

run, bots = sys.argv[1], int(sys.argv[2])
compare = sys.argv[3] if len(sys.argv) > 3 else None
out = []
failed = False


def read(path):
    with open(path, encoding="utf-8") as source:
        rows = [r for r in csv.DictReader(source) if int(float(r["players"])) >= bots]
    if not rows:
        raise ValueError(f"목표 {bots}명 이상인 서버 표본 없음")
    late = [float(r["tick_late_p99_ms"]) for r in rows]
    body = [float(r["tick_body_p99_ms"]) for r in rows]
    wait = [float(r["job_wait_p99_ms"]) for r in rows]
    return len(rows), statistics.median(late), max(late), statistics.median(body), max(body), max(wait)


for label, folder in (("이번", run), ("비교", compare)):
    if not folder:
        continue
    args = os.path.join(folder, "args.txt")
    if os.path.exists(args):
        with open(args, encoding="utf-8", errors="replace") as source:
            if re.search(r"^load(?:test)? exit [1-9]", source.read(), re.M):
                out.append(f"{label} 실행 실패 · 아래 수치는 원인 확인용")
                failed = True
    try:
        n, late_med, late_max, body_med, body_max, wait_max = read(os.path.join(folder, "server_metrics.csv"))
        out.append(f"{label} {folder}: 표본 {n}행(players >= {bots}), 틱 지연 p99 중앙값 {late_med:.1f}ms(최대 {late_max:.1f}), "
                   f"틱 본문 p99 중앙값 {body_med:.2f}ms(최대 {body_max:.2f}), 잡 대기 p99 최대 {wait_max:.0f}ms")
    except Exception as e:
        out.append(f"{label} {folder}: 읽지 못함 ({e})")
        failed = True
    console = os.path.join(folder, "loadtest_console.txt")
    if os.path.exists(console):
        text = open(console, encoding="utf-8", errors="replace").read()
        if "[summary] result=FAIL" in text:
            failed = True
        for key in ("target=", "server_pid=", "result=", "attempts=", "login   p50", "ping   p50", "moveCorrected=", "room:"):
            m = re.search(r"\[summary\] [^\n]*" + re.escape(key) + r"[^\n]*", text)
            if m:
                out.append(f"  {label} {m.group(0)}")

logs = [os.path.join(run, "logs", f) for f in os.listdir(os.path.join(run, "logs"))] if os.path.isdir(os.path.join(run, "logs")) else []
warn = err = 0
last = ""
for p in logs:
    for line in open(p, encoding="utf-8", errors="replace"):
        warn += " WARN " in line
        err += " ERROR " in line
        if "[metrics]" in line:
            last = line
out.append(f"이번: 서버 로그 ERROR {err}줄 · WARN {warn}줄")
pick = re.findall(r"sessions=\d+|players=\d+|itemOp\([^)]*\)=\S+ \S+|login\(total kick/busy/forced\)=\S+|world\(channels/roster/chMax\)=\S+|roomMove\([^)]*\)=\S+ \S+|"
                  r"move\([^)]*\)=\S+|roomsAlive=\d+|rooms=\d+|quest\([^)]*\)=\S+ \S+ \S+|auction\([^)]*\)=\S+", last)
out.append("이번 마지막 [metrics]: " + " ".join(pick))
print("\n".join(out))
open(os.path.join(run, "summary.txt"), "w", encoding="utf-8").write("\n".join(out) + "\n")
sys.exit(1 if failed else 0)
