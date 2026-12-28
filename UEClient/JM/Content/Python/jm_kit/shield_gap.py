"""한손검 공격 동작에서 검날과 방패의 간격을 잰다. 에셋은 바꾸지 않는다.

world_step(name="", step="sg_measure", args) 으로 부른다(에디터 재시작 불필요).
  sg_measure {"seq": 시퀀스 경로, "body": "M"|"F", "swords": [items.json 키], "shields": [items.json 키], "near": 3, "at": [초, ...]} → 조합마다
    hit      검날이 방패와 겹치는 구간 [[시작초, 끝초], ...]. 비면 겹치지 않음
    depth_cm 겹친 동안 방패 속(또는 검날 속)으로 가장 깊이 들어간 점의 깊이와 시각. 얇은 판을 꿰뚫어도 판 두께의 절반을 넘지 않는다
    min_cm   겹치지 않은 순간의 최소 거리와 시각. near(cm)보다 먼 조합은 null이고 far_cm(적어도 이만큼 떨어짐)만 준다
    at을 주면 전 구간 대신 그 시각들의 [초, 겹침, 거리]만 준다
  sg_rec {"seconds": 40, "world": 0} → PIE에서 내 캐릭터의 손 소켓 자세와 재생 중인 몽타주를 프레임마다 기록한다(slomo로 늦추면 더 촘촘함).
    몽타주가 대기·이동 자세와 섞이는 앞뒤 구간은 동작 파일(sg_measure)로는 알 수 없어 이것으로 잰다
  sg_rec_measure {"body", "swords", "shields", "near", "tail": 0.3} → 기록에서 몽타주마다(끝난 뒤 tail초까지) 조합별 hit·depth_cm·min_cm.
    시각은 몽타주를 시작한 뒤 지난 게임 시간(초)이다. 손에 검이 없는 프레임은 뺀다
- 검과 방패는 게임과 같은 부착 값(garment.static_attachment)으로 놓고, 방패 기준 좌표에서 비교한다.
- 거리만 재면 검날이 방패 속에 있어도 양수가 나오므로, 메시끼리 겹치는지를 먼저 본다.
- 초당 RATE번 자세를 잡고, 가장 가까운 순간과 겹침이 시작·끝나는 순간은 FINE배로 더 촘촘히 다시 잰다.
"""
import unreal

from jm_kit import garment, posed

ML = unreal.MathLibrary
CMP = unreal.GeometryScript_MeshComparison
SP = unreal.GeometryScript_MeshSpatial
RTS = unreal.RelativeTransformSpace.RTS_COMPONENT
PREFIX = "SGP"
SWORD_SOCKET, SHIELD_SOCKET = "WeaponSocket_R", "ShieldSocket_L"
_REC = "_jm_shield_gap_rec"   # 모듈을 다시 읽어도 기록이 남게 unreal 모듈에 둔다
RATE = 240
FINE = 8
BLADE_FROM = 26.0   # 네 검 모두 손잡이 축(Z) 26cm 위가 칼날이다. 02·03 검은 위로 휜 가드 끝도 조금 들어간다
STATIONS = 16       # 먼 순간을 거르려고 칼날 가운데 선에서 재는 점의 수
IDENTITY = unreal.Transform()


class _Solid:
    """깊이를 재는 닫힌 메시. points = 상대 메시 안에 들었는지 볼 점."""

    def __init__(self, mesh, points_mesh):
        self.mesh = mesh
        bvh = SP.build_bvh_for_mesh(mesh)
        self.bvh = bvh[1] if isinstance(bvh, tuple) else bvh
        self.points = list(posed._verts(points_mesh).values())
        own = self.points if mesh is points_mesh else list(posed._verts(mesh).values())
        self.lo, self.hi = (tuple(f(p[i] for p in own) for i in range(3)) for f in (min, max))

    def deepest(self, points, to_local):
        """points(to_local로 이 메시 좌표로 옮김) 중 안에 든 점에서 표면까지의 가장 먼 거리(이 메시 좌표)."""
        o, *axes = (ML.transform_location(to_local, unreal.Vector(*v)) for v in ((0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)))
        m = [[getattr(a, c) - getattr(o, c) for a in axes] + [getattr(o, c)] for c in "xyz"]
        opt, best = unreal.GeometryScriptSpatialQueryOptions(), 0.0
        (x0, y0, z0), (x1, y1, z1) = self.lo, self.hi
        for px, py, pz in points:
            x, y, z = (r[0] * px + r[1] * py + r[2] * pz + r[3] for r in m)
            if not (x0 <= x <= x1 and y0 <= y <= y1 and z0 <= z <= z1):
                continue   # 감싸는 상자 밖이면 안에 있을 수 없다
            v = unreal.Vector(x, y, z)
            if SP.is_point_inside_mesh(self.mesh, self.bvh, v, opt)[1]:
                hit = SP.find_nearest_point_on_mesh(self.mesh, self.bvh, v, opt)[1]
                best = max(best, (hit.position - v).length())
        return best


