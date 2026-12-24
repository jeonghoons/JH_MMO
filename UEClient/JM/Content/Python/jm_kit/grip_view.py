"""무기 파지 맞춤: 주먹 구멍의 축을 재고, 손잡이 축과의 어긋남을 재고, 후보 값을 실제 동작 자세에 붙여 가까이 찍는다.

world_step(name="", step="gv_*", args) 으로 부른다(에디터 재시작 불필요). gv_save만 items.json을 바꾸고 나머지는 재고 찍기만 한다.
  gv_fist {"body": "M"|"F", "hand": "r"|"l", "poses": [posed.POSES 키]} → 자세마다 주먹 구멍의 중심·축·안쪽 반지름(손뼈 기준, cm)
  gv_handle {"weapon": items.json 키, "from": -8, "to": 8} → 손잡이 축을 따라 1cm마다 중심·반지름(무기 메시 기준, 원점 = 쥐는 점)
  gv_check {"body", "weapon", "hand", "poses", "gloves", "rel"} → 자세마다 손잡이 축과 구멍 축의 거리(cm)·각도(도)
  gv_fit {"body", "weapon", "hand", "poses", "grip": [시작, 끝], "roll": 0, "two_hands": 0~1} → 구멍에 손잡이를 넣는 부착 값 후보.
      grip은 무기의 긴 축 좌표(gv_handle의 at)로 준 쥐는 구간이고 그 가운데가 주먹 가운데에 온다(gv_check에도 같은 값을 준다).
      날의 방향(손잡이 축 둘레 회전)은 지금 값을 따르고 roll(도)로 더 돌린다.
      two_hands는 양손 무기에서 축을 오른 주먹 구멍 축(0)과 두 주먹을 잇는 선(1) 사이에서 고른다
  gv_shot {"body", "weapon", "poses", "gloves", "shield", "rel", "shield_rel", "hand", "views", "dist", "label"} → 손 근접 사진 경로
      views: palm(손바닥 쪽)·back(손등 쪽)·end(손잡이 끝에서 축을 따라)·front·side·top. gloves·shield는 items.json 키(비우면 없음),
      outfit은 함께 입힐 세트 번호("00")
  gv_save {"weapon", "body", "rel", "gloves": ""} → rel을 items.json에 저장. gloves를 비우면 무기·방패의 부착 값(manual.attach.{body}),
      주면 그 장갑의 grip_offsets(그 장갑을 낄 때만 더하는 값, 무기만). 게임 표에 넣는 일(내보내기·reimport)은 따로 한다
rel·shield_rel = {"loc": [x, y, z], "rot": [roll, pitch, yaw]}: 손뼈 기준 부착 값(kit_sockets.json의 소켓 값과 같은 형식). 비우면 지금 저장된 값(장갑 보정 포함).
"""
import json
import math
import os

import unreal

from jm_kit import garment, posed, preview

RTS = unreal.RelativeTransformSpace.RTS_COMPONENT
ML = unreal.MathLibrary
FINGERS = ("index", "middle", "ring", "pinky")
FINGER_THICKNESS = 0.85   # 뼈 중심에서 손가락 살 표면까지(cm)
PREFIX = "GVW"


def _v(p):
    return unreal.Vector(*p)


def _t(v):
    return [round(v.x, 3), round(v.y, 3), round(v.z, 3)]


def _rel(value):
    r = value["rot"]
    return unreal.Transform(location=_v(value["loc"]), rotation=unreal.Rotator(roll=r[0], pitch=r[1], yaw=r[2]))


def _rel_out(tf):
    r = tf.rotation.rotator()
    return {"loc": _t(tf.translation), "rot": [round(r.roll, 3), round(r.pitch, 3), round(r.yaw, 3)]}


def _circle(a, b, c):
    """세 점을 지나는 원의 (중심, 반지름)."""
    u, w = b - a, c - a
    n = u.cross(w)
    d = 2.0 * n.dot(n)
    if d < 1e-6:
        return None, None
    ctr = a + (n.cross(u) * w.dot(w) + w.cross(n) * u.dot(u)) * (1.0 / d)
    return ctr, (ctr - a).length()


