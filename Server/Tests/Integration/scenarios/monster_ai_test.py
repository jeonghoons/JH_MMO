# 몬스터 AI 유형(D-334~337) 원시 소켓 시험. monster_ai.sh가 서버를 띄운다 — BotAccountPrefix=Test·DummyRoom=field·DummySpawnZone으로
# Test 계정을 사냥터 지정 위치에 바로 넣고(입장 순서 = 구역 순서), 숲 구역은 1006만 두는 데이터 사본(JH_DATA_DIR)을 쓴다.
# 사용: python -I -X utf8 monster_ai_test.py <포트>
import math, os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
import rawsock as rs
import movekit as mk

SC_PLAYER_ATTACK, SC_DAMAGE, SC_ATTACK_RESULT, SC_MONSTER_ATTACK = 2008, 2009, 2032, 2047
OLD_HIT_STUN, ATTACK_RESULT_ACTING = 2, 3   # 2 = 없앤 플레이어 피격 경직(번호 예약)
STONE, MAGIC = 9006, 9106
STONE_HIT_S, STONE_SPEED = 1.8, 1500.0
BOLT, SEEKER, RITUAL = 9008, 9108, 9109   # 사제 1008
GOBLIN_AT = (131.0, -6187.0)              # 고블린 구역의 스폰 지점 28(반경 12m)
def _call_radius():
    """초원 늑대 1001의 무리 호출 반경 — MonsterTable에서 읽는다(GP4 D-355에서 600 → 1000, 숫자를 시험에 박지 않음)."""
    import csv
    data = os.environ.get("JH_DATA_DIR") or os.path.join(HERE, "..", "..", "..", "..", "Common", "DataTable")
    with open(os.path.join(data, "MonsterTable.csv"), encoding="utf-8") as f:
        return float(next(r for r in csv.DictReader(f) if r["Name"] == "1001")["CallRadiusCm"])
CALL_RADIUS = _call_radius()
T0 = time.time()
RESULTS = []


def log(msg):
    print(f"[{time.time() - T0:7.2f}] {msg}", flush=True)


def check(name, ok, detail=""):
    RESULTS.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'} {name} {detail}", flush=True)


class AiClient(mk.Client):
    def __init__(self, account, port, **kw):
        orig = rs.connect
        rs.connect = lambda *a, **k: orig(port=port)
        try:
            super().__init__(account, **kw)
        finally:
            rs.connect = orig
        self.templates = {}      # id -> template_id
        self.hp = {}             # id -> (시야에 들어올 때 HP, 최대 HP)
        self.attacks = []        # (t, attacker, skill, target)
        self.damages = []        # (t, attacker, target, damage, remain)
        self.moves = {}          # id -> 마지막 이동 시각
        self.deaths = []         # (t, id)
        self.cast_results = {}   # 내 시전 seq -> (t, 거부 사유). 받아들여졌으면 사유 0
        self.track = {}          # id -> [(t, x, y)] 받은 위치 기록(호출에 응하지 않은 몬스터의 원인 확인용)

    def handle(self, pid, body):
        now = time.time()
        if pid == mk.SC_ADD_OBJECT:
            info = mk.decode(mk.first(mk.decode(body), 1, b""))
            self.templates[mk.first(info, 1)] = mk.first(info, 6)
            stat = mk.decode(mk.first(info, 5, b""))
            self.hp[mk.first(info, 1)] = (mk.first(stat, 2), mk.first(stat, 1))
        elif pid == SC_MONSTER_ATTACK:
            m = mk.decode(body)
            o = self.objects.get(mk.first(m, 1))
            d = math.hypot(o[1] - self.x, o[2] - self.y) if o else 0.0
            self.attacks.append((now, mk.first(m, 1), mk.first(m, 2), mk.first(m, 3), d))
        elif pid == SC_DAMAGE:
            m = mk.decode(body)
            self.damages.append((now, mk.first(m, 1), mk.first(m, 2), mk.first(m, 3), mk.first(m, 4)))
        elif pid == mk.SC_MOVE_BATCH:
            for entry in mk.decode(body).get(1, []):
                self.moves[mk.first(mk.decode(entry), 1)] = now
        elif pid == mk.SC_MOVE_OBJECT:
            self.moves[mk.first(mk.decode(mk.first(mk.decode(body), 1, b"")), 1)] = now
        elif pid == SC_ATTACK_RESULT:
            m = mk.decode(body)
            self.cast_results[mk.first(m, 2)] = (now, mk.first(m, 1))
        elif pid == SC_PLAYER_ATTACK:
            m = mk.decode(body)
            if mk.first(m, 1) == self.id:
                self.cast_results[mk.first(m, 8)] = (now, 0)
        elif pid == mk.SC_DEAD:
            self.deaths.append((now, mk.first(mk.decode(body), 1)))
        super().handle(pid, body)
        for i, t in self.moves.items():
            if t == now and i in self.objects:
                self.track.setdefault(i, []).append((now, *self.objects[i][1:3]))

    def of_template(self, tid):
        return {i: o for i, o in self.monsters().items() if self.templates.get(i) == tid}

    def dist_to(self, oid):
        o = self.objects.get(oid)
        return math.hypot(o[1] - self.x, o[2] - self.y) if o else 1e9


