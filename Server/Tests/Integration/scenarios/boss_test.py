# 보스 전투(D-338) 원시 소켓 시험. boss.sh가 서버를 띄운다 — 숲 우두머리 자리(forest_boss)에 1차 1003, 2차 1005를 두고
# BotAccountPrefix=Test·DummyRoom=field·DummySpawnZone으로 Test1(보스 옆)·Test3(약 25m 밖 관찰자)을 바로 넣는다. DevCommands=true.
# 사용: python -I -X utf8 boss_test.py <포트> <1003|1005>
import math, os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
import rawsock as rs
import movekit as mk

CS_DEV_MONSTER, CS_USE_ITEM = 1040, 1015
BIG_POTION, POTION_BELOW, POTION_CD_S = 8003, 2500, 5.3   # 큰 HP 물약(600, 쿨타임 5초) — 보스 기본 공격(1003 180·1005 260/2초)에 버티게
SC_DAMAGE, SC_CHANGE_HP, SC_MONSTER_ATTACK, SC_BOSS_PHASE = 2009, 2028, 2047, 2048
SC_MONSTER_ATTACK_CANCEL = 2049
ITEM_NOT_ALLOWED, ITEM_NO_ITEM = 6, 7
CIRCLE, DASH, BIG = 9103, 9104, 9107
SHAPE_CIRCLE, SHAPE_RECT = 1, 2
# 데이터(SkillTable·MonsterSkillTable·MonsterPhaseTable — balance.py)
DMG = {1003: {CIRCLE: 350, DASH: 435}, 1005: {CIRCLE: 510, DASH: 635, BIG: 1010}}
ROW = {1003: {"circle": 2, "dash": 3}, 1005: {"spread": 6, "dash2": 7}}
TELEGRAPH_S = {CIRCLE: 1.5, DASH: 1.2, BIG: 2.5}
DASH_RANGE, DASH_WIDTH = 800.0, 200.0


def dash_lock_s():
    """돌진 행동 잠금 = TelegraphMs + DurationMs + max(0, AnimMs - HitDelayMs) (Character::BeginCast) — SkillTable.csv에서 읽는다"""
    import csv
    path = os.path.join(HERE, "..", "..", "..", "..", "Common", "DataTable", "SkillTable.csv")
    for r in csv.DictReader(open(path, encoding="utf-8-sig")):
        if r["Name"] == str(DASH):
            return (int(r["TelegraphMs"]) + int(r["DurationMs"]) + max(0, int(r["AnimMs"]) - int(r["HitDelayMs"]))) / 1000.0
    return 2.4
T0 = time.time()
RESULTS = []


def log(msg):
    print(f"[{time.time() - T0:7.2f}] {msg}", flush=True)


def check(name, ok, detail=""):
    RESULTS.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'} {name} {detail}", flush=True)


def f32(msg, field):
    return mk.fl(msg, field)