def _fist(comp, hand):
    """네 손가락이 말린 원의 중심을 잇는 선 = 주먹 구멍의 축(손뼈 기준). 축은 새끼 → 검지(엄지 쪽) 방향."""
    inv = ML.invert_transform(comp.get_socket_transform(f"hand_{hand}", RTS))
    pos = lambda b: ML.transform_location(inv, comp.get_socket_transform(f"{b}_{hand}", RTS).translation)
    centers, radii, bend = [], [], {}
    for f in FINGERS:
        a, b, c = (pos(f"{f}_0{i}") for i in (1, 2, 3))
        tip = c + (c - b).normal() * ((c - b).length() * 0.85)
        ctr, r = _circle(a, b, tip)
        if ctr is None:
            return None
        centers.append(ctr)
        radii.append(r)
        bend[f] = round(math.degrees(math.acos(max(-1.0, min(1.0, (b - a).normal().dot((tip - c).normal()))))), 1)
    mid = (centers[0] + centers[1] + centers[2] + centers[3]) * 0.25
    axis = ((centers[0] - centers[3]) * 3.0 + (centers[1] - centers[2])).normal()
    return {"center": mid, "axis": axis, "inner_r": sum(radii) / 4 - FINGER_THICKNESS, "bend": bend}


def _near_origin(points, axis, gap=3.0):
    """axis 방향으로 gap(cm) 넘게 떨어진 덩어리를 나눠 원점에 가장 가까운 것만 남긴다 — 활시위를 손잡이로 재지 않게."""
    points = sorted(points, key=lambda p: p[axis])
    groups = [[points[0]]]
    for p in points[1:]:
        if p[axis] - groups[-1][-1][axis] > gap:
            groups.append([])
        groups[-1].append(p)
    return min(groups, key=lambda g: abs(sum(p[axis] for p in g) / len(g)))


def _handle(weapon, lo=-8.0, hi=8.0):
    """무기 메시의 긴 축을 1cm씩 잘라 중심과 반지름을 잰다. 긴 축은 메시 경계 상자로 정한다."""
    mesh = garment.load_items()[weapon]["source"]
    vs = list(posed._verts(garment._dm_static(mesh)).values())
    size = [max(p[i] for p in vs) - min(p[i] for p in vs) for i in range(3)]
    ax = size.index(max(size))
    o = [i for i in range(3) if i != ax]
    rows = []
    at = lo
    while at < hi:
        cut = [p for p in vs if at <= p[ax] < at + 1.0]
        for i in o if cut else ():
            cut = _near_origin(cut, i)
        if len(cut) >= 4:
            c = [(min(p[i] for p in cut) + max(p[i] for p in cut)) / 2 for i in o]
            half = sorted((max(p[i] for p in cut) - min(p[i] for p in cut)) / 2 for i in o)
            rows.append({"at": at + 0.5, "center": [round(x, 2) for x in c], "half": [round(x, 2) for x in half]})
        at += 1.0
    return {"mesh": mesh, "axis": "xyz"[ax], "range": [round(min(p[ax] for p in vs), 1), round(max(p[ax] for p in vs), 1)], "rows": rows}


def _handle_line(weapon, grip=None):
    """손으로 쥐는 구간 grip = [시작, 끝](긴 축 좌표 cm, 비우면 원점 ±4)의 손잡이 (가운데 점, 축) — 무기 메시 기준."""
    lo, hi = grip or (-4.0, 4.0)
    h = _handle(weapon, float(lo), float(hi))
    ax = "xyz".index(h["axis"])
    o = [i for i in range(3) if i != ax]
    rows = h["rows"]
    if not rows:
        raise RuntimeError(f"쥐는 자리에 메시가 없음: {weapon}")
    n = len(rows)
    ma = sum(r["at"] for r in rows) / n
    p, d = [0.0] * 3, [0.0] * 3
    d[ax] = 1.0
    den = sum((r["at"] - ma) ** 2 for r in rows) or 1.0
    for k, i in enumerate(o):
        mc = sum(r["center"][k] for r in rows) / n
        d[i] = sum((r["at"] - ma) * (r["center"][k] - mc) for r in rows) / den
        p[i] = mc - d[i] * ma
    axis = _v(d).normal()
    return _v(p) + _v(d) * ((lo + hi) / 2), axis