def hp_left(c):
    """내가 마지막으로 맞은 뒤 남은 HP. 맞은 적이 없으면 None."""
    return next((d[4] for d in reversed(c.damages) if d[2] == c.id), None)


def hit_time(c, victim):
    """내가 victim을 마지막으로 맞힌 시각."""
    return max(d[0] for d in c.damages if d[1] == c.id and d[2] == victim)


def pos_at(c, oid, t):
    """시각 t의 위치. 이동 패킷이 1~2초 간격으로 오기도 해서 마지막으로 받은 위치는 수 m 어긋난다 — 앞뒤 기록 사이를 잇는다."""
    track = c.track.get(oid, [])
    before = next((p for p in reversed(track) if p[0] <= t), None)
    after = next((p for p in track if p[0] > t), None)
    if before is None or after is None:
        p = before or after
        return (p[1], p[2]) if p else tuple(c.objects[oid][1:3])
    k = (t - before[0]) / (after[0] - before[0])
    return before[1] + (after[1] - before[1]) * k, before[2] + (after[2] - before[2]) * k


def explain_missed(c, missed, t, vx, vy):
    """반경 안인데 덤비지 않은 몬스터의 맞은 순간 앞뒤 거리를 남긴다."""
    for i in sorted(missed):
        log(f"미합류 {i} (맞은 뒤 초, 맞은 몬스터까지): " + " ".join(
            f"({u - t:.1f},{math.hypot(x - vx, y - vy):.0f})" for u, x, y in c.track.get(i, []) if -3.0 <= u - t <= 4.0))


def approach(c, oid, others=()):
    """배회하는 몬스터에게 붙는다 — 배회 속도(400)가 걷기(380)보다 빨라 한 번에 걸어가면 놓치므로 0.4초씩 끊어 다시 겨눈다."""
    end = time.time() + 20
    while time.time() < end:
        for x in others:
            x.pump(0.02)
        c.pump(0.05)
        o = c.objects.get(oid)
        if o is None:
            return False
        if math.hypot(o[1] - c.x, o[2] - c.y) <= 140:
            return True
        c.walk_to(o[1], o[2], stop_cm=80, limit_s=0.4)
    return False


def hit(c, oid, others=(), tries=6):
    """붙어서 때리고, 내 SC_DAMAGE가 올 때까지 다시 시도한다(그 사이 몬스터가 움직이면 TOO_FAR로 거부됨)."""
    for _ in range(tries):
        if not approach(c, oid, others):
            return False
        n = len(c.damages)
        o = c.objects[oid]
        c.attack(oid, o[1], o[2])
        end = time.time() + 1.5
        while time.time() < end:
            for x in others:
                x.pump(0.02)
            c.pump(0.05)
            if any(d[1] == c.id and d[2] == oid for d in c.damages[n:]):
                return True
    return False


def stone_hits(c, rid, stone, magics):
    """돌 시전 하나에 대한 내 피해(판정 1.8초 + 비행 시간 근처, 마법 명중으로 설명되는 피해는 뺌)."""
    t, d = stone[0], stone[4]
    lo, hi = t + STONE_HIT_S - 0.2, t + STONE_HIT_S + d / STONE_SPEED + 0.35
    return [x for x in c.damages if x[1] == rid and x[2] == c.id and lo <= x[0] <= hi
            and not any(m[0] + 0.3 <= x[0] <= m[0] + 1.6 for m in magics)]


