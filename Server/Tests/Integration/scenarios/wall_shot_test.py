# 벽 너머 공격 원시 소켓 시험. wall_shot.sh가 서버를 띄운다 — Test1(활)을 제단 화로 뒤에, 건너편 숲 우두머리 자리에 사제 1008을 둔다.
# 여기서 벽은 서버가 보는 벽(내비메시가 끊긴 곳)이고, 화로 같은 낮은 물체도 들어간다.
# 벽에 가렸는지는 서버와 같은 판정(NavGenerator --query의 ray)으로 시험이 직접 확인한 뒤 기대값을 정한다.
# 사용: python -I -X utf8 wall_shot_test.py <포트>
import math, os, subprocess, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "lib")]
import movekit as mk
from monster_ai_test import AiClient, BOLT, SEEKER

SERVER = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
NAV_TOOL = os.path.join(SERVER, "Binaries", "Debug", "NavGenerator.exe")
NAV = os.path.join(SERVER, "Data", "Map", "Continent01", "Continent01_Geo.nav")
PRIEST, MELEE = 1008, (1001, 1002, 1007)
ZONE_SLOT, ZONE_CAST_RANGE = 1, 1500.0   # 3002 화살비(반경 400)
RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append(ok)
    print(f"{'PASS' if ok else 'FAIL'} {name} {detail}", flush=True)


def rays(pairs):
    """[(한쪽 xyz, 다른 쪽 xyz)]마다 (막히지 않았나, 광선이 간 비율). 비율 -1은 근처에 걷는 바닥이 없음."""
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as f:
        for i, (a, b) in enumerate(pairs):
            f.write(f"ray {i} {' '.join(f'{v:.1f}' for v in (*a, *b))}\n")
    try:
        out = subprocess.run([NAV_TOOL, "--query", NAV, f.name], capture_output=True, text=True, timeout=30).stdout
    finally:
        os.unlink(f.name)
    result = {int(c[1]): (c[2] == "1", float(c[3])) for c in (line.split(",") for line in out.splitlines()) if c[0] == "ray"}
    return [result[i] for i in range(len(pairs))]


def rays_clear(pairs):
    return [clear for clear, _ in rays(pairs)]


def me(c):
    return (c.x, c.y, c.z)


def at(c, oid):
    return c.objects[oid][1:4]


def hits_on(c, victim, since):
    return [d for d in c.damages if d[0] >= since and d[1] == c.id and d[2] == victim]


def shoot(c, victim):
    """활 기본 공격 한 번. (거부 사유(받아들여졌으면 0), 준 피해 수)"""
    since = time.time()
    c.attack(victim, *at(c, victim)[:2])
    seq = c.attack_seq
    c.pump(2.6)   # 놓기 1.2초 + 비행 + 여유
    return c.cast_results.get(seq, (0, None))[1], len(hits_on(c, victim, since))


def melee_mobs(c):
    return [oid for kind in MELEE for oid in c.of_template(kind)]


def zone_spot(c):
    """벽을 사이에 두고 장판 반경 안에 드는 (몬스터, 장판 지점). 내 사거리 안에서 양쪽이 모두 걷는 바닥이고 서로 막힌 것만 고른다."""
    spots = []
    for oid in melee_mobs(c):
        vx, vy, vz = at(c, oid)
        for r in (200, 250, 300, 350, 380):
            for a in (math.radians(d) for d in range(0, 360, 5)):
                p = (vx + math.cos(a) * r, vy + math.sin(a) * r, vz)
                if math.hypot(p[0] - c.x, p[1] - c.y) <= ZONE_CAST_RANGE - 20:
                    spots.append((oid, p))
    lines = rays([(at(c, oid), p) for oid, p in spots])
    return next((s for s, (clear, reach) in zip(spots, lines) if not clear and reach >= 0), None)


def cast_zone(c, victim, point):
    since = time.time()
    c.attack(0, point[0], point[1], slot=ZONE_SLOT)
    seq = c.attack_seq
    c.pump(4.0)   # 장판 3초 + 여유
    return c.cast_results.get(seq, (0, None))[1], len(hits_on(c, victim, since))


