# 사냥터 세 갈래 길(GP4, D-349) 무리 합류 측정 — pack_size.sh가 서버를 띄운다.
# DummySpawnZone(입장 순서 = 구역 순서)으로 시험 계정을 서·동 초원 스폰 지점 한가운데에 번갈아 넣고,
# 그 무리에서 나와 가장 가까운 늑대(실제 플레이어가 먼저 치는 늑대)를 한 번 때린 뒤 WINDOW_S초 동안 나를 공격한 다른 늑대 수를 센다.
# (처음 판은 무리 중심에서 가장 먼 늑대를 쳤는데, 스폰 반경 1200·호출 반경 600에서는 그 늑대 곁에 동료가 거의 없어 0만 나왔다.)
# 무리 밀도(늑대마다 600 안의 동료 수 평균)도 함께 남긴다 — 어느 늑대를 치느냐와 무관한 값.
# 첫 호출 응답 수는 서버 Debug 로그 "무리 호출 monster=… target=<나> 응답 N마리"에서 읽는다(없으면 0 — 응답이 0이면 로그가 없음).
# 늑대(1001)는 선공하지 않으므로(AggroRangeCm 0) 지점 한가운데에 서도 먼저 덤비지 않는다.
# 사용: python -I -X utf8 pack_size_probe.py <포트> <Logic.json> <로그 폴더> <회차 수>
import json, math, os, re, statistics, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from monster_ai_test import AiClient, hit, log, mk  # noqa: E402  (같은 원시 소켓 클라이언트·때리기 재사용)

WOLF = 1001
PACK_RADIUS = 2000.0   # 스폰 지점 반경 1200 + 배회 500 + 여유 — 이 안의 늑대를 그 지점 무리로 본다
WINDOW_S = 3.0         # 때린 뒤 합류를 보는 시간(불려 온 늑대는 6m를 1.5초 안에 달려옴 — 길게 두면 시험 계정이 죽음)
ACCOUNTS = ["Test1", "Test2", "Test3", "Test4"]   # 돌아가며 써서 HP가 회복될 시간을 준다


def spawn_points(logic_path):
    """서·동 초원(meadow_w·meadow_e)의 늑대 스폰 지점 중심을 pointId 순으로."""
    d = json.load(open(logic_path, encoding="utf-8"))
    out = {"meadow_w": [], "meadow_e": []}
    for m in sorted(d["markers"], key=lambda m: m["pointId"]):
        if m["type"] == "MonsterSpawn" and m.get("zoneName") in out:
            out[m["zoneName"]].append((m["position"]["x"], m["position"]["y"]))
    return out


def trial_order(points, rounds):
    """입장 순서 — 서·동을 번갈아, 같은 지점은 한 바퀴(22회) 뒤에 다시 온다. pack_size.sh의 ZONES와 같은 순서."""
    order = []
    for _ in range(rounds):
        for w, e in zip(points["meadow_w"], points["meadow_e"]):
            order.append(("W", w))
            order.append(("E", e))
    return order


def latest_log(log_dir):
    """서버 콘솔 출력 사본(pack_size.sh가 로그 폴더 옆에 남김). 로그 파일(logs/*.log)은 서버가 독점으로 열어 읽을 수 없다."""
    path = os.path.join(log_dir, "..", "server_console.txt")
    return path if os.path.exists(path) else None


def first_call_answer(log_dir, monster_id, player_id):
    path = latest_log(log_dir)
    if path is None:
        return None
    pat = re.compile(rf"무리 호출 monster=\d+ target={player_id} 응답 (\d+)마리")
    found = pat.findall(open(path, encoding="utf-8", errors="replace").read())
    return int(found[0]) if found else 0


def revive_if_dead(c):
    """죽어 있으면 부활 대기 뒤 CS_REVIVE — 다음 회차를 HP가 찬 상태로 시작하게 한다."""
    if not c.dead:
        return False
    c.pump(c.revive_delay / 1000.0 + 0.3)
    c.send(mk.CS_REVIVE)
    c.pump_until(lambda: not c.dead, 10.0, "부활")
    return True