def nearest(c, mons):
    return min(mons, key=lambda i: math.hypot(mons[i][1] - c.x, mons[i][2] - c.y)) if mons else None


# ---- ① 숲 원거리 1006: 두 스킬·사거리·유도 명중·옆걸음 회피·후퇴 ----
def t_ranged(port):
    c = AiClient("Test1", port).enter()
    log(f"Test1 입장 ({c.x:.0f},{c.y:.0f})")
    c.pump(1.0)
    rid = nearest(c, c.of_template(1006))
    if rid is None:
        check("ranged-found", False, f"1006 없음 objects={len(c.objects)}"); c.close(); return
    log(f"1006 id={rid} 거리 {c.dist_to(rid):.0f}")
    # 보스 전투 개발 명령(CS_DEV_MONSTER)은 DevCommands=false(이 실행기)면 NOT_ALLOWED(6)로 거부
    n = len(c.item_results)
    c.send(1040, rs.f_int(1, rid) + rs.f_int(2, 50))
    c.pump(0.8)
    got = [r for r in c.item_results[n:] if r[1] == 1040]
    check("dev-monster-off-rejected", len(got) == 1 and got[0][2] == 6, f"{[(r[1], r[2]) for r in got]}")
    # 가만히 서서 두 스킬을 다 볼 때까지(마법 쿨타임 6초)
    end = time.time() + 20
    while time.time() < end and not {STONE, MAGIC} <= {a[2] for a in c.attacks if a[1] == rid}:
        c.pump(0.2)
    mine = [a for a in c.attacks if a[1] == rid]
    check("ranged-both-skills", {STONE, MAGIC} <= {a[2] for a in mine}, f"skills={sorted({a[2] for a in mine})}")
    check("ranged-other-skill-none", all(a[2] in (STONE, MAGIC) for a in mine), f"{[a[2] for a in mine]}")
    c.pump(3.0)   # 마지막 공격의 피해까지
    stones = [a for a in c.attacks if a[1] == rid and a[2] == STONE]
    magics = [a for a in c.attacks if a[1] == rid and a[2] == MAGIC]
    dmg = [d for d in c.damages if d[1] == rid and d[2] == c.id]
    # 유도 마법: 시전마다 1.5초 안에 피해(못 피함)
    hit_m = [m for m in magics if any(m[0] + 0.3 <= d[0] <= m[0] + 1.6 for d in dmg)]
    check("magic-homing-hits", magics and len(hit_m) == len(magics), f"magic {len(magics)} hit {len(hit_m)}")
    # 가만히 선 채 돌: 판정 시각 + 비행 시간 근처에 피해
    # 몬스터와 나 사이에 소품이 끼면 돌이 거기서 끊긴다(설계대로) — 몬스터 둘레로 90도 옮겨 다시 본다
    hit_s = [s for s in stones if stone_hits(c, rid, s, magics)]
    for _ in range(2):
        if hit_s:
            break
        o = c.objects[rid]
        dx, dy = c.x - o[1], c.y - o[2]
        log(f"돌이 닿지 않음 — ({c.x:.0f},{c.y:.0f})에서 90도 옮김")
        c.walk_to(o[1] - dy, o[2] + dx, stop_cm=30, limit_s=5.0)
        t_moved = time.time()
        again = lambda: [a for a in c.attacks if a[1] == rid and a[2] == STONE and a[0] > t_moved]
        c.pump_until(again, 10.0, "옮긴 뒤 돌 시전")
        c.pump(3.0)
        magics = [a for a in c.attacks if a[1] == rid and a[2] == MAGIC]
        stones += again()
        hit_s = [s for s in again() if stone_hits(c, rid, s, magics)]
    check("stone-standing-hits", len(hit_s) >= 1, f"stone {len(stones)} hit {len(hit_s)}")

    # 옆걸음 회피: 돌 시전을 보고 0.6초 뒤 몬스터-나 선과 직각으로 350cm 걷는다 → 그 돌의 피해 없음
    dodged, tries = 0, 0
    end = time.time() + 20
    while tries < 2 and time.time() < end:
        n0 = len(c.attacks)
        c.pump_until(lambda: any(a[1] == rid and a[2] == STONE for a in c.attacks[n0:]), 8.0, "돌 시전")
        cast = [a for a in c.attacks[n0:] if a[1] == rid and a[2] == STONE][0]
        t_cast = cast[0]
        c.pump(0.6)
        o = c.objects[rid]
        dx, dy = c.x - o[1], c.y - o[2]
        d = math.hypot(dx, dy) or 1.0
        px, py = -dy / d, dx / d
        c.walk_to(c.x + px * 350, c.y + py * 350, stop_cm=5, limit_s=2.0)
        c.pump(max(0.0, t_cast + 3.0 - time.time()))
        got = stone_hits(c, rid, cast, [a for a in c.attacks if a[1] == rid and a[2] == MAGIC])
        tries += 1
        dodged += 0 if got else 1
        log(f"회피 {tries}: 피해 {len(got)}")
    check("stone-sidestep-dodge", tries == 2 and dodged == 2, f"tries {tries} dodged {dodged}")

    # 후퇴: 200cm 안까지 다가가면 1006이 멀어진다(경로가 있을 때)
    o = c.objects[rid]
    c.walk_to(o[1], o[2], stop_cm=200, limit_s=6.0)
    close_d = c.dist_to(rid)
    p0 = c.objects[rid][1:3]
    best = 0.0
    end = time.time() + 5.0
    while time.time() < end:
        c.pump(0.2)
        o = c.objects.get(rid)
        if o:
            best = max(best, math.hypot(o[1] - p0[0], o[2] - p0[1]))
    far_d = c.dist_to(rid)
    check("ranged-retreat", best >= 150 and far_d > close_d + 100, f"가까이 {close_d:.0f} → {far_d:.0f}, 1006 이동 {best:.0f}")
    log(f"Test1 HP 피해 합계 {sum(d[3] for d in c.damages if d[2] == c.id)}")
    c.close(rst=False)
    c.pump(0.5)