class _Sword:
    def __init__(self, key, body):
        at = garment.static_attachment(key, body)
        self.socket, self.tf = at["socket"], at["transform"]
        self.blade = garment._dm_static(at["mesh"])
        opts = unreal.GeometryScriptMeshPlaneCutOptions()
        opts.set_editor_property("flip_cut_side", True)   # 평면 위쪽(칼날)을 남긴다
        unreal.GeometryScript_MeshBooleans.apply_mesh_plane_cut(self.blade, unreal.Transform(location=(0.0, 0.0, BLADE_FROM)), opts)
        self.dense, self.scratch = unreal.DynamicMesh(), unreal.DynamicMesh()   # 거리용 촘촘한 칼날과, 옮겨 놓고 재는 사본
        unreal.GeometryScript_MeshDecomposition.copy_mesh_to_mesh(self.blade, self.dense)
        unreal.GeometryScript_MeshSubdivide.apply_uniform_tessellation(self.dense, 1)
        self.solid = _Solid(self.blade, self.dense)
        vs = list(posed._verts(self.blade).values())
        lo, hi = min(p[2] for p in vs), max(p[2] for p in vs)
        if lo < BLADE_FROM - 0.1:
            raise RuntimeError(f"{key}: 칼날만 남지 않음(최저 {lo:.1f}cm)")
        self.step = (hi - lo) / STATIONS
        cx, cy = ((min(p[i] for p in vs) + max(p[i] for p in vs)) / 2 for i in (0, 1))
        self.line = [unreal.Vector(cx, cy, lo + self.step * (i + 0.5)) for i in range(STATIONS)]
        # 칼날의 모든 점은 가운데 선의 어느 점에서 이 거리 안에 있다
        self.reach = max(min(posed._d(p, (q.x, q.y, q.z)) for q in self.line) for p in vs)


class _Shield:
    def __init__(self, key, body):
        at = garment.static_attachment(key, body)
        self.socket, self.tf = at["socket"], at["transform"]
        self.mesh = garment._dm_static(at["mesh"])
        bvh = SP.build_bvh_for_mesh(self.mesh)
        self.bvh = bvh[1] if isinstance(bvh, tuple) else bvh
        self.solid = _Solid(self.mesh, self.mesh)


def _far(sword, shield, rel):
    """검날과 방패가 적어도 이만큼(cm) 떨어져 있다. 음수면 가까워서 정확히 재야 한다."""
    opt = unreal.GeometryScriptSpatialQueryOptions()
    best = 1e9
    for q in sword.line:
        p = ML.transform_location(rel, q)
        _m, hit, _o = SP.find_nearest_point_on_mesh(shield.mesh, shield.bvh, p, opt)
        best = min(best, (hit.position - p).length())
    return best - sword.reach


def _hits(sword, shield, rel):
    r = CMP.is_intersecting_mesh(shield.mesh, IDENTITY, sword.blade, rel)
    return r[-1] if isinstance(r, tuple) else r


def _gap(sword, shield, rel):
    dm = _moved(sword, rel)
    r = CMP.measure_distances_between_meshes(shield.mesh, dm, unreal.GeometryScriptMeasureMeshDistanceOptions())
    nums = [x for x in r if isinstance(x, float)]
    return nums[1]   # 최대, 최소, 평균, 평균제곱근 순서


def _moved(sword, rel):
    # 사본을 매번 새로 만들면 파이썬이 도는 동안 치워지지 않아 메모리가 바닥난다 — 하나를 덮어쓴다
    unreal.GeometryScript_MeshDecomposition.copy_mesh_to_mesh(sword.dense, sword.scratch)
    unreal.GeometryScript_MeshTransforms.transform_mesh(sword.scratch, rel)
    return sword.scratch