def run_trial(port, k, side, center, log_dir):
    c = AiClient(ACCOUNTS[k % len(ACCOUNTS)], port).enter()
    c.pump(1.5)
    if revive_if_dead(c):   # 지난 회차에 죽은 채 나간 계정 — 부활하면 마을로 가므로 이 회차는 건너뜀
        log(f"#{k} {side} 죽은 채 입장 — 부활 후 건너뜀")
        c.close(rst=False); c.pump(0.5)
        return None
    pack = {i: o for i, o in c.of_template(WOLF).items() if math.hypot(o[1] - center[0], o[2] - center[1]) <= PACK_RADIUS}
    if len(pack) < 2:
        log(f"#{k} {side} 무리 {len(pack)}마리 — 건너뜀")
        c.close(rst=False); c.pump(0.5)
        return None
    def mates(i):
        return sum(1 for j, o in pack.items() if j != i and math.hypot(o[1] - pack[i][1], o[2] - pack[i][2]) <= 600)
    density = sum(mates(i) for i in pack) / len(pack)
    edge = min(pack, key=lambda i: math.hypot(pack[i][1] - center[0], pack[i][2] - center[1]))   # 나와 가장 가까운 늑대
    near600 = mates(edge)
    t_hit = time.time()
    if not hit(c, edge):
        log(f"#{k} {side} 때리기 실패")
        c.close(rst=False); c.pump(0.5)
        return None
    c.pump(WINDOW_S)
    joined = {a[1] for a in c.attacks if a[0] >= t_hit and a[3] == c.id and a[1] != edge and a[1] in pack}
    died = c.dead
    revive_if_dead(c)
    c.close(rst=False)
    c.pump(0.8)   # 서버 로그가 파일에 쓰일 시간
    first = first_call_answer(log_dir, edge, c.id)
    r = {"k": k, "side": side, "pack": len(pack), "density": round(density, 2), "near600": near600, "first": first, "joined": len(joined), "dead": died}
    log(f"#{k} {side} 무리 {len(pack)} · 밀도 {density:.2f} · 600 안 {near600} · 첫 호출 {first} · {WINDOW_S:.0f}초 합류 {len(joined)}{' · 사망' if died else ''}")
    return r


def summary(rows, side):
    rs_ = [r for r in rows if r["side"] == side]
    if not rs_:
        return f"{side}: 0회"
    def stat(key):
        v = [r[key] for r in rs_ if r[key] is not None]
        return f"{statistics.mean(v):.2f}(중앙 {statistics.median(v):g}, 최소 {min(v)}, 최대 {max(v)})" if v else "-"
    alone = sum(1 for r in rs_ if r["joined"] == 0)
    return (f"{side}: {len(rs_)}회 · 무리 {stat('pack')} · 밀도 {stat('density')} · 600 안 {stat('near600')} · 첫 호출 {stat('first')} · "
            f"{WINDOW_S:.0f}초 합류 {stat('joined')} · 혼자 남은 회차 {alone}")


def main():
    port, logic, log_dir, rounds = int(sys.argv[1]), sys.argv[2], sys.argv[3], int(sys.argv[4])
    order = trial_order(spawn_points(logic), rounds)
    rows = []
    for k, (side, center) in enumerate(order):
        try:
            r = run_trial(port, k, side, center, log_dir)
        except Exception as e:   # 한 회차의 연결 문제로 측정 전체를 버리지 않는다
            log(f"#{k} {side} 예외 {e}")
            r = None
        if r:
            rows.append(r)
        time.sleep(0.5)
    print("SUMMARY " + summary(rows, "W"), flush=True)
    print("SUMMARY " + summary(rows, "E"), flush=True)
    json.dump(rows, open(os.path.join(log_dir, "..", "pack_rows.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