# ---- ② 무리 호출: 같은 스폰 지점·CALL_RADIUS 안만 합류, 불려 온 몬스터는 다시 부르지 않음 ----
PACK_AREA = 2200.0        # 시작 자리(스폰 지점 중심)에서 이 안의 늑대만 건드린다 — 멀리 보이는 다른 지점의 늑대는 t_aggro가 쓴다
PACK_TOUCHED = set()      # t_pack이 건드린 늑대(HP가 깎였거나 불려 옴)


def pick_pack_victim(c, home):
    """아직 건드리지 않은 늑대 가운데 반경 안 동료가 가장 많은 것에 붙는다. (id, 동료 수) — 없으면 (None, 0)."""
    def fresh():
        return {i: o for i, o in c.of_template(1001).items()
                if i not in PACK_TOUCHED and math.hypot(o[1] - home[0], o[2] - home[1]) <= PACK_AREA}
    def friends(i, mons):
        return sum(1 for j in mons if j != i and math.hypot(mons[j][1] - mons[i][1], mons[j][2] - mons[i][2]) <= CALL_RADIUS - 200)
    for _ in range(6):
        mons = fresh()
        if not mons:
            return None, 0
        vid = max(mons, key=lambda i: friends(i, mons))
        approach(c, vid)
        # 다가가는 동안 배회로 흩어진다 — 때리기 직전에 다시 보고, 동료가 없으면 다시 고른다
        mons = fresh()
        near = [i for i in mons if c.dist_to(i) <= 250 and friends(i, mons) >= 1]
        if near:
            vid = max(near, key=lambda i: friends(i, mons))
            return vid, friends(vid, mons)
    return None, 0