class BossClient(mk.Client):
    def __init__(self, account, port, **kw):
        orig = rs.connect
        rs.connect = lambda *a, **k: orig(port=port)
        try:
            super().__init__(account, **kw)
        finally:
            rs.connect = orig
        self.templates = {}
        self.attacks = []     # dict: t, attacker, skill, target, tms, shape, radius, width, points[(x,y)], dash_end(x,y)|None, dash_ms, boss_pos(x,y)
        self.damages = []     # (t, attacker, target, damage, skill) — skill = SC_DAMAGE.skill_id(D-359)
        self.phases = []      # (t, boss, phase, row)
        self.cancels = []     # (t, attacker)
        self.hp_changes = []  # (t, id, hp)
        self.deaths = []      # (t, id)
        self.hp = None
        self.potions = False
        self.last_potion = 0.0

    def handle(self, pid, body):
        now = time.time()
        if pid == mk.SC_ADD_OBJECT:
            info = mk.decode(mk.first(mk.decode(body), 1, b""))
            self.templates[mk.first(info, 1)] = mk.first(info, 6)
        elif pid == SC_MONSTER_ATTACK:
            m = mk.decode(body)
            pts = []
            for p in m.get(11, []):
                pm = mk.decode(p)
                pts.append((f32(pm, 1), f32(pm, 2)))
            de = None
            if 12 in m:
                dm = mk.decode(m[12][0])
                de = (f32(dm, 1), f32(dm, 2))
            o = self.objects.get(mk.first(m, 1))
            self.attacks.append(dict(t=now, attacker=mk.first(m, 1), skill=mk.first(m, 2), target=mk.first(m, 3),
                                     tms=mk.first(m, 7), shape=mk.first(m, 8), radius=f32(m, 9), width=f32(m, 10),
                                     points=pts, dash_end=de, dash_ms=mk.first(m, 13), boss_pos=(o[1], o[2]) if o else None))
        elif pid == SC_MONSTER_ATTACK_CANCEL:
            self.cancels.append((now, mk.first(mk.decode(body), 1)))
        elif pid == SC_DAMAGE:
            m = mk.decode(body)
            self.damages.append((now, mk.first(m, 1), mk.first(m, 2), mk.first(m, 3), mk.first(m, 5)))
            if mk.first(m, 2) == self.id:
                self.hp = mk.first(m, 4)
        elif pid == SC_BOSS_PHASE:
            m = mk.decode(body)
            self.phases.append((now, mk.first(m, 1), mk.first(m, 2), mk.first(m, 3)))
        elif pid == SC_CHANGE_HP:
            m = mk.decode(body)
            self.hp_changes.append((now, mk.first(m, 1), mk.first(m, 2)))
            if mk.first(m, 1) == self.id:
                self.hp = mk.first(m, 2)
        elif pid == mk.SC_DEAD:
            self.deaths.append((now, mk.first(mk.decode(body), 1)))
        super().handle(pid, body)

    def pump(self, seconds):
        # 보스 옆에 오래 서 있으므로 HP가 낮으면 큰 물약을 마신다(서버가 쿨타임·수량을 검사 — 거부돼도 시험에는 영향 없음)
        if self.potions and not self.dead and self.hp is not None and self.hp < POTION_BELOW and time.time() - self.last_potion > POTION_CD_S:
            self.send(CS_USE_ITEM, rs.f_int(2, BIG_POTION))
            self.last_potion = time.time()
            self.hp += 600
        super().pump(seconds)

    def stock_potions(self, level_up=False):
        # level_up: 1레벨 계정(Test3)을 30레벨로(장판 510을 두 번 맞아도 살게) — 끝나면 restore_accounts.sql이 되돌린다
        if level_up:
            self.send(mk.CS_DEV_GIVE, rs.f_int(3, 100000000))
            self.pump(0.5)
        self.send(mk.CS_DEV_GIVE, rs.f_int(1, BIG_POTION) + rs.f_int(2, 20))
        self.potions = True
        self.pump(1.0)

    def boss(self, tid):
        for i, o in self.monsters().items():
            if self.templates.get(i) == tid:
                return i
        return None

    def dev(self, boss, hp_pct=0, row=0):
        self.send(CS_DEV_MONSTER, rs.f_int(1, boss) + (rs.f_int(2, hp_pct) if hp_pct else b"") + (rs.f_int(3, row) if row else b""))

    def dist(self, x, y):
        return math.hypot(x - self.x, y - self.y)


def pump_all(clients, sec):
    end = time.time() + sec
    while time.time() < end:
        for c in clients:
            c.pump(0.02)


def wait_attack(c, boss, skill, after, timeout, others=()):
    """after 이후 boss의 skill 경고 시전을 기다린다. 없으면 None"""
    end = time.time() + timeout
    while time.time() < end:
        for x in others:
            x.pump(0.02)
        c.pump(0.05)
        for a in c.attacks:
            if a["t"] > after and a["attacker"] == boss and a["skill"] == skill:
                return a
    return None


def damage_in(c, boss, lo, hi, amount=None):
    return [d for d in c.damages if d[1] == boss and d[2] == c.id and lo <= d[0] <= hi and (amount is None or d[3] == amount)]


