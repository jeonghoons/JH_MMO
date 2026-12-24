"""몬스터 동작의 바닥 접촉 재기와 고치기: 변형된 메시가 바닥에 묻힌 깊이를 재고, 손발을 바닥 높이에 맞추거나 디딘 자리에 고정한다.

monster.run이 부른다(world_step step="mn_floor" / "mn_limb_fix").
  mn_floor {"name", "seq", "times": [...], "below": 0} → 시각마다 메시의 가장 낮은 높이와, 바닥 아래로 내려간 부위(가장 가까운 뼈별 최저 높이)
  mn_limb_fix {"name", "seq", "root_lift": [[초, cm], ...], "limbs": [{
      "chain": [위 뼈, 가운데 뼈, 끝 뼈],   # 끝 뼈의 방향은 그대로 두고 두 뼈로 맞춘다
      "tip": 발끝 뼈(비우면 끝 뼈),
      "floor": "lift"(묻힌 만큼 들기) 또는 "plant"(뜬 것도 내려 바닥에 붙이기, 비우면 안 함) — 발 메시의 실제 최저 높이를 프레임마다 잰다,
      "offset": [[초, [x, y, z]], ...],   # 이 시각에 발끝을 이만큼 옮긴다(스윙 발 들기, 디딘 발 미끄러짐 줄이기)
      "pin": [{"t": [시작, 끝], "at": 초, "blend": 0.1}]}]}  # 이 구간에는 발끝을 at 시각의 자리에 고정
시퀀스를 그 자리에서 고치므로 mn_crop으로 다시 자른 직후 한 번만 한다(한 번 더 하면 거부).
"""
import math

import unreal

from jm_kit import anim_keys, monster, posed

EAL = unreal.EditorAssetLibrary
RTS = unreal.RelativeTransformSpace.RTS_COMPONENT
TAG = "JMLimbFix"
REACH = 12.0   # 바닥에서 이 높이(cm) 안의 정점만 손발의 최저 높이로 본다


def floor(name, seq, times, below=0.0):
    out = []
    for t in times:
        pts, bones = _posed(name, seq, t)
        low = _lows(pts, bones, below)
        out.append({"t": t, "min_z": round(min(p[2] for p in pts), 1), "low": {b: round(z, 1) for b, z in low.items()}})
    return out


def _posed(name, seq, t):
    """이 시각의 (메시 정점, 뼈 위치)."""
    a, c = anim_keys._posed_component(name, {"seq": seq, "time": t})
    try:
        bones = {b: c.get_socket_transform(b, RTS).translation for b in anim_keys._bones(c)}
        return list(posed._verts(posed._to_local(posed._copy(c), a)).values()), bones
    finally:
        monster.EAS().destroy_actor(a)


def _lows(pts, bones, below):
    """below보다 낮은 정점을 가장 가까운 뼈에 나눠 담은 뼈별 최저 높이."""
    low = {}
    for p in pts:
        if p[2] < below:
            q = unreal.Vector(*p)
            b = min(bones, key=lambda k: (bones[k] - q).length())
            low[b] = min(low.get(b, below), p[2])
    return low


def _between(u, v):
    """단위 벡터 u를 v로 돌리는 가장 짧은 회전."""
    w = 1.0 + u.dot(v)
    x = u.cross(v)
    n = math.sqrt(x.x ** 2 + x.y ** 2 + x.z ** 2 + w * w) or 1.0
    return unreal.Quat(x.x / n, x.y / n, x.z / n, w / n)


def _two_bone(a, b, c, target):
    """관절 위치 a-b-c의 끝을 target에 보내는 (위 뼈 회전, 아래 뼈 회전). 굽는 평면은 그대로 둔다."""
    l1, l2 = (b - a).length(), (c - b).length()
    d = min(max((target - a).length(), abs(l1 - l2) + 0.01), (l1 + l2) * 0.999)
    ang = lambda k: math.acos(min(max((l1 * l1 + l2 * l2 - k * k) / (2 * l1 * l2), -1.0), 1.0))
    axis = (a - b).cross(c - b)
    low = anim_keys._axis_quat((axis.x, axis.y, axis.z), math.degrees(ang(d) - ang((c - a).length())))
    reach = b + low.rotate_vector(c - b) - a
    goal = target - a
    up = _between(reach * (1.0 / reach.length()), goal * (1.0 / goal.length()))
    return up, up * low


def _weight(pin, t):
    t0, t1 = pin["t"]
    k = float(pin.get("blend", 0.1))
    f = min((t - t0 + k) / k, (t1 + k - t) / k, 1.0)
    f = max(f, 0.0)
    return f * f * (3 - 2 * f)