def t_pack(port):
    c = AiClient("Test3", port).enter()
    home = (c.x, c.y)
    c.pump(1.5)
    if not c.of_template(1001):
        check("pack-found", False, "1001 없음"); c.close(); return
    # 앞뒤 기록을 이은 위치라 방향을 바꾼 순간에는 조금 어긋난다 — 경계 ±EDGE는 판정하지 않음
    EDGE = 150
    for attempt in range(1, 4):
        vid, count = pick_pack_victim(c, home)
        if vid is None:
            break
        log(f"맞힐 몬스터 {vid}: 반경 안 동료 {count}, 거리 {c.dist_to(vid):.0f} ({attempt}번째)")
        t_hit = time.time()
        others = set(c.of_template(1001)) - PACK_TOUCHED - {vid}
        PACK_TOUCHED.add(vid)
        if not hit(c, vid):
            log(f"{vid}를 때리지 못함")
            continue
        c.pump(5.0)
        engaged = {a[1] for a in c.attacks if a[0] >= t_hit and a[3] == c.id} & others
        PACK_TOUCHED.update(engaged)
        t_call = hit_time(c, vid)
        vx, vy = pos_at(c, vid, t_call)
        dist_v = {i: math.hypot(p[0] - vx, p[1] - vy) for i in others if i in c.track or i in c.objects for p in (pos_at(c, i, t_call),)}
        inside = {i for i, d in dist_v.items() if d <= CALL_RADIUS - EDGE}
        outside = {i for i, d in dist_v.items() if d >= CALL_RADIUS + EDGE}
        log("거리(맞은 몬스터 기준): " + ", ".join(f"{i}:{dist_v[i]:.0f}{'*' if i in engaged else ''}" for i in sorted(dist_v)))
        if not inside and not engaged:
            log("맞은 순간 반경 안에 동료가 없었음 — 다른 대상으로 다시")
            continue
        explain_missed(c, inside - engaged, t_call, vx, vy)
        check("pack-call-inside", inside <= engaged, f"inside {sorted(inside)} engaged {sorted(engaged)}")
        check("pack-no-call-outside", not (outside & engaged), f"outside {sorted(outside)} engaged {sorted(engaged)}")
        check("pack-called-someone", len(engaged) >= 1 and all(dist_v.get(i, 0.0) < CALL_RADIUS + EDGE for i in engaged), f"합류 {len(engaged)}마리")
        break
    else:
        vid = None
    if vid is None:
        check("pack-judged", False, "3번 안에 동료가 반경 안에 있는 늑대를 때리지 못함(판정 불능)")
    c.close(rst=False)
    c.pump(0.5)


# ---- ③ 어그로 교체: 지금 대상보다 110% 이상 피해를 준 플레이어로 바꿈 ----
def t_aggro(port):
    a = AiClient("Test2", port).enter()
    b = AiClient("Test4", port).enter()
    both = [a, b]
    def pump(s):
        end = time.time() + s
        while time.time() < end:
            for x in both:
                x.pump(0.05)
    pump(1.5)
    # t_pack이 때린 늑대는 HP가 깎여 있어 두 사람이 때리는 도중 죽는다
    vid = nearest(a, {i: o for i, o in a.of_template(1001).items() if i not in PACK_TOUCHED})
    if vid is None:
        check("aggro-found", False, "1001 없음"); [x.close() for x in both]; return
    check("aggro-a-hit", hit(a, vid, [b]), "")
    # 피격 경직 800ms 뒤 반격 — 공격 거리 밖이면 다가오는 시간까지 3초 동안 기다린다
    end = time.time() + 3.0
    while time.time() < end and not any(t[1] == vid for t in a.attacks):
        pump(0.1)
    t1 = [t for t in a.attacks if t[1] == vid]
    check("aggro-first-target", bool(t1) and t1[-1][3] == a.id, f"targets {[t[3] for t in t1]} a={a.id}")
    # b의 공격이 거부돼도 두 대를 채울 때까지 때린다
    dealt = lambda who: sum(d[3] for d in a.damages if d[1] == who.id and d[2] == vid)
    for _ in range(4):
        if dealt(b) * 100 >= dealt(a) * 110:
            break
        hit(b, vid, [a])
    # 교체는 다음 판단 때, b가 공격 거리 밖이면 다가간 뒤 — b를 향한 공격을 3초까지 기다린다
    t_b = time.time()
    end = t_b + 3.0
    while time.time() < end and not any(t[1] == vid and t[3] == b.id and t[0] >= t_b for t in a.attacks):
        pump(0.1)
    da = sum(d[3] for d in a.damages if d[1] == a.id and d[2] == vid)
    db = sum(d[3] for d in a.damages if d[1] == b.id and d[2] == vid)
    t2 = [t for t in a.attacks if t[1] == vid]
    check("aggro-switch-110", db * 100 >= da * 110 and bool(t2) and t2[-1][3] == b.id,
          f"피해 a {da} b {db}, 마지막 대상 {t2[-1][3] if t2 else None} (b={b.id})")
    for x in both:
        x.close(rst=False)
    pump(0.5)