def away_dir(c, fx, fy, boss_xy=None):
    """(fx, fy)에서 멀어지는 방향. 내가 바로 그 점 위면(내 발밑 장판) 보스 반대쪽, 그것도 없으면 +x"""
    dx, dy = c.x - fx, c.y - fy
    if math.hypot(dx, dy) < 1.0 and boss_xy is not None:
        dx, dy = c.x - boss_xy[0], c.y - boss_xy[1]
    ln = math.hypot(dx, dy)
    return (dx / ln, dy / ln) if ln >= 1.0 else (1.0, 0.0)


def walk_all(moves, dist_cm, speed=380.0, step_s=0.2):
    """여러 계정을 동시에 걷는다. moves = [(client, (dirx, diry))]"""
    n = int(math.ceil(dist_cm / (speed * step_s)))
    for _ in range(n):
        for c, (dx, dy) in moves:
            step = speed * step_s
            c.x += dx * step
            c.y += dy * step
            c.send_move(c.x, c.y, c.z, dx * speed, dy * speed)
        end = time.time() + step_s
        while time.time() < end:
            for c, _ in moves:
                c.pump(0.01)
    for c, _ in moves:
        c.send_move(c.x, c.y, c.z)


def step_away(c, fx, fy, dist_cm, others=(), boss_xy=None):
    """(fx, fy)에서 멀어지는 쪽으로 dist_cm 걷는다(시험 걷기 380cm/s)."""
    walk_all([(c, away_dir(c, fx, fy, boss_xy))], dist_cm)
    for x in others:
        x.pump(0.02)


def step_side(c, yaw_deg, dist_cm):
    """yaw 방향의 옆(왼쪽)으로 dist_cm 걷는다 — 돌진 직사각형에서 빠지기."""
    r = math.radians(yaw_deg + 90.0)
    c.walk_to(c.x + math.cos(r) * dist_cm, c.y + math.sin(r) * dist_cm, stop_cm=20, limit_s=dist_cm / 380.0 + 1.0)


def approach(c, oid, within=200.0, limit=15.0):
    end = time.time() + limit
    while time.time() < end:
        c.pump(0.05)
        o = c.objects.get(oid)
        if o is None:
            return False
        if math.hypot(o[1] - c.x, o[2] - c.y) <= within:
            return True
        c.walk_to(o[1], o[2], stop_cm=within * 0.6, limit_s=0.4)
    return False