def _depth(sword, shield, rel):
    back = ML.invert_transform(rel)
    scale = rel.scale3d.x   # 검 좌표의 길이를 방패 좌표로(부착 배율은 세 축이 같다)
    return max(shield.solid.deepest(sword.solid.points, rel), sword.solid.deepest(shield.solid.points, back) * scale)


def _relative(sword, shield, socks):
    """소켓 자세 {이름: 변환}에서 검 → 방패 기준 변환."""
    blade = ML.compose_transforms(sword.tf, socks[sword.socket])
    return ML.compose_transforms(blade, ML.invert_transform(ML.compose_transforms(shield.tf, socks[shield.socket])))


class _Pair:
    """한 조합의 측정. at(t) = 그 시각의 검 → 방패 기준 변환."""

    def __init__(self, sword, shield, at, near):
        self.sword, self.shield, self.at, self.near = sword, shield, at, near

    def rel(self, t):
        return self.at(self.sword, self.shield, t)

    def hit(self, t):
        """(겹침, 적어도 이만큼 떨어짐)"""
        rel = self.rel(t)
        far = _far(self.sword, self.shield, rel)
        return far <= self.near and _hits(self.sword, self.shield, rel), far

    def sample(self, t):
        """(겹침, 거리). near보다 확실히 멀면 거리는 None."""
        hit, far = self.hit(t)
        return hit, 0.0 if hit else _gap(self.sword, self.shield, self.rel(t)) if far <= self.near else None

    def edge(self, a, b):
        """a(겹치지 않음)와 b(겹침) 사이에서 겹침이 바뀌는 시각."""
        for _ in range(5):
            m = (a + b) / 2
            if self.hit(m)[0]:
                b = m
            else:
                a = m
        return b

    def run(self, times, refine=True):
        rows = [(t, *self.hit(t)) for t in times]
        spans, start = [], None
        for i, (t, hit, _far_cm) in enumerate(rows):
            if hit and start is None:
                start = self.edge(rows[i - 1][0], t) if i and refine else t
            if not hit and start is not None:
                spans.append([start, self.edge(t, rows[i - 1][0]) if refine else rows[i - 1][0]])
                start = None
        if start is not None:
            spans.append([start, rows[-1][0]])
        out = {"hit": [[round(a, 4), round(b, 4)] for a, b in spans], "far_cm": round(min(r[2] for r in rows), 2), "min_cm": None}
        if spans:
            ts = [r[0] for r in rows if r[1]]
            ts = ts[::max(1, len(ts) // 12)]
            best = max((_depth(self.sword, self.shield, self.rel(t)), t) for t in ts)
            out["depth_cm"] = [round(best[0], 2), round(best[1], 4)]
        near = sorted((r[2], r[0]) for r in rows if r[2] <= self.near)
        if near and not spans:
            d, t = 1e9, times[0]
            for far, u in near:   # 가까울 수 있는 순간부터 재고, 남은 순간이 모두 더 멀면 멈춘다
                if far >= d:
                    break
                g = _gap(self.sword, self.shield, self.rel(u))
                if g < d:
                    d, t = g, u
            dt = 1.0 / RATE
            for k in range(-FINE, FINE + 1) if refine else ():   # 가장 가까운 순간 앞뒤 한 칸을 촘촘히
                u = min(max(t + dt * k / FINE, times[0]), times[-1])
                hit, g = self.sample(u)
                if hit:
                    out["hit"].append([round(u, 4), round(u, 4)])
                elif g is not None and g < d:
                    d, t = g, u
            out["min_cm"] = [round(d, 2), round(t, 4)]
        return out


def measure(a):
    body, seq = a["body"], a["seq"]
    anim = unreal.load_asset(seq)
    if anim is None:
        raise RuntimeError(f"시퀀스 없음: {seq}")
    swords = {k: _Sword(k, body) for k in a["swords"]}
    shields = {k: _Shield(k, body) for k in a["shields"]}
    rec = posed.rig(PREFIX, body, {}, None, (0.0, -12000.0, 0.0))
    comp, cache = rec["skel"]["body"], {}

    def at(sword, shield, t):
        if t not in cache:
            posed._pose_all(rec, seq, t)
            cache[t] = {s: comp.get_socket_transform(s, RTS) for s in {sword.socket, shield.socket}}
        return _relative(sword, shield, cache[t])

    length = anim.get_play_length()
    n = int(length * RATE)
    times = [i / RATE for i in range(n + 1)]
    try:
        pairs = {}
        for w, sw in swords.items():
            for h, sh in shields.items():
                p = _Pair(sw, sh, at, float(a.get("near", 3.0)))
                pairs[f"{w}+{h}"] = [[t, *p.sample(t)] for t in a["at"]] if a.get("at") else p.run(times)
    finally:
        posed.clear(PREFIX)
    return {"seq": seq, "body": body, "length_s": round(length, 3), "poses": len(cache), "pairs": pairs}


def rec(a):
    worlds = unreal.EditorLevelLibrary.get_pie_worlds(False)
    if not worlds:
        return {"error": "PIE가 실행 중이 아님"}
    world = worlds[min(int(a.get("world", 0)), len(worlds) - 1)]
    pawn = unreal.GameplayStatics.get_player_pawn(world, 0)
    if pawn is None:
        return {"error": "플레이어 폰이 없음"}
    old = getattr(unreal, _REC, None)
    if old and old["handle"] is not None:
        unreal.unregister_slate_post_tick_callback(old["handle"])
    mesh = pawn.mesh
    st = {"rows": [], "handle": None, "t0": unreal.GameplayStatics.get_time_seconds(world), "error": None}
    seconds = float(a.get("seconds", 40.0))

    def stop():
        unreal.unregister_slate_post_tick_callback(st["handle"])
        st["handle"] = None

    def tick(_dt):
        try:
            if not unreal.EditorLevelLibrary.get_pie_worlds(False):   # PIE를 껐다
                return stop()
            t = unreal.GameplayStatics.get_time_seconds(world) - st["t0"]
            if t > seconds:
                return stop()
            anim = mesh.get_anim_instance()
            m = anim.get_current_active_montage() if anim else None
            held = any(str(c.get_attach_socket_name()) == SWORD_SOCKET for c in pawn.get_components_by_class(unreal.StaticMeshComponent)
                       if c.get_editor_property("static_mesh"))
            st["rows"].append((t, m.get_name() if m else "", held, {s: mesh.get_socket_transform(s, RTS) for s in (SWORD_SOCKET, SHIELD_SOCKET)}))
        except Exception as e:   # 콜백 예외가 매 프레임 반복되지 않게 멈춘다
            st["error"] = str(e)
            stop()

    st["handle"] = unreal.register_slate_post_tick_callback(tick)
    setattr(unreal, _REC, st)
    return {"recording_s": seconds, "pawn": pawn.get_name()}


def rec_measure(a):
    st = getattr(unreal, _REC, None)
    if not st:
        return {"error": "기록 없음"}
    tail, body = float(a.get("tail", 0.3)), a["body"]
    plays, last = [], ""   # [(몽타주, 시작 시각, {지난 시간: 소켓 자세})]
    for t, name, held, socks in st["rows"]:
        if name and name != last:
            plays.append((name, t, {}))
            end = t
        last = name
        if name:
            end = t
        if plays and held and t - end <= tail:
            plays[-1][2][t - plays[-1][1]] = socks
    swords = {k: _Sword(k, body) for k in a["swords"]}
    shields = {k: _Shield(k, body) for k in a["shields"]}
    out = []
    for name, t0, frames in plays:
        if len(frames) < 2:
            continue

        def at(sword, shield, t, frames=frames):
            return _relative(sword, shield, frames[t])

        times = sorted(frames)
        out.append({"montage": name, "start_s": round(t0, 2), "frames": len(times), "span_s": [round(times[0], 3), round(times[-1], 3)],
                    "max_step_ms": round(max(q - p for p, q in zip(times, times[1:])) * 1000, 1),
                    "pairs": {f"{w}+{h}": _Pair(sw, sh, at, float(a.get("near", 3.0))).run(times, False)
                              for w, sw in swords.items() for h, sh in shields.items()}})
    return {"running": st["handle"] is not None, "error": st["error"], "body": body, "plays": out}


def run(step, args):
    if step == "sg_measure":
        return measure(args)
    if step == "sg_rec":
        return rec(args)
    if step == "sg_rec_measure":
        return rec_measure(args)
    raise ValueError(f"모르는 단계: {step}")