# ---- ④ 죽은 플레이어만 시야에 있으면 공격을 멈추고 복귀한 뒤 잠든다 ----
def t_dead(port):
    c = AiClient("Test3", port).enter()
    log(f"Test3 입장 ({c.x:.0f},{c.y:.0f})")
    try:
        c.pump_until(lambda: c.dead, 60.0, "사망")
    except TimeoutError as e:
        check("dead-died", False, str(e)); c.close(); return
    t_dead_ = time.time()
    attackers = {a[1] for a in c.attacks if a[3] == c.id}
    c.pump(10.0)
    late = [a for a in c.attacks if a[0] > t_dead_ + 0.5 and a[3] == c.id]
    check("dead-no-attacks", not late, f"사망 뒤 공격 {len(late)}")
    still = [i for i in attackers if c.moves.get(i, 0) > time.time() - 2.0]
    check("dead-monsters-settle", not still, f"공격자 {sorted(attackers)} 최근 2초 이동 {still}")
    c.close(rst=False)
    c.pump(0.5)


# ---- ⑤ 고블린 1007: 때리지 않아도 덤비고, 맞으면 같은 지점 동료가 합류한다. 같은 지점의 늑대는 먼저 덤비지 않는다 ----
def t_goblin(port):
    c = AiClient("Test1", port).enter()
    c.pump(1.0)
    here = [i for i, o in c.monsters().items() if math.hypot(o[1] - GOBLIN_AT[0], o[2] - GOBLIN_AT[1]) <= 1900]
    kinds = sorted(c.templates.get(i) for i in here)
    check("goblin-count", kinds == [1001, 1001, 1007, 1007, 1007], f"같은 지점 {kinds}")
    goblins = c.of_template(1007)
    if not goblins:
        c.close(); return
    # 인식 거리(6m) 안으로 들어가 가만히 선다
    gid = nearest(c, goblins)
    end = time.time() + 30
    while time.time() < end and not any(c.templates.get(a[1]) == 1007 and a[3] == c.id for a in c.attacks):
        gid = nearest(c, c.of_template(1007))
        if c.dist_to(gid) > 400:
            c.walk_to(*c.objects[gid][1:3], stop_cm=300, limit_s=0.5)
        c.pump(0.1)
    first = [a for a in c.attacks if a[3] == c.id]
    check("goblin-attacks-first", bool(first) and all(c.templates.get(a[1]) == 1007 and a[2] == 9007 for a in first),
          f"{[(c.templates.get(a[1]), a[2]) for a in first]}")
    if not first:
        c.close(); return
    # 걸어가는 도중에 시작된 공격은 판정(0.72초 뒤) 전에 범위를 벗어나 빗나갈 수 있다 — 멈춰 선 뒤 시작된 첫 공격으로 본다
    t_still = time.time()
    still = lambda: [a for a in c.attacks if a[3] == c.id and a[2] == 9007 and a[0] > t_still]
    c.pump_until(still, 5.0, "멈춰 선 뒤 고블린 공격")
    t, gid = still()[0][0], still()[0][1]
    log(f"걷는 중 시작된 공격 {len(first)}, 그 공격의 피해 {len([d for d in c.damages if d[2] == c.id and d[0] <= t])}")
    c.pump(1.2)
    got = [d for d in c.damages if d[1] == gid and d[2] == c.id and d[0] > t + 0.3]
    check("goblin-hit-timing", bool(got) and 0.55 <= got[0][0] - t <= 0.95, f"시전 뒤 {got[0][0] - t:.2f}초" if got else "피해 없음")
    check("goblin-hit", hit(c, gid), "")
    others = [i for i in c.of_template(1007) if i != gid]
    c.pump(5.0)
    t_call = hit_time(c, gid)
    vx, vy = pos_at(c, gid, t_call)
    near = {i for i in others for p in (pos_at(c, i, t_call),) if math.hypot(p[0] - vx, p[1] - vy) <= CALL_RADIUS - 150}
    joined = {a[1] for a in c.attacks if a[3] == c.id and c.templates.get(a[1]) == 1007}
    explain_missed(c, near - joined, t_call, vx, vy)
    log(f"Test1 남은 HP {hp_left(c)}")
    check("goblin-call", near <= joined, f"호출 반경 안 {sorted(near)} 덤빔 {sorted(joined)}")
    c.close(rst=False)
    c.pump(0.5)