# ---- 1차: 숲 우두머리 1003 — 장판·돌진의 경고 칸, 맞기·피하기, 돌진 이동, 경고 중 사망, 개발 패킷 거부 ----
def run_1003(port):
    c = BossClient("Test1", port).enter()
    o = BossClient("Test3", port).enter()
    both = [c, o]
    log(f"Test1 ({c.x:.0f},{c.y:.0f}) Test3 ({o.x:.0f},{o.y:.0f})")
    pump_all(both, 1.0)
    boss = c.boss(1003)
    if boss is None:
        check("1003-found", False, f"objects={len(c.objects)}"); return
    log(f"1003 id={boss} 거리 {c.dist(*c.objects[boss][1:3]):.0f}")
    c.stock_potions()

    # 개발 패킷 거부(DevCommands는 켜짐): 없는 몬스터·범위 밖 HP%·다른 몬스터의 행
    n = len(o.item_results)
    o.dev(999999, hp_pct=50)
    o.dev(boss, hp_pct=150)
    o.dev(boss, row=ROW[1005]["spread"])
    pump_all(both, 1.0)
    got = [r for r in o.item_results[n:] if r[1] == CS_DEV_MONSTER]
    check("dev-reject-bad-input", len(got) == 3 and all(r[2] == ITEM_NO_ITEM for r in got), f"{[(r[1], r[2]) for r in got]}")

    # 장판: 경고 칸(모양·반지름·시간·지점 = 내 발밑) → 가만히 있으면 경고 끝에 맞음
    t = time.time()
    c.dev(boss, row=ROW[1003]["circle"])
    a = wait_attack(c, boss, CIRCLE, t, 8.0, [o])
    if a is None:
        check("circle-telegraph", False, "9103 경고 없음"); return
    pt_ok = len(a["points"]) == 1 and math.hypot(a["points"][0][0] - c.x, a["points"][0][1] - c.y) <= 80
    check("circle-telegraph", a["tms"] == 1500 and a["shape"] == SHAPE_CIRCLE and abs(a["radius"] - 250) < 0.5 and pt_ok,
          f"tms={a['tms']} shape={a['shape']} r={a['radius']} points={a['points']} me=({c.x:.0f},{c.y:.0f})")
    pump_all(both, 2.2)
    hit = damage_in(c, boss, a["t"] + 1.3, a["t"] + 1.9, DMG[1003][CIRCLE])
    early = damage_in(c, boss, a["t"], a["t"] + 1.3, DMG[1003][CIRCLE])
    check("circle-stay-hit", len(hit) == 1 and not early, f"경고 끝 피해 {[(round(d[0]-a['t'],2), d[3]) for d in c.damages if d[0] > a['t']]}")
    # 피해 패킷이 그 피해를 낸 스킬을 싣는다(피격 이펙트 선택, D-359)
    check("damage-skill-id", len(hit) == 1 and hit[0][4] == CIRCLE, f"skill_id {[d[4] for d in hit]} (기대 {CIRCLE})")

    # 장판 피하기: 경고를 받자마자 400cm 물러남 → 피해 없음
    t = time.time()
    c.dev(boss, row=ROW[1003]["circle"])
    a = wait_attack(c, boss, CIRCLE, t, 8.0, [o])
    if a is None:
        check("circle-dodge", False, "9103 경고 없음"); return
    px, py = a["points"][0]
    step_away(c, px, py, 450, [o], boss_xy=c.objects[boss][1:3] if boss in c.objects else None)
    pump_all(both, max(0.0, a["t"] + 2.0 - time.time()))
    check("circle-dodge", not damage_in(c, boss, a["t"] + 1.2, a["t"] + 2.0, DMG[1003][CIRCLE]),
          f"끝 위치 거리 {math.hypot(c.x - px, c.y - py):.0f}")

    # 돌진: 경고 칸(직사각형·폭·이동 시간·끝점 거리 ≤ Range) → 경로에 서 있으면 맞고, 판정 뒤 보스가 끝점에 있음
    # 돌진 길이(800)보다 멀면 닿지 않아 "맞는다"를 볼 수 없으므로 먼저 붙는다
    if not approach(c, boss, 500.0):
        check("dash-telegraph", False, "보스에 붙지 못함"); return
    t = time.time()
    c.dev(boss, row=ROW[1003]["dash"])
    a = wait_attack(c, boss, DASH, t, 8.0, [o])
    if a is None:
        check("dash-telegraph", False, "9104 경고 없음"); return
    bx, by = a["boss_pos"] or c.objects[boss][1:3]
    dlen = math.hypot(a["dash_end"][0] - bx, a["dash_end"][1] - by) if a["dash_end"] else -1
    check("dash-telegraph", a["tms"] == 1200 and a["shape"] == SHAPE_RECT and abs(a["width"] - DASH_WIDTH) < 0.5 and a["dash_ms"] == 400
          and 0 <= dlen <= DASH_RANGE + 60, f"tms={a['tms']} shape={a['shape']} w={a['width']} dash_ms={a['dash_ms']} 길이 {dlen:.0f}")
    pump_all(both, max(0.0, a["t"] + 1.6 - time.time()))   # 판정(1.2초) 직후 — 행동 잠금(2.4초)이 풀려 다시 움직이기 전에 위치를 본다
    ob = c.objects.get(boss)
    pump_all(both, 0.6)
    hit = damage_in(c, boss, a["t"] + 1.0, a["t"] + 1.6, DMG[1003][DASH])
    on_path = dlen > 0 and math.hypot(c.x - bx, c.y - by) <= dlen + 50
    check("damage-skill-id-dash", len(hit) == 1 and hit[0][4] == DASH, f"skill_id {[d[4] for d in hit]} (기대 {DASH})")
    # 이 회차의 보스 피해가 모두 스킬 번호를 싣는지 본다(필드 5가 없으면 0)
    boss_dmg = [d for d in c.damages if d[1] == boss and d[2] == c.id]
    check("damage-skill-id-all", boss_dmg and all(d[4] != 0 for d in boss_dmg), f"{[d[4] for d in boss_dmg]}")
    check("dash-stay-hit", on_path and len(hit) == 1, f"경로 위 {on_path}, 피해 {[(round(d[0]-a['t'],2), d[3]) for d in c.damages if d[0] > a['t']]}")
    moved = ob is not None and a["dash_end"] and math.hypot(ob[1] - a["dash_end"][0], ob[2] - a["dash_end"][1]) <= 120
    check("dash-boss-at-end", bool(moved), f"보스 ({ob[1]:.0f},{ob[2]:.0f}) 끝점 {a['dash_end']}" if ob else "보스 없음")

    # 돌진 피하기: 경고를 받자마자 옆으로 300cm(반폭 100) → 피해 없음
    pump_all(both, 1.0)
    t = time.time()
    c.dev(boss, row=ROW[1003]["dash"])
    a = wait_attack(c, boss, DASH, t, 8.0, [o])
    if a is None:
        check("dash-dodge", False, "9104 경고 없음"); return
    bx, by = a["boss_pos"] or c.objects[boss][1:3]
    yaw = math.degrees(math.atan2(a["dash_end"][1] - by, a["dash_end"][0] - bx)) if a["dash_end"] else 0.0
    step_side(c, yaw, 320)
    pump_all(both, max(0.0, a["t"] + 1.8 - time.time()))
    check("dash-dodge", not damage_in(c, boss, a["t"] + 1.0, a["t"] + 1.8, DMG[1003][DASH]), "")

    # 경고 중 보스 사망 → 판정 없음: 붙은 뒤 HP 1% + 장판을 걸고, 경고를 받으면 기본 공격으로 처치
    pump_all(both, 2.5)
    if not approach(c, boss, 200.0):
        check("telegraph-cancel-on-death", False, "보스에 붙지 못함"); return
    t = time.time()
    c.dev(boss, hp_pct=1, row=ROW[1003]["circle"])
    a = wait_attack(c, boss, CIRCLE, t, 8.0, [o])
    if a is None:
        check("telegraph-cancel-on-death", False, "9103 경고 없음"); return
    ob = c.objects[boss]
    for _ in range(6):
        if any(d[1] == boss for d in c.deaths):
            break
        c.attack(boss, ob[1], ob[2])
        c.pump(0.25)
    pump_all(both, max(0.0, a["t"] + 2.2 - time.time()))
    dead = any(d[1] == boss for d in c.deaths)
    check("telegraph-cancel-on-death", dead and not damage_in(c, boss, a["t"] + 1.2, a["t"] + 2.2, DMG[1003][CIRCLE]),
          f"보스 사망 {dead}")
    for x in both:
        x.close(rst=False)