def _rig(body, weapon, gloves="", shield="", outfit=""):
    load = {s: f"{outfit}_{s.capitalize()}" for s in ("top", "bottom", "boots")} if outfit else {}
    if gloves:
        load["gloves"] = gloves
    if shield:
        load.update(shield=shield, sword=weapon)
    rec = posed.rig(PREFIX, body, load, weapon, (0.0, -12000.0, 0.0))
    for comp in rec["skel"].values():
        comp.set_bounds_scale(20.0)   # 가까이서 찍으면 기준 자세의 경계 상자가 화면 밖이라 장갑·손이 통째로 사라진다
    return rec


def _attach(rec, slot, rel):
    """slot(weapon·offhand)을 손뼈 기준 rel로 다시 붙인다. rel이 없으면 지금 값의 손뼈 기준 변환을 돌려주기만 한다."""
    sc, s = rec[slot]
    comp = rec["skel"]["body"]
    bone = str(comp.get_socket_bone_name(s["socket"]))
    if rel is None:
        world = ML.compose_transforms(s["transform"], comp.get_socket_transform(s["socket"], RTS))
        return bone, ML.compose_transforms(world, ML.invert_transform(comp.get_socket_transform(bone, RTS)))
    tf = _rel(rel)
    rule = unreal.AttachmentRule.SNAP_TO_TARGET
    sc.get_owner().attach_to_component(comp, bone, rule, rule, rule, False)
    rec[slot] = (sc, dict(s, socket=bone, transform=tf))
    sc.set_relative_transform(tf, False, True)
    return bone, tf


def _row_id(weapon):
    """무기 키("02_Bow")의 ItemTable 행 번호. 세트 번호 = 앞 두 자리, 끝자리 = 한손검 1·활 2·양손검 3."""
    kind = {"OneHandSword": 1, "Bow": 2, "TwoHandSword": 3}[weapon[3:]]
    return str(6000 + (int(weapon[:2]) + 1) * 100 + kind)


def _saved_rel(rec, weapon, gloves, body):
    """gloves에 저장된 파지 보정까지 더한 지금 값. 보정이 없으면 None(부착 값 그대로)."""
    grip = garment.load_items()[gloves].get("grip_offsets", {}).get(_row_id(weapon), {}).get(body) if gloves else None
    if not grip:
        return None
    _, base = _attach(rec, "weapon", None)
    return _rel_out(ML.compose_transforms(_rel(grip), base))


def save(a):
    weapon, body, gloves = a["weapon"], a["body"], a.get("gloves", "")
    rec = _rig(body, "00_OneHandSword", "", weapon) if weapon.endswith("Shield") else _rig(body, weapon)
    try:
        slot = "offhand" if weapon.endswith("Shield") else "weapon"
        comp, socket = rec["skel"]["body"], rec[slot][1]["socket"]
        bone = str(comp.get_socket_bone_name(socket))
        at = ML.compose_transforms(comp.get_socket_transform(socket, RTS), ML.invert_transform(comp.get_socket_transform(bone, RTS)))
        if gloves:
            _, at = _attach(rec, slot, None)
        new = ML.compose_transforms(_rel(a["rel"]), ML.invert_transform(at))
    finally:
        posed.clear(PREFIX)
    path = os.path.join(os.path.dirname(__file__), "items.json")
    with open(path, encoding="utf-8") as f:
        raw = json.load(f)
    if gloves:
        value = _rel_out(new)
        raw[gloves].setdefault("grip_offsets", {}).setdefault(_row_id(weapon), {})[body] = value
    else:
        q = new.rotation
        value = {"loc": [round(x, 4) for x in (new.translation.x, new.translation.y, new.translation.z)],
                 "rot": [round(x, 6) for x in (q.x, q.y, q.z, q.w)], "scale": [1.0, 1.0, 1.0]}
        raw[weapon].setdefault("manual", {}).setdefault("attach", {})[body] = value
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(raw, ensure_ascii=False, indent=2) + "\n")
    return {"weapon": weapon, "body": body, "gloves": gloves, "saved": value}


