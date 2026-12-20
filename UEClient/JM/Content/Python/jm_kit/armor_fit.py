"""원본은 읽기 전용이다. 매 실행 새 후보를 만들고 같은 기준에서 비교한다."""
import json
import math
import re
from itertools import product
from pathlib import Path

import unreal as u

from . import armor, garment as g, posed as p, skeleton_check
from .armor_rules import geometry_key


def _geometry(dm):
    points, faces = p._verts(dm), p._tris(dm)
    if list(points) != list(range(len(points))):
        raise ValueError("원본 정점 번호가 연속적이지 않습니다.")
    return dict(points=list(points.values()), tri=list(faces.values()),
                geometry=geometry_key(points.values(), faces.values()))


def export_sections(recipe, output):
    items = g.load_items()
    raw = {}
    for slot, spec in recipe.items():
        if "feet" in spec or "sections" in spec:
            raw[slot] = _geometry(g._dm_static(items[spec["source"]]["source"]))
    with Path(output).open("x", encoding="utf8") as f:
        json.dump(raw, f)


def _area(pt, ramps):
    x, y, z = pt
    axes = dict(x=x, abs_x=abs(x), y=y, z=z)
    return math.prod(armor._ramp(a, b, axes[key]) for key, a, b in ramps)


def _adjacent(dm):
    adj = {v: set() for v in p._verts(dm)}
    for i, j, k in p._tris(dm).values():
        adj[i].update((j, k))
        adj[j].update((i, k))
        adj[k].update((i, j))
    return adj


def _set(dm, v, pt):
    g.ED.set_vertex_position(dm, v, u.Vector(*pt), True)


def _shell(dm, spacing, angle):
    # 열린 소매와 옷깃을 남기려면 제거 결과를 여러 방향에서 비교한다.
    opt = u.GeometryScriptSelectHiddenTrianglesFromOutsideOptions()
    opt.sample_spacing = spacing
    opt.num_search_directions = 256
    opt.restrict_to_view_directions = [
        u.Vector(math.cos(i * math.pi / 8), math.sin(i * math.pi / 8), 0) for i in range(16)]
    opt.view_direction_angle_range = angle
    empty = u.GeometryScriptMeshSelection()
    dm, selection = u.GeometryScript_MeshRepair.select_hidden_triangles_from_outside(dm, opt, empty, empty)
    dm, count = g.ED.delete_selected_triangles_from_mesh(dm, selection)
    return u.GeometryScript_MeshRepair.compact_mesh(dm), count


def _mix(values, adj, strength):
    return {i: tuple((1 - strength) * x + strength * sum(values[j][a] for j in nb) / max(1, len(nb))
                     for a, x in enumerate(values[i])) for i, nb in adj.items()}


def _surface(dm, skin, tree, adj, radius, depth, gaps, passes, finish,
             neighbor_strength=.76, smooth_strength=.64):
    # 양면의 이동 차이를 줄인 뒤 이동량만 평활화해 원래의 접힘을 보존한다.
    initial, cells = p._verts(dm), {}

    def cell(pt):
        return tuple(math.floor(a / radius) for a in pt)

    for i, pt in initial.items():
        cells.setdefault(cell(pt), []).append(i)
    near = {}
    for i, pt in initial.items():
        bins = product(*(range(a - 1, a + 2) for a in cell(pt)))
        near[i] = [j for key in bins for j in cells.get(key, ()) if math.dist(pt, initial[j]) < radius]
    for gap in gaps:
        base = p._verts(dm)
        dm, _ = g._push_out(dm, skin, tree, depth, gap, gap)
        delta = {i: tuple(a - b for a, b in zip(pt, base[i])) for i, pt in p._verts(dm).items()}
        mixed = {}
        for i, nb in near.items():
            n = max(nb, key=lambda j: math.hypot(*delta[j]) - .12 * math.dist(base[j], base[i]))
            mixed[i] = tuple((1 - neighbor_strength) * a + neighbor_strength * b
                             for a, b in zip(delta[i], delta[n]))
        for _ in range(passes):
            mixed = _mix(mixed, adj, smooth_strength)
        for i, pt in base.items():
            _set(dm, i, (a + b for a, b in zip(pt, mixed[i])))
    return g._push_out(dm, skin, tree, *finish)[0]