def fix(name, seq, limbs, root_lift=None):
    """먼저 뿌리 높이와 디딘 자리를 맞추고, 그 결과의 메시 높이를 재서 바닥에 맞춘다."""
    a = unreal.load_asset(anim_keys._seq_path(name, seq))
    if EAL.get_metadata_tag(a, TAG):
        raise RuntimeError(f"{seq}: 이미 고침 — mn_crop으로 다시 자른 뒤 부를 것")
    limbs = limbs or []
    out = {"pin": _pass(name, seq, limbs, root_lift, None)}
    if any(x.get("floor") for x in limbs):
        n, length = unreal.AnimationLibrary.get_num_frames(a), a.get_play_length()
        rows, plant = [], any(x.get("floor") == "plant" for x in limbs)
        for f in range(n + 1):
            pts, bones = _posed(name, seq, min(length * f / n, length - 1e-3))
            low = _lows(pts, bones, REACH if plant else 0.0)
            rows.append([min(low.get(b, REACH) for b in (x["chain"][2], x.get("tip") or x["chain"][2])) for x in limbs])
        out["floor"] = _pass(name, seq, limbs, None, rows)
    EAL.set_metadata_tag(a, TAG, "1")
    EAL.save_loaded_asset(a, False)
    return out


def _pass(name, seq, limbs, root_lift, lows):
    """lows가 없으면 root_lift·pin을, 있으면(프레임별·손발별 최저 높이) 바닥 맞춤을 적용한다."""
    a = unreal.load_asset(anim_keys._seq_path(name, seq))
    act, comp = anim_keys._posed_component(name, {"seq": seq, "time": 0.0})
    try:
        bones = anim_keys._bones(comp)
        parent = {b: str(comp.get_parent_bone(b)) for b in bones}
        real = {b: comp.get_socket_transform(b, RTS).translation for b in bones}
    finally:
        monster.EAS().destroy_actor(act)
    root, lib = bones[0], unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    length = a.get_play_length()
    local = [{b: lib.get_bone_pose_for_frame(a, b, f, False) for b in bones} for f in range(n + 1)]

    def world(f):
        # VARCO 뼈대는 위쪽 뼈에 배율 100이 있어, 위치는 배율을 곱해 내려가야 한다
        pos, rot, scl = {}, {}, {}
        for b in bones:
            x, p = local[f][b], parent[b]
            scl[b] = x.scale3d.x * (1.0 if b == root else scl[p])
            if b == root:
                dz = anim_keys._smooth(root_lift, length * f / n) if root_lift else 0.0
                pos[b], rot[b] = x.translation + unreal.Vector(0, 0, dz), x.rotation
            else:
                pos[b], rot[b] = pos[p] + rot[p].rotate_vector(x.translation * scl[p]), rot[p] * x.rotation
        return pos, rot

    frames = [world(f) for f in range(n + 1)]
    lift = unreal.Vector(0, 0, anim_keys._smooth(root_lift, 0.0) if root_lift else 0.0)
    off = {b: (frames[0][0][b] - lift - real[b]).length() for b in bones}
    bad = {b: round(v, 2) for b, v in off.items() if v > 1.0}   # 동작과 메시의 뼈 길이 차이로 1cm 안쪽은 어긋난다
    if bad:
        raise RuntimeError(f"{seq}: 계산한 뼈 위치가 실제와 다름(cm) {bad}")
    keys = {b: ([], [], []) for b in bones}
    moved = {}
    for f in range(n + 1):
        t = length * f / n
        pos, rot = frames[f]
        new = {b: local[f][b].rotation for b in bones}
        for li, limb in enumerate(limbs):
            up, mid, end = limb["chain"]
            tip = limb.get("tip") or end
            want = pos[tip]
            if lows is None:
                for pin in limb.get("pin", []):
                    at = frames[min(max(int(round(pin["at"] / length * n)), 0), n)][0][tip]
                    want = want + (at - want) * _weight(pin, t)
                if limb.get("offset"):
                    want = want + unreal.Vector(*anim_keys._smooth(limb["offset"], t))
            elif limb.get("floor"):
                z = lows[f][li]
                if z < 0.0 or (limb["floor"] == "plant" and z < REACH):
                    want = want - unreal.Vector(0, 0, z)
            d = want - pos[tip]
            if d.length() < 1e-3:
                continue
            moved[tip] = round(max(moved.get(tip, 0.0), d.length()), 1)
            qu, ql = _two_bone(pos[up], pos[mid], pos[end], pos[end] + d)
            r_up, r_mid = qu * rot[up], ql * rot[mid]
            new[up] = rot[parent[up]].inversed() * r_up
            new[mid] = r_up.inversed() * r_mid
            new[end] = r_mid.inversed() * rot[end]
        for b in bones:
            keys[b][0].append(pos[b] if b == root else local[f][b].translation)
            keys[b][1].append(new[b])
            keys[b][2].append(local[f][b].scale3d)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM limb fix"), True)
    for b in bones:
        ctrl.set_bone_track_keys(b, *keys[b], True)
    ctrl.close_bracket(True)
    return moved


def run(step, args):
    if step == "mn_floor":
        return floor(args["name"], args["seq"], args["times"], float(args.get("below", 0.0)))
    if step == "mn_limb_fix":
        return fix(args["name"], args["seq"], args.get("limbs"), args.get("root_lift"))
    raise ValueError(step)