# ---- ⑥ 사제 1008: 직선탄·유도탄·장판을 쓰고, 장판은 서 있으면 맞고 나가면 안 맞으며, 다가가면 물러난다 ----
def t_priest(port):
    c = AiClient("Test1", port).enter()
    c.pump(1.0)
    rid = nearest(c, c.of_template(1008))
    if rid is None:
        check("priest-found", False, f"1008 없음 objects={len(c.objects)}"); c.close(); return
    log(f"1008 id={rid} 거리 {c.dist_to(rid):.0f}")
    casts = lambda sid: [a for a in c.attacks if a[1] == rid and a[2] == sid]
    done = lambda sid: [a for a in casts(sid) if a[0] < time.time() - 3.0]   # 결과가 나올 시간이 지난 시전
    end = time.time() + 40
    while time.time() < end and not (casts(BOLT) and casts(SEEKER) and casts(RITUAL)):
        c.pump(0.2)
    used = sorted({a[2] for a in c.attacks if a[1] == rid})
    check("priest-skills", used == [BOLT, SEEKER, RITUAL], f"skills={used}")
    c.pump(3.5)
    dmg = [d for d in c.damages if d[1] == rid and d[2] == c.id]
    in_window = lambda a, lo, hi: [d for d in dmg if a[0] + lo <= d[0] <= a[0] + hi]
    # 시각: 직선탄 0.82초 ÷ 공격 속도 0.7 + 비행, 유도탄 1.15초 + 비행, 장판 1.5초
    check("priest-bolt-hits", any(in_window(a, 1.05, 1.17 + a[4] / 1200 + 0.4) for a in done(BOLT)), f"직선탄 {len(done(BOLT))}")
    check("priest-seeker-hits", all(in_window(a, 1.0, 1.15 + a[4] / 900 + 0.6) for a in done(SEEKER)), f"유도탄 {[(round(a[4]), [round(x[0] - a[0], 2) for x in dmg if 0 < x[0] - a[0] < 4]) for a in done(SEEKER)]}")
    check("priest-ritual-hits", any(in_window(a, 1.35, 1.75) for a in done(RITUAL)), f"장판 {len(done(RITUAL))}")
    log(f"Test1 남은 HP {hp_left(c)}")
    # 장판 회피: 시전을 보면 바로 옆으로 5m(반지름 2.5m) 걷는다
    n0 = len(casts(RITUAL))
    c.pump_until(lambda: len(casts(RITUAL)) > n0, 30.0, "장판 시전")
    cast = casts(RITUAL)[n0]
    o = c.objects[rid]
    dx, dy = c.x - o[1], c.y - o[2]
    d = math.hypot(dx, dy) or 1.0
    c.walk_to(c.x - dy / d * 500, c.y + dx / d * 500, stop_cm=5, limit_s=1.6)
    c.pump(max(0.0, cast[0] + 2.0 - time.time()))
    late = [x for x in c.damages if x[1] == rid and x[2] == c.id and cast[0] + 1.35 <= x[0] <= cast[0] + 1.75]
    check("priest-ritual-dodge", not late, f"피해 {len(late)}")
    # 후퇴
    log(f"Test1 남은 HP {hp_left(c)}")
    o = c.objects[rid]
    c.walk_to(o[1], o[2], stop_cm=200, limit_s=6.0)
    close_d, p0, best, end = c.dist_to(rid), c.objects[rid][1:3], 0.0, time.time() + 8.0
    while time.time() < end:
        c.pump(0.2)
        o = c.objects[rid]
        best = max(best, math.hypot(o[1] - p0[0], o[2] - p0[1]))
    check("priest-alive", not c.dead, f"남은 HP {hp_left(c)}")
    check("priest-retreat", best >= 150 and c.dist_to(rid) > close_d + 100, f"가까이 {close_d:.0f} → {c.dist_to(rid):.0f}, 이동 {best:.0f}")
    c.close(rst=False)
    c.pump(0.5)


# ---- ⑦ 싸우던 플레이어가 접속을 끊어 시야가 비면 홈으로 돌아가 HP를 채운 뒤 잠든다(ReturnMode 1) ----
def t_leave(port):
    c = AiClient("Test2", port).enter()
    c.pump(1.0)
    rid = nearest(c, c.of_template(1008))
    if rid is None or not hit(c, rid):
        check("leave-hit", False, f"1008({rid})을 때리지 못함"); c.close(); return
    left = [d[4] for d in c.damages if d[2] == rid][-1]
    c.close(rst=False)
    time.sleep(12.0)   # 복귀 제한 시간 = 거리 / 속도의 2배 + 5초
    c = AiClient("Test2", port).enter()
    c.pump(1.0)
    hp, max_hp = c.hp.get(rid, (0, 0))
    check("leave-heal", 0 < left < max_hp and hp == max_hp, f"때린 뒤 {left} → 다시 들어와 {hp}/{max_hp}")
    c.close(rst=False)
    c.pump(0.5)


