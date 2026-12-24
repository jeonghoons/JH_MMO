"""키 정의 JSON → AnimSequence (GP1, D-343 — VARCO에 없는 몬스터 동작을 직접 만든다. 예: 늑대 물기·선 대기).

world_step(name="", step="mn_keys", args={"spec": "<json 경로>"}) / step="mn_rig" args={"name", "base": {...}} 로 부른다.

정의 형식(모든 각도는 도, 거리는 cm, 시간은 초):
{
  "name": "Wolf",                          # jm_kit.monster 이름 → /Game/Character/Monster/<name>/
  "out": "Bite",                           # → Anims/AS_<name>_<out>
  "base": {"seq": "WalkStop", "time": 2.26},   # 기준 자세(이 프레임의 자세에 회전을 더함, {}이면 메시 참조 포즈)
  "length": 1.0,                           # 길이(초), 30fps
  "hit_time": 0.45,                        # 판정 시점(기록용, 몽타주 표식은 따로)
  "rot": {                                 # 뼈 회전: 컴포넌트 축(기준 자세에서의 방향) 기준 축-각
    "spine_005": {"axis": [1, 0, 0], "keys": [[0, 0], [0.3, -15], [0.45, 20], [1.0, 0]]}
                                           # 한 뼈를 여러 축으로 돌리려면 [{"axis", "keys"}, ...] (앞의 것부터 적용)
  },
  "root": {"keys": [[0, [0, 0, 0]], [0.45, [0, 25, -5]], [1.0, [0, 0, 0]]]},   # 뿌리 뼈 이동(컴포넌트 축)
  "wave": [                                # 반복 흔들림(숨쉬기·꼬리): 축-각 사인
    {"bone": "spine_002", "axis": [1, 0, 0], "amp": 2, "period": 2.0, "phase": 0}
  ]
}
- 축은 컴포넌트 공간(메시 기준)이다. 뼈마다 그 축을 기준 자세의 뼈 방향에 묶어 돌리므로 부모가 돌면 함께 돈다(FK).
- 키 사이는 부드럽게(smoothstep) 잇는다. 첫 키 앞·마지막 키 뒤는 끝값 유지.
- 반복 동작은 마지막 키를 첫 키와 같게, wave의 period는 length를 나누어떨어지게 둔다.
- 뼈 축·위치는 mn_rig로 본다(기준 자세의 컴포넌트 위치·부모·뼈의 앞 방향).
"""
import json
import math

import unreal

from jm_kit import monster

EAL = unreal.EditorAssetLibrary
FPS = 30


def _seq_path(name, seq):
    return seq if seq.startswith("/") else f"{monster._dir(name)}/Anims/AS_{name}_{seq}"


def _smooth(keys, t):
    """keys = [[t, v], ...] (v는 수 또는 리스트) → t에서의 값(smoothstep)."""
    if t <= keys[0][0]:
        return keys[0][1]
    for i in range(1, len(keys)):
        t0, v0 = keys[i - 1]
        t1, v1 = keys[i]
        if t <= t1:
            f = (t - t0) / max(t1 - t0, 1e-6)
            f = f * f * (3 - 2 * f)
            if isinstance(v0, list):
                return [a + (b - a) * f for a, b in zip(v0, v1)]
            return v0 + (v1 - v0) * f
    return keys[-1][1]


def _axis_quat(axis, deg):
    x, y, z = axis
    n = math.sqrt(x * x + y * y + z * z) or 1.0
    h = math.radians(deg) * 0.5
    s = math.sin(h) / n
    return unreal.Quat(x * s, y * s, z * s, math.cos(h))


def _posed_component(name, base):
    mesh = unreal.load_asset(monster._mesh_path(name))
    a = monster.EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
    c = a.skeletal_mesh_component
    c.set_skeletal_mesh_asset(mesh)
    c.set_update_animation_in_editor(True)
    seq = _seq_path(name, base["seq"]) if base.get("seq") else ""
    r = unreal.AnimAssetBuilder.pose_component_at_time(c, seq, float(base.get("time", 0.0)))
    if r.startswith("ERROR"):
        monster.EAS().destroy_actor(a)
        raise RuntimeError(r)
    return a, c


def _bones(c):
    return [str(c.get_bone_name(i)) for i in range(c.get_num_bones())]


def rig(name, base=None):
    """뼈 목록: 부모·기준 자세 컴포넌트 위치(cm)·뼈가 자식 쪽으로 향하는 방향(단위 벡터)."""
    base = base or {}
    a, c = _posed_component(name, base)
    try:
        bones = _bones(c)
        pos = {b: c.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT).translation for b in bones}
        out = []
        for b in bones:
            p = str(c.get_parent_bone(b))
            kids = [k for k in bones if str(c.get_parent_bone(k)) == b]
            d = None
            if kids:
                v = pos[kids[0]] - pos[b]
                L = v.length() or 1.0
                d = [round(v.x / L, 2), round(v.y / L, 2), round(v.z / L, 2)]
            q = pos[b]
            out.append({"bone": b, "parent": None if p == "None" else p,
                        "pos": [round(q.x, 1), round(q.y, 1), round(q.z, 1)], "dir_to_child": d})
        return {"mesh": monster._mesh_path(name), "base": base, "bones": out}
    finally:
        monster.EAS().destroy_actor(a)


