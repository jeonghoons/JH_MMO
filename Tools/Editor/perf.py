"""PIE 클라이언트 성능 측정: 시점 고정 → 대기 → csvprofile 구간 기록 → 평균·하위 1% 계산.

사용: python Tools/Editor/perf.py <라벨> <x_m> <y_m> <z_m> <pitch> <yaw> [대기초=8] [측정초=30] [--top] [--cols]
      python Tools/Editor/perf.py <라벨> player [대기초] [측정초]      (플레이어 시점 그대로)
      python Tools/Editor/perf.py exec "<콘솔 명령>" ["<명령>" ...]     (PIE 콘솔 명령만 실행)
"""
import glob
import json
import os
import sys
import time

from mcp_client import McpClient
from step import world_step

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CSV_DIR = os.path.join(ROOT, "UEClient", "JM", "Saved", "Profiling", "CSV")


def pct(sorted_vals, p):
    return sorted_vals[min(len(sorted_vals) - 1, int(len(sorted_vals) * p))]


def analyze(path, label):
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = [ln.rstrip("\n") for ln in f if ln.strip()]
    # 헤더는 첫 줄 또는 끝쪽(HasHeaderRowAtEnd)에 있다. 숫자가 아닌 칸이 가장 많은 줄을 헤더로 본다.
    header = None
    for ln in (lines[0], lines[-2] if len(lines) > 1 else "", lines[-1]):
        cells = ln.split(",")
        if "FrameTime" in cells:
            header = cells
            break
    if header is None:
        print("ERROR 헤더에 FrameTime 없음:", lines[0][:300])
        return
    rows = []
    for number, ln in enumerate(lines):
        cells = ln.split(",")
        if number > 0 and "FrameTime" in cells:
            break   # 끝쪽 헤더 뒤는 프레임이 아니라 정보 줄이다. 읽으면 없는 멈춤이 생긴다
        # 열은 기록 중에 늘어난다(헤더가 끝에 있는 이유) — 앞쪽 행은 칸 수가 적으므로 FrameTime 칸만 있으면 받는다
        if cells == header or len(cells) <= header.index("FrameTime"):
            continue
        try:
            float(cells[header.index("FrameTime")])
        except ValueError:
            continue
        rows.append(cells)
    rows = rows[5:]  # 기록 시작 직후 몇 프레임 제외

    def col(name):
        if name not in header:
            return None
        i = header.index(name)
        out = []
        for r in rows:
            if i >= len(r):
                continue
            try:
                out.append(float(r[i]))
            except ValueError:
                pass
        return out

    ft = col("FrameTime")
    s = sorted(ft)
    avg = sum(ft) / len(ft)
    worst1 = s[int(len(s) * 0.99):]  # 가장 느린 1% 프레임
    low1 = sum(worst1) / len(worst1)
    res = {"label": label, "frames": len(ft), "sec": round(sum(ft) / 1000.0, 1),
           "fps_avg": round(1000.0 / avg, 1), "frame_ms_avg": round(avg, 2),
           "fps_1pct_low": round(1000.0 / low1, 1), "frame_ms_p99": round(pct(s, 0.99), 2), "frame_ms_max": round(s[-1], 2),
           # 합격선(Docs/QA/Testing.md)의 세 값: 60fps에 모자란 비율, 60ms 넘는 멈춤의 분당 횟수와 시간 비율
           "mvp60_pct": round(max(0.0, 100.0 * (1.0 - 1000.0 / avg / 60.0)), 2),
           "hitches_per_min": round(sum(x > 60.0 for x in ft) / (sum(ft) / 60000.0), 2),
           "hitch_time_pct": round(100.0 * sum(x for x in ft if x > 60.0) / sum(ft), 2)}
    for key, name in (("game_ms", "GameThreadTime"), ("render_ms", "RenderThreadTime"), ("gpu_ms", "GPUTime"), ("rhi_ms", "RHIThreadTime"),
                      ("draw_calls", "RHI/DrawCalls"), ("prims", "RHI/PrimitivesDrawn")):
        v = col(name)
        if v:
            res[key] = round(sum(v) / len(v), 2 if key.endswith("_ms") else 0)
    res["csv"] = os.path.basename(path)
    print(json.dumps(res, ensure_ascii=False))
    if "--top" in sys.argv:
        # 어디가 막히는지: 스레드별 구간 평균(ms) 상위
        for prefix in ("Exclusive/GameThread/", "Exclusive/RenderThread/"):
            tops = []
            for name in header:
                if name.startswith(prefix):
                    v = col(name)
                    if v:
                        tops.append((sum(v) / len(v), name[len(prefix):]))
            tops.sort(reverse=True)
            print(prefix, ", ".join("%s %.2f" % (n, a) for a, n in tops[:9]))
        for name in ("RenderThreadTime_CriticalPath", "GameThreadTime_CriticalPath", "RenderThreadIdle/Total", "RenderThreadIdle/GPUQuery", "RenderThreadIdle/SwapBuffer", "CPUUsage_Process", "GPUMem/LocalUsedMB", "GPUMem/LocalBudgetMB", "ActorCount/JMPlayer", "Ticks/SkeletalMeshComponent"):
            v = col(name)
            if v:
                print("  %s %.2f" % (name, sum(v) / len(v)))
    if "--cols" in sys.argv:
        print("COLUMNS", ", ".join(header))


def main():
    client = McpClient("perf")

    def step(name, args):
        return world_step(client, name, json.dumps(args))[:400]

    if sys.argv[1] == "exec":
        print(step("pie_exec", {"cmds": sys.argv[2:]}))
        return
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    label = args[0]
    if args[1] == "player":
        print(step("pie_view", {"clear": True}))
        rest = args[2:]
    else:
        x, y, z, pitch, yaw = (float(v) for v in args[1:6])
        print(step("pie_view", {"x": x, "y": y, "z": z, "pitch": pitch, "yaw": yaw}))
        rest = args[6:]
    wait = float(rest[0]) if len(rest) > 0 else 8.0
    span = float(rest[1]) if len(rest) > 1 else 30.0
    print(step("pie_exec", {"cmds": ["t.MaxFPS 0", "r.VSync 0"]}))
    time.sleep(wait)
    before = set(glob.glob(os.path.join(CSV_DIR, "*.csv")))
    step("pie_exec", {"cmds": ["csvprofile start"]})
    time.sleep(span)
    step("pie_exec", {"cmds": ["csvprofile stop"]})
    new = []
    for _ in range(20):
        time.sleep(1.0)
        new = sorted(set(glob.glob(os.path.join(CSV_DIR, "*.csv"))) - before)
        if new:
            break
    if not new:
        print("ERROR 새 CSV가 없음:", CSV_DIR)
        return
    time.sleep(1.5)
    analyze(new[-1], label)


if __name__ == "__main__":
    main()
