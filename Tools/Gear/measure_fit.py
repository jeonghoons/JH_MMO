"""세트를 같은 자세로 재는 공통 측정(에디터 Python). ARGS: body, sets{이름:{슬롯:메시 경로}}, out.
관절 영역 삼각형의 넓이 비(<0.6 뭉침, >1.6 늘어남)와 옷 정점이 몸 안에 든 비율·최대 깊이를 잰다. 리그는 끝나면 지운다."""
import importlib, json, math, time, unreal
import jm_kit.posed as P
from jm_kit import garment, profiles, skeleton_check
A = "/Game/Character/Mannequin/Anims/"
RUN = A + "OneHandSword/AS_OneHandSword_Run"
SHOULDER = ["th_idle", "th_raise", "th_swing", "th_spin", "bow_draw", "sword_windup", "sword_skill_up"]
LEGS = [f"{RUN}@{f}@sword" for f in (0., .25, .5, .75)] + ["th_swing", "sword_skill_up"]
REGIONS = {
    "top": (SHOULDER, {"shoulder": (["clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r"], 18.), "elbow": (["lowerarm_l", "lowerarm_r"], 11.)}),
    "bottom": (LEGS, {"hip": (["thigh_l", "thigh_r"], 18.), "knee": (["calf_l", "calf_r"], 14.)}),
    "boots": (LEGS, {"ankle": (["foot_l", "foot_r"], 12.), "ball": (["ball_l", "ball_r"], 9.)}),
}
MAXV = 2500   # 관통 검사 표본 정점 수(세트마다 정점 수가 달라 비율로 비교)
def measure(body, meshes):
    leader = profiles.body(body)["leader"]
    bones = {n: (t.translation.x, t.translation.y, t.translation.z) for n, _p, t in skeleton_check.bones(leader)}
    out = {}
    for slot, path in meshes.items():
        poses, regions = REGIONS[slot]
        prefix = "LeatherCmp"
        try:
            rec = P.rig(prefix, body, {slot: path})
            lead = rec["lead"]
            bind = P._to_local(P._copy(rec["skel"][slot]), lead)
            bv, tris = P._verts(bind), P._tris(bind)
            area = {t: P._area(bv[a], bv[b], bv[c]) for t, (a, b, c) in tris.items()}
            region = {}
            for name, (joints, radius) in regions.items():
                cs = [bones[j] for j in joints]
                region[name] = [t for t, (a, b, c) in tris.items() if area[t] > 1e-4 and
                                min(P._d(tuple((bv[a][i] + bv[b][i] + bv[c][i]) / 3 for i in range(3)), j) for j in cs) <= radius]
            ids = sorted(bv); step = max(1, len(ids) // MAXV); sample = ids[::step]
            rows = {}
            def one(label, dm, skin):
                pv = P._verts(dm); r = {}
                for name, ts in region.items():
                    q = [P._area(*(pv[v] for v in tris[t])) / area[t] for t in ts]
                    w = sum(area[t] for t in ts) or 1.
                    r[name] = {"squash": round(100 * sum(area[t] for t, x in zip(ts, q) if x < P.SQUASH) / w, 1),
                               "stretch": round(100 * sum(area[t] for t, x in zip(ts, q) if x > P.STRETCH) / w, 1), "tris": len(ts)}
                hits = P._inside([pv[v] for v in sample], skin)
                d = sorted(h[1] for h in hits)
                r["inside"] = {"pct": round(100 * len(hits) / len(sample), 1), "over_0.5cm_pct": round(100 * sum(x > .5 for x in d) / len(sample), 1),
                               "max_cm": round(d[-1], 2) if d else 0.}
                rows[label] = r
            one("bind", bind, P._to_local(P._copy(rec["skel"]["body"]), lead))
            for pose in poses:
                P.pose(prefix, pose)
                one(pose if "@" not in pose else "run_" + pose.split("@")[1], P._to_local(P._copy(rec["skel"][slot]), lead),
                    P._to_local(P._copy(rec["skel"]["body"]), lead))
            out[slot] = {"tris": len(tris), "poses": rows}
        finally:
            P.clear(prefix)
    return out
t0 = time.time()
sets = ARGS["sets"]
for name, meshes in sets.items():
    if meshes == "outfit": meshes = profiles.body(ARGS["body"])["outfit"]
    elif isinstance(meshes, str):
        items = garment.load_items(); meshes = {s: garment.out_path(items[f"{meshes}_{k}"], ARGS["body"]) for s, k in (("top", "Top"), ("bottom", "Bottom"), ("boots", "Boots"))}
    if ARGS.get("slots"): meshes = {k: v for k, v in meshes.items() if k in ARGS["slots"]}
    res = {"body": ARGS["body"], "set": name, "meshes": meshes, "result": measure(ARGS["body"], meshes)}
    with open(f"{ARGS['out']}/{name}_{ARGS['body']}.json", "w", encoding="utf-8") as f: json.dump(res, f, ensure_ascii=False, indent=1)
    print(name, ARGS["body"], round(time.time() - t0, 1), "초")