def _details(dm, skin, tree, adj, ease=None, smooth=None):
    if ease:
        for strength in ease["strength"]:
            before = p._verts(dm)
            dm, _ = g._push_out(dm, skin, tree, ease["depth"], ease["gap"], ease["gap"])
            for i, new in p._verts(dm).items():
                alpha = strength * _area(before[i], ease["where"])
                _set(dm, i, (a + alpha * (b - a) for a, b in zip(before[i], new)))
    if smooth:
        for _ in range(smooth["passes"]):
            pts = p._verts(dm)
            for i, pt in pts.items():
                alpha = smooth["strength"] * max(_area(pt, area) for area in smooth["areas"])
                if not alpha or not adj[i]:
                    continue
                avg = [sum(pts[j][a] for j in adj[i]) / len(adj[i]) for a in range(3)]
                _set(dm, i, (a + (b - a) * alpha for a, b in zip(pt, avg)))
    return dm


def _weights(dm, i, row):
    total = sum(row.values())
    ws = []
    for bone, value in row.items():
        if value > 0:
            w = u.GeometryScriptBoneWeight()
            w.bone_index = bone
            w.weight = value / total
            ws.append(w)
    g._set_weights(dm, i, ws)


def _blend(dm, adj, passes, strength):
    weights = {}
    for i in adj:
        _, ws, _ = g.BW.get_vertex_bone_weights(dm, i)
        weights[i] = {w.bone_index: w.weight for w in ws if w.weight > 0}
    for _ in range(passes):
        merged = {}
        for i, nb in adj.items():
            total = {k: v * (1 - strength) for k, v in weights[i].items()}
            for j in nb:
                for k, a in weights[j].items():
                    total[k] = total.get(k, 0) + a * strength / len(nb)
            merged[i] = dict(sorted(total.items(), key=lambda z: -z[1])[:6])
        weights = merged
    for i, row in weights.items():
        _weights(dm, i, row)


def _bend(dm, calf, ball):
    names, _ = g._bone_names(dm)
    for i, pt in p._verts(dm).items():
        side = "_l" if pt[0] > 0 else "_r"
        c, b = _area(pt, calf), _area(pt, ball)
        _weights(dm, i, {names.index(key + side): value for key, value in
                         (("foot", max(0., 1 - c - b)), ("calf", c), ("ball", b))})


def penetration(dm, skin):
    hits = sorted(p._inside(p._verts(dm).values(), skin), key=lambda hit: -hit[1])
    return {"count": len(hits), "deepest_cm": hits[0][1] if hits else 0., "locations": hits[:10]}


def _fit(source, body, slot, spec, placed, report):
    dm = g._dm_static(source)
    if "feet" in spec or "sections" in spec:
        raw = _geometry(dm)
        if raw["geometry"] != placed["geometry"] or len(placed[body]) != len(raw["points"]):
            raise ValueError("단면 후보와 원본 정점이 다릅니다.")
        for i, pt in enumerate(placed[body]):
            if len(pt) != 3 or not all(math.isfinite(x) for x in pt):
                raise ValueError("좌표 오류")
            if "feet" in spec and (raw["points"][i][0] - spec["feet"]["split"]) * pt[0] <= 0:
                raise ValueError("장화 좌우가 바뀌었습니다.")
            _set(dm, i, pt)
    if "shell" in spec:
        dm, report["hidden"] = _shell(dm, **spec["shell"])
    if "place" in spec:
        cfg = spec["place"]
        dm, _, _ = g._place(dm, body, slot, cfg["ratio"], cfg["offset"], cfg["yaw"])
        if cfg.get("recenter"):
            dm, report["limbs"] = g._recenter_limbs(dm, body, slot)
    skin = g._dm_skel(g.profiles.body(body)["leader"])
    report["before"] = penetration(dm, skin)
    adj = _adjacent(dm)
    if spec.get("regions"):
        for i, pt in p._verts(dm).items():
            new = list(pt)
            for region in spec["regions"]:
                alpha = _area(pt, region["where"])
                new = [a + alpha * b for a, b in zip(new, region["move"])]
            _set(dm, i, new)
    skin, tree = g.SP.build_bvh_for_mesh(skin)
    if "surface" in spec:
        dm = _surface(dm, skin, tree, adj, **spec["surface"])
    dm = _details(dm, skin, tree, adj, spec.get("ease"), spec.get("smooth"))
    for args in spec.get("clearance", []):
        dm, _ = g._push_out(dm, skin, tree, *args)
    dm = g._transfer(skin, dm)
    dm, _ = g._restrict(dm, g.SLOT_RULES[slot]["bones"])
    if "blend" in spec:
        _blend(dm, adj, **spec["blend"])
    if "bend" in spec:
        _bend(dm, **spec["bend"])
    u.GeometryScript_Normals.recompute_normals(dm, u.GeometryScriptCalculateNormalsOptions())
    u.GeometryScript_Normals.compute_tangents(dm, u.GeometryScriptTangentsOptions())
    return dm