# ---- 2차: 던전 우두머리 1005 — HP 50% 단계 전환(알림·큰 원), Spread 3개, 돌진 2연속, 복귀 리셋 ----
def run_1005(port):
    c = BossClient("Test1", port).enter()
    o = BossClient("Test3", port).enter()
    both = [c, o]
    log(f"Test1 ({c.x:.0f},{c.y:.0f}) Test3 ({o.x:.0f},{o.y:.0f})")
    pump_all(both, 1.0)
    boss = c.boss(1005)
    if boss is None:
        check("1005-found", False, f"objects={len(c.objects)}"); return
    log(f"1005 id={boss}")
    c.stock_potions()
    o.stock_potions(level_up=True)   # Spread 장판이 시야 안 Test3에도 떨어진다
    # 보스가 Test1을 잡을 때까지(선공 900)
    end = time.time() + 10
    while time.time() < end and not any(a["attacker"] == boss for a in c.attacks):
        pump_all(both, 0.2)

    # HP 60%: 단계 그대로
    n = len(c.phases)
    c.dev(boss, hp_pct=60)
    pump_all(both, 1.0)
    hp = [h for h in c.hp_changes if h[1] == boss]
    check("phase-stays-above-50", bool(hp) and len(c.phases) == n, f"hp {hp[-1][2] if hp else None} phases {c.phases[n:]}")

    # HP 49%: 2단계 알림(두 사람 모두) + 진입 큰 원(보스 자리 중심, 반지름 700, 2.5초) → 900cm 물러나 피함
    t = time.time()
    c.dev(boss, hp_pct=49)
    a = wait_attack(c, boss, BIG, t, 6.0, [o])
    ph_c = [p for p in c.phases if p[0] > t and p[1] == boss]
    ph_o = [p for p in o.phases if p[0] > t and p[1] == boss]
    check("phase2-notice", ph_c and ph_c[0][2] == 2 and ph_c[0][3] == 2 and ph_o and ph_o[0][2] == 2, f"Test1 {ph_c} Test3 {ph_o}")
    if a is None:
        check("phase2-enter-circle", False, "9107 없음"); return
    bp = a["boss_pos"]
    ok_pt = len(a["points"]) == 1 and bp is not None and math.hypot(a["points"][0][0] - bp[0], a["points"][0][1] - bp[1]) <= 80
    check("phase2-enter-circle", a["tms"] == 2500 and abs(a["radius"] - 700) < 0.5 and ok_pt, f"tms={a['tms']} r={a['radius']} points={a['points']} boss={bp}")
    px, py = a["points"][0]
    step_away(c, px, py, max(0.0, 950 - c.dist(px, py)), [o])
    pump_all(both, max(0.0, a["t"] + 3.0 - time.time()))
    check("phase2-enter-dodged", not damage_in(c, boss, a["t"] + 2.0, a["t"] + 3.0, DMG[1005][BIG]), f"거리 {c.dist(px, py):.0f}")

    # Spread: 장판 3개 — 대상(Test1) + 시야 안 Test3 + 대상 둘레 1개. 둘 다 바로 물러남
    pump_all(both, 1.0)
    t = time.time()
    c.dev(boss, row=ROW[1005]["spread"])
    a = wait_attack(c, boss, CIRCLE, t, 8.0, [o])
    if a is None:
        check("spread-three", False, "9103 없음"); return
    near_c = any(math.hypot(x - c.x, y - c.y) <= 80 for x, y in a["points"])
    near_o = any(math.hypot(x - o.x, y - o.y) <= 80 for x, y in a["points"])
    check("spread-three", len(a["points"]) == 3 and near_c and near_o, f"points={[(round(x), round(y)) for x, y in a['points']]} Test1=({c.x:.0f},{c.y:.0f}) Test3=({o.x:.0f},{o.y:.0f})")
    walk_all([(c, (-1.0, 0.0)), (o, (1.0, 0.0))], 450)   # 둘이 동시에 비킨다(장판 반지름 250)
    pump_all(both, max(0.0, a["t"] + 2.0 - time.time()))
    hit_sp = [d for x in both for d in x.damages if d[1] == boss and d[2] == x.id and a["t"] + 1.3 <= d[0] <= a["t"] + 2.0 and d[3] == DMG[1005][CIRCLE]]
    check("spread-dodged", not hit_sp, f"{hit_sp}")

    # 돌진 2연속: 두 번째 경고는 첫 경고 + 행동 잠금 + RepeatGapMs 0.3초 뒤(판단 주기 0.2초 여유).
    # 2단계에서는 같은 행이 저절로도 나오므로(쿨타임 15초) 강제 시전 뒤 최대 10초 동안의 돌진 중 그 간격인 쌍을 찾는다
    # (반복이 아닌 다음 행동은 잠금 + 판단 주기라 잠금 + 0~0.2초)
    lock = dash_lock_s()
    pump_all(both, 1.0)
    t = time.time()
    c.dev(boss, row=ROW[1005]["dash2"])
    # 다 서서 맞으면(한 번 635, 많으면 네 번) 죽어서 뒤의 복귀를 보지 못하므로, 경고마다 옆으로 비킨다
    repeated, seen, gaps = False, 0, []
    while time.time() < t + 10.0 and not repeated:
        pump_all(both, 0.05)
        dashes = [x for x in c.attacks if x["t"] > t - 3.0 and x["attacker"] == boss and x["skill"] == DASH]
        gaps = [round(b["t"] - a["t"], 2) for a, b in zip(dashes, dashes[1:])]
        repeated = any(lock + 0.27 <= g <= lock + 0.6 for g in gaps)
        if len(dashes) > seen:
            seen = len(dashes)
            (bx, by), (ex, ey) = dashes[-1]["boss_pos"], dashes[-1]["dash_end"]
            if time.time() - dashes[-1]["t"] < 0.5:
                step_side(c, math.degrees(math.atan2(ey - by, ex - bx)), 320)
    check("dash-repeat-two", repeated, f"돌진 간격 {gaps} (잠금 {lock:.2f}s)")

    log(f"돌진 뒤 Test1 HP {c.hp}")
    if c.dead:
        raise RuntimeError("Test1이 죽어 보스 복귀를 볼 수 없음")

    # 복귀 리셋: 다음 경고를 받는 순간 Test1이 끊음 → 경고는 판정 없이 취소, 보스는 복귀하며 1단계 알림, 홈에 닿으면 HP 가득(Test3이 봄)
    t = time.time()
    c.dev(boss, row=ROW[1005]["spread"])
    a = wait_attack(c, boss, CIRCLE, t, 10.0, [o])
    t_cut = time.time()
    false_cancels = c.cancels + o.cancels   # 여기까지의 경고는 모두 판정까지 갔다
    c.close(rst=False)
    end = time.time() + 25
    while time.time() < end and not (any(p[0] > t_cut and p[1] == boss and p[2] == 1 for p in o.phases)
                                    and any(h[0] > t_cut and h[1] == boss and h[2] == 8750 for h in o.hp_changes)):
        o.pump(0.1)
    ph1 = [p for p in o.phases if p[0] > t_cut and p[1] == boss]
    full = [h for h in o.hp_changes if h[0] > t_cut and h[1] == boss]
    check("reset-phase1", bool(ph1) and ph1[0][2] == 1 and ph1[0][3] == 1, f"{ph1}")
    check("reset-full-hp", any(h[2] == 8750 for h in full), f"{full}")
    # 화면의 경고도 지우게 알린다: 경고가 끝나기 전에 그 보스의 취소가 한 번 온다
    got = [round(x[0] - a["t"], 2) for x in o.cancels if x[1] == boss] if a else []
    check("reset-cancel-notice", a is not None and not false_cancels and len(got) == 1 and got[0] < TELEGRAPH_S[CIRCLE],
          f"경고 뒤 {got}초, 그 전의 취소 {len(false_cancels)}건")
    check("observer-not-hit", not [d for d in o.damages if d[2] == o.id and d[0] > t_cut], "")
    o.close(rst=False)


def main():
    port, boss = int(sys.argv[1]), int(sys.argv[2])
    f = run_1003 if boss == 1003 else run_1005
    log(f"== {f.__name__}")
    try:
        f(port)
    except Exception as e:
        import traceback
        traceback.print_exc()
        check(f"{f.__name__}-error", False, repr(e))
    n_ok = sum(1 for _, ok in RESULTS if ok)
    print(f"합계 PASS {n_ok} / FAIL {len(RESULTS) - n_ok}", flush=True)
    sys.exit(0 if n_ok == len(RESULTS) else 1)


if __name__ == "__main__":
    main()