def player_shots(c, priest):
    """대상 지정 공격은 서버가 사거리만 본다. 내비메시는 낮은 물체도 벽으로 보므로 가려졌는지는 클라이언트가 거른다."""
    reason, hits = shoot(c, priest)
    check("서버는 활 기본 공격의 벽을 보지 않는다", reason == 0 and hits == 1, f"사유 {reason} 피해 {hits}번")


def zone_shots(c):
    spot = zone_spot(c)
    check("시험 자리: 장판 반경 안에서 벽 뒤에 있는 몬스터가 있다", spot is not None, f"근접 몬스터 {len(melee_mobs(c))}마리")
    if spot is None:
        return
    victim, point = spot
    reason, hits = cast_zone(c, victim, point)
    check("벽 건너 장판은 시전되지만 벽 뒤 몬스터를 맞히지 않는다", reason == 0 and hits == 0, f"사유 {reason} 피해 {hits}번")
    c.pump(2.0)   # 재사용 5초
    reason, hits = cast_zone(c, victim, at(c, victim))
    check("몬스터 발밑에 놓은 장판은 맞힌다", reason == 0 and hits >= 1, f"사유 {reason} 피해 {hits}번")


def wake(c, priest):
    """사제가 나를 쫓게 한다. 화살비는 벽 너머에도 놓을 수 있으므로 발밑에 놓아 맞힌다."""
    reason, hits = cast_zone(c, priest, at(c, priest))
    check("벽 너머 몬스터 발밑에 놓은 장판은 맞힌다", reason == 0 and hits >= 1, f"사유 {reason} 피해 {hits}번")


def monster_shots(c, priest, seconds=22.0):
    """장판에 맞은 사제가 벽 뒤의 나를 쫓는다. 가려진 동안에는 쏘지 않고, 보이는 자리까지 와서 쏘아야 한다."""
    shots = []   # (스킬, 가려짐)
    seen = len(c.attacks)
    end = time.time() + seconds
    while time.time() < end and sum(1 for s in shots if not s[1]) < 3:
        c.pump(0.1)
        for t, attacker, skill, target, dist in c.attacks[seen:]:
            if attacker == priest and skill in (BOLT, SEEKER):
                shots.append((skill, not rays_clear([(at(c, priest), me(c))])[0]))
        seen = len(c.attacks)
    walled = [s for s, hidden in shots if hidden]
    check("몬스터는 벽에 가려진 동안 원거리 공격을 하지 않는다", not walled, f"가려진 채 {len(walled)}번 {walled[:5]} / 전체 {len(shots)}번")
    check("몬스터가 보이는 자리까지 다가와 공격한다", len(shots) - len(walled) >= 1, f"{len(shots) - len(walled)}번")

    if rays_clear([(me(c), at(c, priest))])[0]:
        reason, hits = shoot(c, priest)
        check("보이는 몬스터는 활 기본 공격에 맞는다", reason == 0 and hits == 1, f"사유 {reason} 피해 {hits}번")
    else:
        check("보이는 몬스터는 활 기본 공격에 맞는다", False, "끝까지 가려져 있어 보지 못함")


def enter(port):
    """들어올 때마다 다음 구역에 놓인다(DummySpawnZone 순서)."""
    c = AiClient("Test1", port).enter()
    c.pump(1.0)
    return c


def main():
    port = int(sys.argv[1])
    c = enter(port)
    priests = c.of_template(PRIEST)
    check("시험 자리: 사제가 보인다", len(priests) == 1, f"{len(priests)}마리")
    priest = next(iter(priests))
    check("시험 자리: 사제가 활 사거리 안의 벽 뒤에 있다", c.dist_to(priest) < 1800 and not rays_clear([(me(c), at(c, priest))])[0],
          f"거리 {c.dist_to(priest):.0f}")
    player_shots(c, priest)
    wake(c, priest)
    monster_shots(c, priest)
    c.close(rst=False)
    time.sleep(2.0)   # 퇴장 저장이 끝난 뒤 다시 로그인

    c = enter(port)
    zone_shots(c)
    c.close(rst=False)
    print(f"{sum(RESULTS)}/{len(RESULTS)} 통과")
    sys.exit(0 if RESULTS and all(RESULTS) else 1)


if __name__ == "__main__":
    main()