def candidate(run, body, slot, recipe, sections=None, *, build=False):
    """기본 실행은 경로만 보고한다. 기존 후보도 덮어쓰지 않는다."""
    if not re.fullmatch(r"[A-Za-z0-9_]+", run) or body not in ("F", "M") or slot not in (
            "top", "bottom", "boots", "gloves"):
        raise ValueError((run, body, slot))
    g._not_playing()
    spec = recipe[slot].copy()
    src = g.load_items()[spec.pop("source")]["source"]
    target = f"/Game/Equipment/_Preview/{run}/{body}/SK_{run}_{slot}_{body}"
    if not g.EAL.does_asset_exist(src) or g.EAL.does_asset_exist(target):
        raise ValueError(f"원본 누락 또는 출력 중복 {src} {target}")
    report = dict(source=src, path=target)
    if not build:
        return report
    if slot == "gloves":
        report["gloves"] = g.build_gloves_kit_hand(src, body, target, **spec)
    else:
        dm = _fit(src, body, slot, spec, (sections or {}).get(slot), report)
        g._write_skeletal(dm, g.template_path(body, slot), src, target, {}, physics_asset=False)
    check = skeleton_check.check(target, body, slot)
    if not check["ok"]:
        raise RuntimeError(str(check))
    saved = g._dm_skel(target)
    report["tri"] = g._tris(saved)
    report["after"] = penetration(saved, g._dm_skel(g.profiles.body(body)["leader"]))
    return report


def stage(run, keys, *, candidates=None, head_source=None, build=False):
    """승인한 게임용 재질을 쓰는 시험 사본을 만든다. 표와 기존 경로는 변경하지 않는다."""
    if not re.fullmatch(r"[A-Za-z0-9_]+", run):
        raise ValueError(run)
    g._not_playing()
    items = g.load_items()
    root = "/Game/Equipment/_Preview/" + run
    jobs = {}
    for key in keys:
        it = items[key]
        slot = it["slot"]
        if slot == "head":
            src = head_source or it["source"]
            jobs[slot] = dict(source=src, path=root + "/SM_Head", item=it)
        elif it.get("fit", {}).get("method") == "fitted":
            for body in "FM":
                name = slot + body
                fit = it["fit"].copy()
                if candidates is not None:
                    fit["fitted"] = candidates[name]["path"]
                out = f"{root}/{body}/SK_{slot}_{body}"
                jobs[name] = dict(source=fit["fitted"].format(body=body), path=out,
                                  item=dict(it, out=out, fit=fit), body=body)
        else:
            raise ValueError(f"먼저 착용 기준본을 지정하세요. {key}")
    for job in jobs.values():
        if not g.EAL.does_asset_exist(job["source"]):
            raise FileNotFoundError(job["source"])
        if g.EAL.does_asset_exist(job["path"]):
            raise FileExistsError(job["path"])
    result = {name: dict(source=job["source"], path=job["path"]) for name, job in jobs.items()}
    if not build:
        return result
    for name, job in jobs.items():
        it, path = job["item"], job["path"]
        if name != "head":
            result[name].update(armor.build_fitted(it, job["body"]))
            continue
        g.EAL.make_directory(root)
        mesh = g.EAL.duplicate_asset(job["source"], path)
        if not mesh:
            raise RuntimeError(path)
        mat = u.load_asset(it["source"]).get_material(0)
        if not mat or "/_Preview/" in mat.get_path_name():
            raise ValueError(f"게임용 머리 재질이 없습니다. {path}")
        mesh.set_material(0, mat)
        result[name].update(g.reduce_static_lods(path, it["attach"]["target_tris"]))
        if mesh.get_num_lods() != 3 or not g.EAL.save_loaded_asset(mesh, False):
            raise RuntimeError(f"정적 LOD 또는 저장 실패 {path}")
    return result