def _hands(rec, bone, hand):
    return hand or bone[-1]


def check(a):
    rec = _rig(a["body"], a["weapon"], a.get("gloves", ""))
    try:
        bone, tf = _attach(rec, "weapon", a.get("rel") or _saved_rel(rec, a["weapon"], a.get("gloves", ""), a["body"]))
        p, d = _handle_line(a["weapon"], a.get("grip"))
        out = {"bone": bone, "rel": _rel_out(tf), "poses": {}}
        comp = rec["skel"]["body"]
        for pk in a["poses"]:
            posed.pose(PREFIX, pk)
            for hand in a.get("hands") or [a.get("hand") or bone[-1]]:
                f = _fist(comp, hand)
                if f is None:
                    out["poses"][pk] = "손가락이 펴져 있음"
                    continue
                to = ML.compose_transforms(tf, comp.get_socket_transform(bone, RTS))
                to = ML.compose_transforms(to, ML.invert_transform(comp.get_socket_transform(f"hand_{hand}", RTS)))
                hp, hd = ML.transform_location(to, p), ML.transform_direction(to, d).normal()
                off = f["center"] - hp
                off = off - hd * off.dot(hd)
                deg = math.degrees(math.acos(min(1.0, abs(hd.dot(f["axis"])))))
                out["poses"][f"{pk}/{hand}"] = { "gap_cm": round(off.length(), 2), "off": _t(off), "angle": round(deg, 1),
                                    "inner_r": round(f["inner_r"], 2), "bend": f["bend"]}
        return out
    finally:
        posed.clear(PREFIX)


def fit(a):
    rec = _rig(a["body"], a["weapon"])
    try:
        bone, tf = _attach(rec, "weapon", a.get("rel") or _saved_rel(rec, a["weapon"], a.get("gloves", ""), a["body"]))
        hand = _hands(rec, bone, a.get("hand"))
        p, d = _handle_line(a["weapon"], a.get("grip"))
        comp = rec["skel"]["body"]
        fists, links = [], []
        for pk in a["poses"]:
            posed.pose(PREFIX, pk)
            f = _fist(comp, hand)
            if f:
                fists.append(f)
            other = _fist(comp, "l" if hand == "r" else "r") if a.get("two_hands") else None
            if f and other:
                to = ML.compose_transforms(comp.get_socket_transform("hand_l" if hand == "r" else "hand_r", RTS),
                                           ML.invert_transform(comp.get_socket_transform(f"hand_{hand}", RTS)))
                links.append((f["center"] - ML.transform_location(to, other["center"])).normal())
        if not fists:
            raise RuntimeError("쥔 자세가 없음")
        n = len(fists)
        ctr, axis = _v((0, 0, 0)), _v((0, 0, 0))
        for f in fists:
            ctr, axis = ctr + f["center"] * (1.0 / n), axis + f["axis"]
        axis = axis.normal()
        if links:
            line = _v((0, 0, 0))
            for x in links:
                line = line + x
            line = line.normal()
            line = line if line.dot(axis) > 0 else line * -1.0
            k = float(a["two_hands"])
            axis = (axis * (1.0 - k) + line * k).normal()
        now = ML.transform_direction(tf, d).normal()
        if now.dot(axis) < 0:
            axis = axis * -1.0
        turn = ML.quat_find_between_normals(now, axis)
        rot = ML.rotator_from_axis_and_angle(axis, float(a.get("roll", 0.0))).quaternion() * turn * tf.rotation
        loc = ctr - rot.rotate_vector(p)
        new = unreal.Transform(location=loc, rotation=rot.rotator())
        return {"bone": bone, "before": _rel_out(tf), "after": _rel_out(new), "fist_center": _t(ctr), "fist_axis": _t(axis),
                "inner_r": [round(f["inner_r"], 2) for f in fists]}
    finally:
        posed.clear(PREFIX)