# ---- ⑧ 여러 마리에게 맞으면서 공격한다: 맞았다는 이유로 거부되지 않고, 맞은 몬스터는 경직 동안 반격하지 않는다 ----
def t_attack_while_hit(port):
    c = AiClient("Test1", port).enter()
    c.pump(1.0)
    gid = nearest(c, c.of_template(1007))
    if gid is None or not hit(c, gid):
        check("under-attack-start", False, f"고블린({gid})을 때리지 못함"); c.close(); return
    c.pump(3.0)   # 불려 온 동료가 붙을 때까지

    def cast():
        """가까운 고블린을 때리고 거부 사유를 돌려준다(받아들여지면 0, 답이 없으면 None)."""
        oid = nearest(c, c.of_template(1007))
        o = c.objects[oid]
        c.attack(oid, o[1], o[2])
        seq = c.attack_seq
        end = time.time() + 1.0
        while time.time() < end and seq not in c.cast_results:
            c.pump(0.02)
        return c.cast_results.get(seq, (0, None))[1]

    # 같은 자리의 늑대까지 덤벼 오래 버티지 못한다 — 죽으면 거기까지로 판정한다(죽은 뒤의 거부는 세지 않음)
    t_start, reasons, soon_after_hit, again = time.time(), {}, 0, None
    while time.time() - t_start < 20.0 and not c.dead:
        reason = cast()
        if c.dead:
            break
        now = time.time()
        reasons[reason] = reasons.get(reason, 0) + 1
        if reason == 0:
            soon_after_hit += any(d[2] == c.id and now - 0.3 <= d[0] <= now for d in c.damages)
            if again is None:
                again = cast()   # 동작 중에 바로 다시 누른 것
            c.pump(1.8)   # 가장 긴 기본 공격(활)의 동작 1.73초보다 길게
        else:
            c.pump(0.1)
    got = [d for d in c.damages if d[2] == c.id and d[0] >= t_start]
    who = {d[1] for d in got}
    log(f"요청 {sum(reasons.values())} 사유별 {reasons}, 맞은 횟수 {len(got)}({len(who)}마리), 맞고 0.3초 안에 받아들여진 공격 {soon_after_hit}, HP {got[0][4] if got else None} → {hp_left(c)}")
    # 맞지 않아서 통과한 것이 아니어야 한다
    check("under-attack-really-hit", len(got) >= 15 and len(who) >= 2, f"맞은 횟수 {len(got)}, 때린 몬스터 {len(who)}")
    check("under-attack-accepted", OLD_HIT_STUN not in reasons and reasons.get(0, 0) >= 5 and soon_after_hit >= 3, f"사유별 {reasons}, 맞은 직후 받아들여짐 {soon_after_hit}")
    # 행동 잠금은 그대로다
    check("under-attack-acting-rejected", again == ATTACK_RESULT_ACTING, f"공격 직후 다시 {again}")
    c.pump(1.0)
    # 몬스터 경직 800ms: 맞은 뒤 0.7초 안에는 새 공격을 시작하지 않는다
    mine = [d for d in c.damages if d[1] == c.id and c.templates.get(d[2]) == 1007]
    early = [(round(a[0] - d[0], 2), d[2]) for d in mine for a in c.attacks if a[1] == d[2] and 0.1 <= a[0] - d[0] <= 0.7]
    check("monster-stun-kept", len(mine) >= 5 and not early, f"맞힌 횟수 {len(mine)}, 경직 중 공격 {early}")
    c.close(rst=False)
    c.pump(0.5)


def main():
    port = int(sys.argv[1])
    for f in (t_ranged, t_pack, t_aggro, t_dead, t_goblin, t_priest, t_leave, t_attack_while_hit):
        log(f"== {f.__name__}")
        try:
            f(port)
        except Exception as e:
            check(f"{f.__name__}-error", False, repr(e))
    n_ok = sum(1 for _, ok in RESULTS if ok)
    print(f"합계 PASS {n_ok} / FAIL {len(RESULTS) - n_ok}", flush=True)
    sys.exit(0 if n_ok == len(RESULTS) else 1)


if __name__ == "__main__":
    main()