def build(spec):
    name = spec["name"]
    base = spec["base"]
    length = float(spec["length"])
    n = max(int(round(length * FPS)), 1)
    out_path = f"{monster._dir(name)}/Anims/AS_{name}_{spec['out']}"
    # 복제할 틀 시퀀스(스켈레톤·설정용). 기준 자세가 참조 포즈(base.seq 없음)이면 template을 쓴다
    src = _seq_path(name, base.get("seq") or spec.get("template", "Hit"))

    # 기준 자세: 지역 변환(뼈별)과 컴포넌트 회전(축 변환용)
    a, c = _posed_component(name, base)
    try:
        bones = _bones(c)
        root = bones[0]
        cs = {b: c.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT) for b in bones}
        parent = {b: str(c.get_parent_bone(b)) for b in bones}
    finally:
        monster.EAS().destroy_actor(a)
    cs_rot = {b: cs[b].rotation for b in bones}
    # 지역 변환 = 부모 컴포넌트 변환 기준 상대(기준 자세가 참조 포즈여도 같은 방식)
    base_local = {b: (cs[b] if parent[b] in ("None", "") else unreal.MathLibrary.make_relative_transform(cs[b], cs[parent[b]]))
                  for b in bones}

    rot = {b: (v if isinstance(v, list) else [v]) for b, v in spec.get("rot", {}).items()}
    waves = spec.get("wave", [])
    for b in list(rot) + [w["bone"] for w in waves]:
        if b not in base_local:
            raise RuntimeError(f"모르는 뼈: {b}")

    # 새 시퀀스: 기준 시퀀스를 복제해 길이와 트랙을 바꾼다(스켈레톤·압축 설정 유지)
    if EAL.does_asset_exist(out_path):
        # 지우고 새로 만들면 이 동작을 쓰는 몽타주·블렌드스페이스의 연결이 끊긴다 → 그 자리에서 키만 다시 쓴다
        seq = unreal.load_asset(out_path)
        EAL.remove_metadata_tag(seq, "JMLimbFix")   # 키를 다시 쓰므로 손발 맞춤(limb_fix)도 다시 해야 한다
    elif EAL.does_asset_exist(src):
        seq = EAL.duplicate_asset(src, out_path)
    else:
        # 동작이 하나도 없는 새 뼈대(관절 가동 시험 등): 빈 시퀀스를 메시 스켈레톤으로 새로 만든다
        fac = unreal.AnimSequenceFactory()
        fac.set_editor_property("target_skeleton", unreal.load_asset(monster._mesh_path(name)).skeleton)
        pkg, nm = out_path.rsplit("/", 1)
        seq = unreal.AssetToolsHelpers.get_asset_tools().create_asset(nm, pkg, unreal.AnimSequence, fac)
        if seq is None:
            raise RuntimeError(f"빈 시퀀스 생성 실패: {out_path}")
        ctrl0 = seq.get_editor_property("controller")
        ctrl0.set_frame_rate(unreal.FrameRate(FPS, 1), True)
        # 빈 시퀀스에는 뼈 트랙이 없어 set_bone_track_keys가 무시된다 → 모든 뼈 트랙을 먼저 만든다
        add = getattr(ctrl0, "add_bone_curve", None) or getattr(ctrl0, "add_bone_track")
        for b in bones:
            add(b, True)
    ctrl = seq.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM anim keys"), True)
    ctrl.set_number_of_frames(unreal.FrameNumber(n), True)
    for b in bones:
        bl = base_local[b]
        q_cs = cs_rot[b]
        pos, rts, scl = [], [], []
        for f in range(n + 1):
            t = length * f / n
            # 컴포넌트 축 회전 → 이 뼈의 지역 회전: q_local' = q_local * (inv(q_cs) * dq * q_cs)
            dq = unreal.Quat(0, 0, 0, 1)
            for k in rot.get(b, []):
                dq = _axis_quat(k["axis"], _smooth(k["keys"], t)) * dq
            for w in waves:
                if w["bone"] == b:
                    ang = w["amp"] * math.sin(2 * math.pi * (t / w["period"]) + math.radians(w.get("phase", 0)))
                    dq = _axis_quat(w["axis"], ang) * dq
            local_dq = q_cs.inversed() * dq * q_cs
            r = bl.rotation * local_dq
            tr = bl.translation
            if b == root and "root" in spec:
                o = _smooth(spec["root"]["keys"], t)
                tr = unreal.Vector(tr.x + o[0], tr.y + o[1], tr.z + o[2])
            pos.append(tr)
            rts.append(r)
            scl.append(bl.scale3d)
        ctrl.set_bone_track_keys(b, pos, rts, scl, True)
    ctrl.close_bracket(True)
    EAL.save_loaded_asset(seq, False)
    return {"seq": out_path, "frames": n + 1, "length": length, "hit_time": spec.get("hit_time")}


def run(step, args):
    if step == "mn_rig":
        r = rig(args["name"], args.get("base"))
        if args.get("out"):
            json.dump(r, open(args["out"], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
            return {"out": args["out"], "bones": len(r["bones"])}
        return r
    if step == "mn_keys":
        spec = args.get("spec_obj") or json.load(open(args["spec"], encoding="utf-8"))
        return build(spec)
    raise ValueError(step)