def shot(a):
    rec = _rig(a["body"], a["weapon"], a.get("gloves", ""), a.get("shield", ""), a.get("outfit", ""))
    light = None
    try:
        bone, tf = _attach(rec, "weapon", a.get("rel") or _saved_rel(rec, a["weapon"], a.get("gloves", ""), a["body"]))
        if a.get("shield") and a.get("shield_rel"):
            _attach(rec, "offhand", a["shield_rel"])
        comp = rec["skel"]["body"]
        light = posed.EAS.spawn_actor_from_class(unreal.PointLight, _v((0, -12000, 200)))
        lc = light.point_light_component
        lc.set_editor_property("cast_shadows", False)
        lc.set_editor_property("attenuation_radius", 600.0)
        lc.set_intensity(float(a.get("light", 12.0)))
        out = []
        dist = float(a.get("dist", 55.0))
        for pk in a["poses"]:
            posed.pose(PREFIX, pk)
            hand = _hands(rec, bone, a.get("hand"))
            ws = unreal.RelativeTransformSpace.RTS_WORLD
            h = comp.get_socket_transform(f"hand_{hand}", ws)
            f = _fist(comp, hand)
            mid = comp.get_socket_location(f"middle_01_{hand}")
            tgt = ML.transform_location(h, f["center"]) if f else mid
            ax = ML.transform_direction(h, f["axis"]).normal() if f else _v((0, 0, 1))
            palm = tgt - mid
            palm = (palm - ax * palm.dot(ax)).normal()
            views = {"palm": palm * 0.9 + ax * 0.25, "back": palm * -0.9 + ax * 0.25, "end": ax * -0.97 + palm * 0.15,
                     "tip": ax * 0.97 + palm * 0.15,
                     "front": _v((0.1, 1.0, 0.1)), "side": _v((-1.0, 0.1, 0.1)), "side_l": _v((1.0, 0.1, 0.1)), "top": _v((0.05, 0.35, 1.0))}
            for name in a.get("views", ["palm", "back", "end", "front"]):
                cam = tgt + views[name].normal() * dist
                light.set_actor_location(cam + _v((0, 0, 25)), False, False)
                out.append(preview.shot(f"gv_{a.get('label', 'x')}_{a['body']}_{a['weapon']}_{pk}_{name}", (cam.x, cam.y, cam.z),
                                        (tgt.x, tgt.y, tgt.z), fov=float(a.get("fov", 40.0)), w=600, h=600))
        return {"rel": _rel_out(tf), "bone": bone, "shots": out}
    finally:
        if light:
            posed.EAS.destroy_actor(light)
        posed.clear(PREFIX)


def fist(a):
    any_weapon = {"r": "00_OneHandSword", "l": "00_Bow"}[a["hand"]]
    rec = _rig(a["body"], any_weapon)
    try:
        out = {}
        for pk in a["poses"]:
            posed.pose(PREFIX, pk)
            f = _fist(rec["skel"]["body"], a["hand"])
            out[pk] = f and {"center": _t(f["center"]), "axis": _t(f["axis"]), "inner_r": round(f["inner_r"], 2), "bend": f["bend"]}
        return out
    finally:
        posed.clear(PREFIX)


def run(step, args):
    if step == "gv_fist":
        return fist(args)
    if step == "gv_handle":
        return _handle(args["weapon"], float(args.get("from", -8)), float(args.get("to", 8)))
    if step == "gv_check":
        return check(args)
    if step == "gv_fit":
        return fit(args)
    if step == "gv_save":
        return save(args)
    if step == "gv_shot":
        return shot(args)
    raise ValueError(f"모르는 단계: {step}")
