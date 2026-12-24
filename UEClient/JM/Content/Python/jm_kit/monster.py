"""몬스터 외형(GP1, D-343): VARCO 리깅 메시·동작 FBX 반입과 점검.

world_step(name="", step="mn_*", args) 으로 부른다(에디터 재시작 불필요).
  mn_import {"name": "Wolf", "mesh": "C:/Temp/GP1/wolf_rig.fbx", "anims": {"Hit": "C:/Temp/GP1/wolf_hit.fbx", ...}}
      → /Game/Character/Monster/<name>/SK_Monster_<name> (+ 스켈레톤·머티리얼·텍스처)
        /Game/Character/Monster/<name>/Anims/AS_<name>_<키>
  mn_info {"name": "Wolf"} → 뼈 목록(부모 포함)·경계 상자·머티리얼 섹션 수·동작 길이
VARCO FBX는 경로가 짧은 곳(C:/Temp/...)에 둔다(경로가 길면 가져오기가 조용히 실패함, retarget.py와 같음).
"""
import math
import os
import struct

import unreal

EAL = unreal.EditorAssetLibrary
ROOT = "/Game/Character/Monster"
# 마을 NPC(GP5, D-351)도 같은 공정(VARCO 사람형 리그 + 매니퀸 동작 리타깃)이라 이 도구를 쓴다 — 폴더·접두만 다름
NPC_ROOT = "/Game/Character/Npc"
NPC_NAMES = {"GeneralMerchant", "AuctionClerk", "WatchCaptain",
             "Blacksmith", "Innkeeper", "Storekeeper", "GateGuard", "Ferryman"}


def _pfx(name):
    return "Npc" if name in NPC_NAMES else "Monster"


def _dir(name):
    # 빈 이름이면 "/Game/.../Monster//..." 경로가 되어 load_asset이 치명 오류로 에디터를 끈다(2026-12-15 실제 충돌)
    if not name or "/" in name:
        raise RuntimeError(f"몬스터 이름이 잘못됨: {name!r}")
    return f"{NPC_ROOT if name in NPC_NAMES else ROOT}/{name}"


def _mesh_path(name):
    return f"{_dir(name)}/SK_{_pfx(name)}_{name}"


def _import(fbx, dest_dir, dest_name, ui):
    if not os.path.isfile(fbx):
        raise FileNotFoundError(fbx)
    t = unreal.AssetImportTask()
    t.filename = fbx
    t.destination_path = dest_dir
    t.destination_name = dest_name
    t.automated = True
    t.save = True
    t.replace_existing = True
    t.options = ui
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    from jm_kit import garment
    garment.flip_varco_normals(t.imported_object_paths)   # VARCO FBX 노멀은 OpenGL 방식
    return [p.split(".")[0] for p in t.imported_object_paths]


def import_mesh(name, fbx, scale=1.0):
    """scale: 가져올 때 곱하는 배율(VARCO 메시는 키 1m로 정규화돼 옴 — 마을 NPC는 매니퀸 키에 맞춰 1.8, GP5)"""
    o = unreal.FbxImportUI()
    o.import_mesh = True
    o.import_as_skeletal = True
    o.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    o.import_animations = False
    o.import_materials = True
    o.import_textures = True
    o.create_physics_asset = False
    o.automated_import_should_detect_type = False
    if scale != 1.0:
        o.skeletal_mesh_import_data.set_editor_property("import_uniform_scale", float(scale))
    paths = _import(fbx, _dir(name), f"SK_{_pfx(name)}_{name}", o)
    mesh = unreal.load_asset(_mesh_path(name))
    if not isinstance(mesh, unreal.SkeletalMesh):
        raise RuntimeError(f"스켈레탈 메시 가져오기 실패: {fbx} → {paths}")
    return paths


def use_pbr(name):
    """VARCO 통짜 메시의 material_0(FBX 가져오기 = 옛 Phong 부모)을 장비 공용 PBR(M_Equip_PBR)로 바꾼다.
    옛 부모는 ORM 텍스처를 AmbientColorMap에 꽂아 분홍·주황빛이 몸에 더해진다(2026-12-16 GP5 경비대장 판금이 구리색).
    ORM은 선형(sRGB 끔)·마스크 압축으로 바꾼다. 반환: {mi, parent}."""
    from jm_kit import garment
    d = _dir(name)
    mi = unreal.load_asset(f"{d}/material_0")
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        raise RuntimeError(f"머티리얼 인스턴스가 아님: {d}/material_0")
    MEL = unreal.MaterialEditingLibrary
    texs = {"BaseColor": "base_color", "Normal": "normal", "ORM": "orm"}
    orm = unreal.load_asset(f"{d}/orm")
    orm.set_editor_property("srgb", False)
    orm.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    EAL.save_loaded_asset(orm)
    MEL.set_material_instance_parent(mi, unreal.load_asset(garment.ensure_pbr_master()))
    MEL.clear_all_material_instance_parameters(mi)
    for param, tex in texs.items():
        t = unreal.load_asset(f"{d}/{tex}")
        if t is None:
            raise RuntimeError(f"텍스처 없음: {d}/{tex}")
        MEL.set_material_instance_texture_parameter_value(mi, param, t)
    MEL.update_material_instance(mi)
    EAL.save_loaded_asset(mi)
    return {"mi": mi.get_path_name().split(".")[0], "parent": garment.PBR_MASTER}


def set_base_color(name, png=None, tex=None, param="BaseColor"):
    """통짜 메시 material_0(M_Equip_PBR 자식)의 BaseColor를 바꾼다. png를 주면 그 이름으로 NPC 폴더에 가져와 쓰고,
    tex(폴더 안 에셋 이름, 예 "base_color")를 주면 그 텍스처로 되돌린다. 얼굴 정면 투사 실험(GP5)용."""
    from jm_kit import glove_paint
    d = _dir(name)
    if png:
        t = glove_paint.import_texture(png, d, linear_mask=(param == "ORM"))
    else:
        t = unreal.load_asset(tex if (tex or '').startswith('/') else f"{d}/{tex or 'base_color'}")
    mi = unreal.load_asset(f"{d}/material_0")
    MEL = unreal.MaterialEditingLibrary
    MEL.set_material_instance_texture_parameter_value(mi, param, t)
    MEL.update_material_instance(mi)
    EAL.save_loaded_asset(mi)
    return {"mi": mi.get_path_name().split(".")[0], param: t.get_path_name().split(".")[0]}


def import_anim(name, key, fbx, scale=1.0):
    """scale: 메시를 가져올 때 쓴 배율과 같아야 한다. 다르면 동작을 틀 때 몸이 원래 크기(1m)로 줄어든다"""
    mesh = unreal.load_asset(_mesh_path(name))
    if mesh is None:
        raise RuntimeError(f"{_mesh_path(name)} 없음 — 메시 먼저")
    o = unreal.FbxImportUI()
    o.import_mesh = False
    o.import_as_skeletal = True
    o.mesh_type_to_import = unreal.FBXImportType.FBXIT_ANIMATION
    o.import_animations = True
    o.import_materials = False
    o.import_textures = False
    o.skeleton = mesh.get_editor_property("skeleton")
    o.automated_import_should_detect_type = False
    if scale != 1.0:
        o.anim_sequence_import_data.set_editor_property("import_uniform_scale", float(scale))
    paths = _import(fbx, f"{_dir(name)}/Anims", f"AS_{name}_{key}", o)
    seqs = [p for p in paths if isinstance(unreal.load_asset(p), unreal.AnimSequence)]
    if not seqs:
        raise RuntimeError(f"동작 가져오기 실패: {fbx} → {paths}")
    return seqs


def info(name):
    mesh = unreal.load_asset(_mesh_path(name))
    if mesh is None:
        return {"error": f"{_mesh_path(name)} 없음"}
    sk = mesh.get_editor_property("skeleton")
    bones = []
    # 뼈 이름: Python에서 참조 스켈레톤 조회가 제한적이라 가져온 동작의 트랙 이름으로 읽는다
    lib = unreal.AnimationLibrary
    seq_dir = f"{_dir(name)}/Anims"
    anims = {}
    if EAL.does_directory_exist(seq_dir):
        for p in EAL.list_assets(seq_dir, recursive=False):
            a = unreal.load_asset(p.split(".")[0])
            if isinstance(a, unreal.AnimSequence):
                anims[a.get_name()] = {"sec": round(a.get_play_length(), 3),
                                       "frames": lib.get_num_frames(a)}
                if not bones:
                    bones = [str(b) for b in lib.get_animation_track_names(a)]
    b = mesh.get_bounds()
    mats = mesh.get_editor_property("materials")
    return {"mesh": _mesh_path(name), "skeleton": sk.get_path_name().split(".")[0],
            "bounds_origin": [round(v, 1) for v in (b.origin.x, b.origin.y, b.origin.z)],
            "bounds_extent": [round(v, 1) for v in (b.box_extent.x, b.box_extent.y, b.box_extent.z)],
            "materials": [str(m.material_slot_name) for m in mats],
            "bones_from_anim": bones, "anims": anims}


SHEET_PREFIX = "MN_Sheet_"   # MN_View_(전시)와 겹치지 않게 — "MN_"이면 촬영이 전시를 지움(2026-12-15)
SHEET_ORIGIN = (0.0, 6000.0, 0.0)   # TestLevel 바닥 위, 장비 미리보기(원점 근처)·전시(mn_showcase, Y 3000)와 겹치지 않는 곳


def sheet(name, seq, times, yaw=0.0, spacing=None, cam_dist=None, label=None, view=None, look=None, weapon=None):
    """한 동작을 시점(초)마다 하나씩 세워 따로 찍는다 → Saved/MCShots/<label>_<i>.png 목록.
    한 장으로 이어 붙이기는 Tools/Varco/tile.py(에디터 Python에 PIL이 없음).
    카메라는 +X(메시 기준)에서 view = [앞뒤 기울기(+면 +Y 쪽에서), 높이 비율]로 본다. yaw로 메시를 돌려 보는 면을 고른다
    (늑대는 +Y를 보므로 yaw 0이면 옆면, 짐승인·수비병은 yaw 90)."""
    from jm_kit import preview
    mesh = unreal.load_asset(_mesh_path(name))
    if mesh is None:
        raise RuntimeError(f"{_mesh_path(name)} 없음")
    preview.clear(SHEET_PREFIX)
    ext = mesh.get_bounds().box_extent
    size = max(ext.x, ext.y, ext.z) * 2.0
    ox, oy, oz = SHEET_ORIGIN
    seq_path = "" if not seq else (seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    base = label or f"MN_{name}_{seq.rsplit('/', 1)[-1] or 'Ref'}"
    d = cam_dist or size * 1.7
    vy, vz = (view or [0.25, 0.15])
    tz = oz + ext.z
    # look = [x, y, z](세운 자리 기준 cm)를 주면 몸 가운데 대신 그 점을 본다(손 가까이 찍기)
    lx, ly, lz = (ox + look[0], oy + look[1], oz + look[2]) if look else (ox, oy, tz)
    out = []
    for i, t in enumerate(times):
        a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(ox, oy, oz), unreal.Rotator(0, 0, yaw))
        a.set_actor_label(f"{SHEET_PREFIX}{name}_{i}")
        wa = None
        try:
            c = a.skeletal_mesh_component
            c.set_skeletal_mesh_asset(mesh)
            c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            c.set_update_animation_in_editor(True)
            r = unreal.AnimAssetBuilder.pose_component_at_time(c, seq_path, float(t))
            if r.startswith("ERROR"):
                raise RuntimeError(r)
            wa = _attach_weapon(c, weapon, 1.0, f"{SHEET_PREFIX}{name}_{i}_Weapon") if weapon else None
            png = preview.shot(f"{base}_{i}", (lx + d, ly + d * vy, lz + d * vz), (lx, ly, lz), fov=45.0, w=480, h=400)
            out.append({"t": t, "png": png})
        finally:
            if wa:
                EAS().destroy_actor(wa)
            EAS().destroy_actor(a)
    return {"frames": out}


def root_fix(name, seq, bone, delta_file):
    """VARCO 동작의 몸 전체 이동은 뼈대 위의 `Root` 노드에 있는데 FBX 가져오기가 이 노드를 뼈로 받지 않아 버린다
    (2026-12-15: 사망이 공중에 뜨고 걷기의 위아래 흔들림이 사라짐). GLB에서 뽑은 Root 이동(쉰 자세 기준 차이, UE 축·cm)을
    UE 뿌리 뼈(bone)의 위치 키에 더한다. delta_file = {"times": [...], "deltas": [[x, y, z], ...]}.
    같은 시퀀스에 두 번 더하지 않도록 메타데이터 태그로 막는다(다시 하려면 FBX부터 다시 가져온다 — 새로 가져오면 태그도 사라짐).
    쓴 뒤 첫·끝 키를 다시 읽어 맞지 않으면 실패로 알린다(Astra 검토 2026-12-15)."""
    import json
    a = unreal.load_asset(seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    tag = EAL.get_metadata_tag(a, "JMRootFix")
    if tag:
        raise RuntimeError(f"이미 Root 보정됨({tag}) — 다시 하려면 FBX부터 다시 가져올 것")
    d = json.load(open(delta_file, encoding="utf-8"))
    ts, ds = d["times"], d["deltas"]
    lib = unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    length = a.get_play_length()

    def at(t):
        if t <= ts[0]:
            return ds[0]
        for i in range(1, len(ts)):
            if t <= ts[i]:
                f = (t - ts[i - 1]) / max(ts[i] - ts[i - 1], 1e-6)
                return [ds[i - 1][k] + (ds[i][k] - ds[i - 1][k]) * f for k in range(3)]
        return ds[-1]

    pos, rot, scl = [], [], []
    for fr in range(n + 1):
        x = lib.get_bone_pose_for_frame(a, bone, fr, False)
        dv = at(length * fr / max(n, 1))
        t = x.translation
        pos.append(unreal.Vector(t.x + dv[0], t.y + dv[1], t.z + dv[2]))
        rot.append(x.rotation)
        scl.append(x.scale3d)
    c = a.get_editor_property("controller")
    c.open_bracket(unreal.Text("JM root fix"), True)
    c.set_bone_track_keys(bone, pos, rot, scl, True)
    c.close_bracket(True)
    for fr in (0, n):
        got = lib.get_bone_pose_for_frame(a, bone, fr, False).translation
        want = pos[fr]
        if abs(got.x - want.x) + abs(got.y - want.y) + abs(got.z - want.z) > 0.05:
            raise RuntimeError(f"Root 보정 쓰기 실패: {bone} 키 {fr} {got} != {want}")
    EAL.set_metadata_tag(a, "JMRootFix", delta_file)
    if not EAL.save_loaded_asset(a, False):
        raise RuntimeError(f"저장 실패: {a.get_path_name()}")
    return {"seq": a.get_path_name(), "frames": n + 1, "first": [round(v, 1) for v in (pos[0].x, pos[0].y, pos[0].z)],
            "last": [round(v, 1) for v in (pos[-1].x, pos[-1].y, pos[-1].z)]}


def _interp_keys(keys, t):
    """keys = [[t, v], ...] 선형 보간(끝 밖은 끝값)."""
    if t <= keys[0][0]:
        return keys[0][1]
    for i in range(1, len(keys)):
        if t <= keys[i][0]:
            t0, v0 = keys[i - 1]
            t1, v1 = keys[i]
            return v0 + (v1 - v0) * (t - t0) / max(t1 - t0, 1e-6)
    return keys[-1][1]


# VARCO 네발 뼈대의 다리(위 → 발끝)
QUAD_LIMBS = [[b + s for b in chain] for s in ("_L", "_R")
              for chain in (("upper_arm", "forearm", "hand", "f_toe"), ("thigh", "shin", "foot", "toe"))]
PAW_FOLLOW_CM = 8.0   # 발이 쉰 높이보다 이만큼 들리면 발바닥이 다리를 완전히 따라 꺾인다


def axis_fix(name, seq, yaw):
    """VARCO는 네발짐승이 +Y(GLB +Z)를 본다고 보고 동작을 입힌다. 다른 쪽을 보는 메시를 리깅에 넣으면 몸 방향은 그대로인데
    다리를 옆으로 젓는다(2026-12-24 늑대). 몸통은 쉰 자세 기준 회전 변화를 yaw만큼 돌린 축으로 옮긴다.
    다리는 회전 변화가 아니라 뼈가 향하는 방향을 yaw만큼 돌려 맞춘다 — VARCO가 다리뼈 방향을 통째로 넣기 때문에,
    회전 변화만 옮기면 메시의 쉰 자세 굽힘이 지워져 뒷다리가 펴지고 발목이 앞으로 뒤집힌다.
    yaw = +Y에서 메시가 실제로 보는 쪽까지의 각도(도, -X를 보면 90). mn_root_fix 뒤, mn_crop 앞에 한 번만 한다."""
    from jm_kit import anim_keys
    a = unreal.load_asset(seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    if EAL.get_metadata_tag(a, "JMAxisFix"):
        raise RuntimeError("이미 축 보정됨 — 다시 하려면 FBX부터 다시 가져올 것")
    rest = {}
    act, c = anim_keys._posed_component(name, {})
    try:
        bones = anim_keys._bones(c)
        parent = {b: str(c.get_parent_bone(b)) for b in bones}
        for b in bones:
            rest[b] = c.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT)
    finally:
        EAS().destroy_actor(act)
    q = unreal.Quat()
    q.set_from_euler(unreal.Vector(0.0, 0.0, float(yaw)))
    side = q.rotate_vector(unreal.Vector(1.0, 0.0, 0.0))
    root, lib = bones[0], unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    keys = {b: ([], [], []) for b in bones}
    child = {u: v for limb in QUAD_LIMBS for u, v in zip(limb, limb[1:])}
    paw = {limb[-1]: limb[-2] for limb in QUAD_LIMBS}
    for fr in range(n + 1):
        old, new, at = {}, {}, {}
        local = {b: lib.get_bone_pose_for_frame(a, b, fr, False) for b in bones}
        for b in bones:
            x = local[b]
            p = parent[b]
            old[b] = x.rotation if b == root else old[p] * x.rotation
            t = x.translation
            if b == root:
                p0 = rest[b].translation
                t = p0 + q.rotate_vector(t - p0)
                at[b] = t
            else:
                at[b] = at[p] + new[p].rotate_vector(rest[p].rotation.unrotate_vector(rest[b].translation - rest[p].translation))
            if b in child:
                k = child[b]
                bone = rest[k].translation - rest[b].translation
                want = q.rotate_vector(old[b].rotate_vector(local[k].translation))
                # 옆으로 벌어진 정도는 쉰 자세 그대로 둔다 — 어깨 폭이 VARCO의 개와 달라 그대로 쓰면 앞발이 서로 엇갈린다
                want -= side * want.dot(side)
                out = bone.dot(side) / bone.length()
                want = want * (math.sqrt(1.0 - out * out) / want.length()) + side * out
                new[b] = unreal.MathLibrary.quat_find_between_vectors(bone, want) * rest[b].rotation
            elif b in paw:
                # 디딜 때는 쉰 자세처럼 평평하게, 들린 만큼 다리를 따라 꺾는다
                f = min(max((at[b].z - rest[b].translation.z) / PAW_FOLLOW_CM, 0.0), 1.0)
                leg = new[paw[b]] * rest[paw[b]].rotation.inversed() * rest[b].rotation
                new[b] = unreal.MathLibrary.quat_slerp(rest[b].rotation, leg, f * f * (3 - 2 * f))
            else:
                new[b] = q * (old[b] * rest[b].rotation.inversed()) * q.inversed() * rest[b].rotation
            keys[b][0].append(t)
            keys[b][1].append(new[b] if b == root else new[p].inversed() * new[b])
            keys[b][2].append(x.scale3d)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM axis fix"), True)
    for b in bones:
        ctrl.set_bone_track_keys(b, *keys[b], True)
    ctrl.close_bracket(True)
    EAL.set_metadata_tag(a, "JMAxisFix", str(yaw))
    EAL.save_loaded_asset(a, False)
    return {"seq": a.get_path_name(), "frames": n + 1, "bones": len(bones)}


def crop(name, src, out, segments, hold=0.0, fps=30, yaw=0.0, floor_z=None, drop_root_xy=None, loop_xy=False, loop_blend=0.0, center=None):
    """원본 시퀀스의 구간을 잘라(필요하면 구간마다 늘이거나 줄여) 새 시퀀스로 만든다(GP1, 2026-12-15 — Astra 추천 구간).
    segments = [[원본 시작초, 원본 끝초, 결과 길이초], ...] 를 차례로 잇는다(결과 길이 = 끝-시작이면 1배속).
    hold = 끝 자세를 이만큼 더 유지(사망). 원본 시각은 root_fix와 같은 기준(UE 시퀀스 시각 = GLB 시각).
    VARCO 동작은 원·지그재그로 돌며 움직여 구간마다 몸 방향이 다르다(2026-12-15 — 대기 +Y, 걷기 구간 -Y) →
      yaw = 뿌리 뼈를 컴포넌트 Z축으로 돌릴 각도(도). 수 하나면 고정, [[결과초, 도], ...]면 시각별(동작 중 도는 것 펴기).
      기준 방향은 +Y(지금 채택본·대기와 같음). 각도는 GLB 계산(발끝·골반 방향)으로 정해 넘긴다.
    floor_z = 뿌리 뼈(골반) 높이의 하한(cm) — 쓰러진 몸이 바닥에 묻히지 않게 모자란 만큼 올린다(사망).
    drop_root_xy = glb_root_delta.py 출력 JSON — root_fix로 더한 Root 수평 이동을 다시 빼 제자리에 둔다(사망 미끄러짐).
    loop_xy = 반복 동작: 돌린 뒤 뿌리 뼈 수평 위치의 시작·끝 차이를 시간에 비례해 빼 이음새가 튀지 않게 한다.
    loop_blend = 반복 동작: 끝의 이 시간(초) 동안 첫 구간 바로 앞의 자세로 섞어 끝 자세가 시작 자세와 같아지게 한다.
      첫 구간 시작 앞에 그만큼의 원본이 있어야 한다.
    center = [x, y]: 뿌리 뼈의 수평 위치를 여기로 옮긴다(반복 동작은 평균, 아니면 첫 자세 기준).
      동작마다 원본의 몸 자리가 달라 동작이 바뀔 때 몸이 옆으로 튀는 것을 막는다.
    원본의 메타데이터(JMRootFix 등)는 복제로 함께 옮겨지고, 자른 정보는 JMCrop 태그로 남긴다."""
    import json
    lib = unreal.AnimationLibrary
    src_path = src if src.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{src}"
    out_path = out if out.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{out}"
    a = unreal.load_asset(src_path)
    if a is None:
        raise RuntimeError(f"원본 없음: {src_path}")
    src_len = a.get_play_length()
    for s0, s1, d in segments:
        # s0 > s1 이면 거꾸로 재생(피격: 젖혔다가 되돌아오기)
        if not (0.0 <= min(s0, s1) and max(s0, s1) <= src_len + 1e-3 and s0 != s1) or d <= 0:
            raise RuntimeError(f"잘못된 구간 {s0}~{s1}→{d} (원본 길이 {src_len:.3f})")
    bones = [str(b) for b in lib.get_animation_track_names(a)]
    # 결과 시각 → 원본 시각 표
    total = sum(d for _, _, d in segments) + hold
    n = max(int(round(total * fps)), 1)
    times = []
    for f in range(n + 1):
        t = total * f / n
        acc = 0.0
        st = segments[-1][1]          # hold 구간: 마지막 구간의 끝 자세
        for s0, s1, d in segments:
            if t <= acc + d + 1e-6:
                st = s0 + (s1 - s0) * min(max((t - acc) / d, 0.0), 1.0)
                break
            acc += d
        times.append(st)
    if loop_blend and (loop_blend > segments[0][0] + 1e-6 or segments[0][1] < segments[0][0]):
        raise RuntimeError(f"loop_blend {loop_blend}초만큼의 앞부분이 원본에 없음: {segments[0]}")
    keys = {}
    for b in bones:
        pos, rot, scl = [], [], []
        for f, st in enumerate(times):
            x = lib.get_bone_pose_for_time(a, b, st, False)
            left = total * (n - f) / n
            if loop_blend and left < loop_blend:
                share = 1.0 - left / loop_blend
                share = share * share * (3.0 - 2.0 * share)
                x = unreal.MathLibrary.t_lerp(x, lib.get_bone_pose_for_time(a, b, segments[0][0] - left, False), share)
            pos.append(x.translation)
            rot.append(x.rotation)
            scl.append(x.scale3d)
        keys[b] = (pos, rot, scl)
    # 뿌리 뼈 손질: Root 수평 이동 빼기 → 골반 높이 하한 → 방향 돌리기(이 순서: 돌리기 전 원본 축에서 뺌)
    root = bones[0]
    pos, rot, scl = keys[root]
    if drop_root_xy:
        d = json.load(open(drop_root_xy, encoding="utf-8"))
        ts, ds = d["times"], d["deltas"]
        xs = [[t_, v[0]] for t_, v in zip(ts, ds)]
        ys = [[t_, v[1]] for t_, v in zip(ts, ds)]
        x0, y0 = _interp_keys(xs, times[0]), _interp_keys(ys, times[0])   # 시작 자리는 그대로
        pos = [unreal.Vector(p.x - (_interp_keys(xs, st) - x0), p.y - (_interp_keys(ys, st) - y0), p.z) for p, st in zip(pos, times)]
    if floor_z is not None:
        pos = [unreal.Vector(p.x, p.y, max(p.z, float(floor_z))) for p in pos]
    yaw_keys = yaw if isinstance(yaw, list) else [[0.0, float(yaw)]]
    if any(abs(v) > 1e-3 for _, v in yaw_keys):
        new_pos, new_rot = [], []
        for f, (p, r) in enumerate(zip(pos, rot)):
            q = unreal.Quat()
            q.set_from_euler(unreal.Vector(0.0, 0.0, _interp_keys(yaw_keys, total * f / n)))
            new_pos.append(q.rotate_vector(p))
            new_rot.append(q * r)
        pos, rot = new_pos, new_rot
    if loop_xy:
        dx, dy = pos[-1].x - pos[0].x, pos[-1].y - pos[0].y
        pos = [unreal.Vector(p.x - dx * f / n, p.y - dy * f / n, p.z) for f, p in enumerate(pos)]
    if center:
        used = pos[:-1] if loop_xy else pos[:1]
        dx, dy = (center[i] - sum((p.x, p.y)[i] for p in used) / len(used) for i in (0, 1))
        pos = [unreal.Vector(p.x + dx, p.y + dy, p.z) for p in pos]
    keys[root] = (pos, rot, scl)
    if EAL.does_asset_exist(out_path):
        # 지우고 다시 만들지 않고 키만 덮어쓴다 — 몽타주가 참조하는 시퀀스를 지우면 강제 삭제로 디스크 파일이 남음(2026-12-15)
        seq = unreal.load_asset(out_path)
        have = {str(b) for b in lib.get_animation_track_names(seq)}
        if have != set(bones):
            raise RuntimeError(f"뼈 트랙이 달라 덮어쓸 수 없음: {out_path}")
        have_fps = seq.get_editor_property("platform_target_frame_rate").get_editor_property("default").numerator
        if have_fps != fps:
            raise RuntimeError(f"재생 프레임률이 다름({have_fps} → {fps}): 블렌드스페이스에서 빼고(mn_fit_locomotion remove) "
                               f"mn_delete로 지운 뒤 다시 자를 것: {out_path}")
    else:
        seq = EAL.duplicate_asset(src_path, out_path if fps == 30 else out_path + "_Tmp")
    c = seq.get_editor_property("controller")
    c.open_bracket(unreal.Text("JM crop"), True)
    c.set_frame_rate(unreal.FrameRate(fps, 1), True)
    c.set_number_of_frames(unreal.FrameNumber(n), True)
    for b in bones:
        c.set_bone_track_keys(b, *keys[b], True)
    c.close_bracket(True)
    if seq.get_name() != out_path.rsplit("/", 1)[-1]:
        # 압축·재생 프레임률은 키 프레임률과 따로 있고(기본 30) Python에서 읽기 전용이다. 복제하면 키 프레임률을 따라온다
        # — 빠지면 60으로 잘라도 30으로 재생되고 get_num_frames가 절반만 세어 mn_limb_fix가 앞 절반만 쓴다
        seq = c = None   # 임시본을 붙잡고 있으면 지워지지 않고 메모리에 남아, 다음 '모두 저장' 때 디스크에 생긴다
        seq = EAL.duplicate_asset(out_path + "_Tmp", out_path)
        if not EAL.delete_asset(out_path + "_Tmp") or EAL.does_asset_exist(out_path + "_Tmp"):
            raise RuntimeError(f"임시본을 못 지움: {out_path}_Tmp")
    if lib.get_num_frames(seq) != n:
        raise RuntimeError(f"프레임 수 불일치 {lib.get_num_frames(seq)} != {n}: {out_path}")
    # 쓴 뒤 확인: 길이와 첫·끝 키(첫 뼈)
    if abs(seq.get_play_length() - total) > 0.5 / fps:
        raise RuntimeError(f"길이 불일치 {seq.get_play_length():.3f} != {total:.3f}")
    for fr in (0, n):
        got = lib.get_bone_pose_for_frame(seq, bones[0], fr, False).translation
        want = keys[bones[0]][0][fr]
        if abs(got.x - want.x) + abs(got.y - want.y) + abs(got.z - want.z) > 0.05:
            raise RuntimeError(f"자르기 쓰기 실패: {bones[0]} 키 {fr}")
    EAL.remove_metadata_tag(seq, "JMFloat")   # 키를 원본에서 다시 썼으므로 띄운 것도 처음으로 돌아간다
    EAL.set_metadata_tag(seq, "JMCrop", f"{src_path.rsplit('/', 1)[-1]} {segments} hold {hold} yaw {yaw} floor {floor_z} "
                                        f"drop_xy {bool(drop_root_xy)} loop_xy {loop_xy}")
    EAL.remove_metadata_tag(seq, "JMLimbFix")   # 다시 잘랐으므로 손발 맞춤(limb_fix)도 다시 해야 한다
    if not EAL.save_loaded_asset(seq, False):
        raise RuntimeError(f"저장 실패: {out_path}")
    return {"seq": out_path, "sec": round(total, 3), "frames": n + 1}


def anim_cleanup(name, delete, renames, dry_run=True):
    """한 몬스터 Anims 폴더 안에서 탈락 시퀀스를 지우고 채택본을 최종 이름으로 바꾼다(GP1, 2026-12-15).
    delete = ["XBIdle", ...] 또는 접두 "X*" (그 접두로 시작하는 전부), renames = {"NIdle": "Idle", ...}.
    지울 것·바꿀 것을 이 목록 밖에서 참조하면 멈춘다(AssetRegistry referencers). 바꿀 이름이 지울 목록에 있으면 먼저 지운다.
    전시 액터(SHOW_PREFIX)는 참조를 끊기 위해 먼저 지운다. 기본 dry_run."""
    from jm_kit import preview
    d = f"{_dir(name)}/Anims"
    pre = f"AS_{name}_"
    have = {p.split(".")[0].rsplit("/", 1)[1][len(pre):]: p.split(".")[0] for p in EAL.list_assets(d, False, False)}
    dels = set()
    for k in delete:
        dels |= {h for h in have if h.startswith(k[:-1])} if k.endswith("*") else ({k} if k in have else set())
    missing = [k for k in renames if k not in have] + [v for v in delete if not v.endswith("*") and v not in have]
    clash = [v for v in renames.values() if v in have and v not in dels and v not in renames]
    dels -= set(renames)                                   # 바꿀 원본은 지우지 않음
    touched = {have[k] for k in dels | set(renames)}
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    opt = unreal.AssetRegistryDependencyOptions(True, True, True, True, True)
    outside = {}
    for pkg in sorted(touched):
        refs = [str(r) for r in reg.get_referencers(pkg, opt) or []]
        refs = [r for r in refs if r not in touched and not r.startswith("/Temp")]
        if refs:
            outside[pkg] = refs
    out = {"delete": sorted(dels), "renames": renames, "missing": missing, "clash": clash,
           "outside_refs": outside, "dry_run": dry_run, "keep": sorted(set(have) - dels - set(renames))}
    if dry_run or missing or clash or outside:
        return out
    preview.clear(SHOW_PREFIX)
    out["deleted"] = [k for k in sorted(dels) if EAL.delete_asset(have[k])]
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    data = [unreal.AssetRenameData(unreal.load_asset(have[k]), d, f"{pre}{v}") for k, v in renames.items()]
    out["renamed"] = tools.rename_assets(data)
    out["saved"] = unreal.EditorLoadingAndSavingUtils.save_dirty_packages(False, True)
    redirs = [p.split(".")[0] for p in EAL.list_assets(d, False, False)
              if unreal.EditorAssetLibrary.find_asset_data(p).asset_class_path.asset_name == "ObjectRedirector"]
    out["redirectors_left"] = redirs
    return out


def finalize(drop_dirs, renames, dry_run=True):
    """시험 끝에 탈락 폴더를 지우고 채택 폴더를 최종 이름으로 옮긴다(GP1, 2026-12-15).
    drop_dirs = ["WolfV3", ...] (이 몬스터 루트 아래 폴더 이름, 통째로 삭제).
    renames = [{"from": "HornBeastV5a", "to": "HornBeast", "anims": {"WIdle": "Idle", ...}, "drop": ["GWalk", ...]}]
      — 에셋 이름 속 from을 to로 바꾸고, Anims는 anims 대응대로 이름을 바꾼다(대응에 없는 시퀀스는 drop에 있어야 함).
    지우기 → 옮기기(AssetTools.rename_assets, 참조 갱신) → 콘텐츠만 저장(맵은 저장하지 않음) → 리디렉터 정리 → 빈 옛 폴더 삭제.
    전시 액터(SHOW_PREFIX)는 참조를 끊기 위해 먼저 지운다. 기본 dry_run."""
    from jm_kit import equip_layout, preview
    root = "/Game/Character/Monster"
    plan, problems = [], []
    for r in renames:
        src, dst = f"{root}/{r['from']}", f"{root}/{r['to']}"
        anims, drop = r.get("anims", {}), set(r.get("drop", []))
        if EAL.does_directory_exist(dst) and r["to"] not in drop_dirs:
            problems.append(f"대상 폴더가 이미 있음: {dst}")
        for p in EAL.list_assets(src, True, False):
            pkg = p.split(".")[0]
            rel, name = pkg[len(src) + 1:].rsplit("/", 1) if "/" in pkg[len(src) + 1:] else ("", pkg[len(src) + 1:])
            if rel == "Anims" and name.startswith("AS_"):   # 몽타주·블렌드스페이스는 몬스터 이름만 바꾼다
                key = name[len(f"AS_{r['from']}_"):]
                if key in drop:
                    plan.append(("delete", pkg, None))
                    continue
                if key not in anims:
                    problems.append(f"대응 없는 시퀀스: {pkg}")
                    continue
                new = f"AS_{r['to']}_{anims[key]}"
            else:
                new = name.replace(r["from"], r["to"])
            plan.append(("move", pkg, f"{dst}/{rel}".rstrip("/") + f"/{new}" if rel else f"{dst}/{new}"))
    out = {"drop_dirs": [f"{root}/{d}" for d in drop_dirs], "plan": plan, "problems": problems, "dry_run": dry_run}
    if dry_run or problems:
        return out
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None:
        raise RuntimeError("PIE 중에는 정리할 수 없음")
    preview.clear(SHOW_PREFIX)
    out["deleted_dirs"] = {d: EAL.delete_directory(f"{root}/{d}") for d in drop_dirs}
    out["deleted_seqs"] = [p for k, p, _ in plan if k == "delete" and EAL.delete_asset(p)]
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    data = []
    for k, p, d in plan:
        if k == "move":
            data.append(unreal.AssetRenameData(unreal.load_asset(p), d.rsplit("/", 1)[0], d.rsplit("/", 1)[1]))
    out["renamed"] = tools.rename_assets(data)
    out["saved"] = unreal.EditorLoadingAndSavingUtils.save_dirty_packages(False, True)
    olds = [f"{root}/{r['from']}" for r in renames]
    out["redirectors"] = equip_layout.fix_redirectors(roots=olds, dry_run=False)
    out["old_left"] = {o: [str(x) for x in EAL.list_assets(o, True, False)] for o in olds}
    out["old_dirs_removed"] = {o: EAL.delete_directory(o) for o in olds if not out["old_left"][o]}
    return out


MANNY_MESH = "/Game/Character/Mannequin/Meshes/SKM_Manny_Simple"
MANNY_IK = "/Game/Character/Mannequin/Rigs/IK_Mannequin"


def ensure_retarget(name, rebuild=False):
    """매니퀸 → 몬스터(VARCO 사람형 뼈대) 리타기터. IK_Monster_<name>(자동 리타깃 정의 + FBIK) · RTG_Mannequin_<name>.
    VARCO 메시는 T자, 매니퀸은 A자라 대상 쪽에 원본 체인 방향으로 맞춘 포즈를 만든다(retarget.py와 같은 방식).
    루트 모션 오퍼레이션은 끈다(위치는 서버 권위)."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    ik_path = f"{_dir(name)}/IK_{_pfx(name)}_{name}"
    rtg_path = f"{_dir(name)}/RTG_Mannequin_{name}"
    rig = unreal.load_asset(ik_path)
    if rig is None or rebuild:
        if rig is None:
            rig = tools.create_asset(f"IK_{_pfx(name)}_{name}", _dir(name), unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        c = unreal.IKRigController.get_controller(rig)
        if not c.set_skeletal_mesh(unreal.load_asset(_mesh_path(name))):
            raise RuntimeError("IK 리그 메시 지정 실패")
        if not c.apply_auto_generated_retarget_definition():
            raise RuntimeError("자동 리타깃 정의 실패(뼈대 형식을 인식 못함)")
        c.apply_auto_fbik()
        # VARCO humanoid-fingers 뼈(HandLoRA_Bip01_L_Finger0~4 + 마디 1·2)는 자동 정의가 알아보지 못해 손가락 체인을 직접 넣는다
        from jm_kit import anim_keys
        actor, pc = anim_keys._posed_component(name, {})
        try:
            bones = set(anim_keys._bones(pc))
        finally:
            EAS().destroy_actor(actor)
        have = {str(ch.chain_name) for ch in c.get_retarget_chains()}
        for side in ("Left", "Right"):
            for i, f in enumerate(("Thumb", "Index", "Middle", "Ring", "Pinky")):
                b = f"HandLoRA_Bip01_{side[0]}_Finger{i}"
                if f"{side}{f}" not in have and b in bones:   # 뼈가 없으면 건너뜀
                    c.add_retarget_chain(f"{side}{f}", b, f"{b}2", "")
        EAL.save_loaded_asset(rig, False)
    src_rig = unreal.load_asset(MANNY_IK)
    rtg = unreal.load_asset(rtg_path)
    made = rtg is None
    if made:
        rtg = tools.create_asset(f"RTG_Mannequin_{name}", _dir(name), unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    S, T = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
    if made or rebuild:
        rc.set_ik_rig(S, src_rig)
        rc.set_ik_rig(T, rig)
        rc.set_preview_mesh(S, unreal.load_asset(MANNY_MESH))
        rc.set_preview_mesh(T, unreal.load_asset(_mesh_path(name)))
        rc.remove_all_ops()
        rc.add_default_ops()
        rc.assign_ik_rig_to_all_ops(S, src_rig)
        rc.assign_ik_rig_to_all_ops(T, rig)
        rc.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
        for old in [str(n) for n in rc.get_retarget_poses(T).keys()]:
            if old.startswith("JM_AutoAlign"):
                rc.remove_retarget_pose(old, T)
        pose = rc.create_retarget_pose("JM_AutoAlign", T)
        rc.set_current_retarget_pose(pose, T)
        rc.auto_align_all_bones(T)
        for i in range(rc.get_num_retarget_ops()):
            if "Root Motion" in str(rc.get_op_name(i)) and rc.get_retarget_op_enabled(i):
                rc.set_retarget_op_enabled(i, False)
        EAL.save_loaded_asset(rtg, False)
    tc = unreal.IKRigController.get_controller(rig)
    sc = unreal.IKRigController.get_controller(src_rig)
    return {"ik": ik_path, "rtg": rtg_path,
            "source_chains": [str(ch.chain_name) for ch in sc.get_retarget_chains()],
            "target_chains": [f"{ch.chain_name}:{tc.get_retarget_chain_start_bone(ch.chain_name)}->{tc.get_retarget_chain_end_bone(ch.chain_name)}"
                              for ch in tc.get_retarget_chains()],
            "mapping": {str(ch.chain_name): str(rc.get_source_chain(ch.chain_name)) for ch in tc.get_retarget_chains()},
            "ops": [f"{rc.get_op_name(i)}{'' if rc.get_retarget_op_enabled(i) else ' (off)'}" for i in range(rc.get_num_retarget_ops())]}


def hierarchy(mesh_path):
    sm = unreal.SkeletonModifier()
    sm.set_skeletal_mesh(unreal.load_asset(mesh_path))
    return {str(b): str(sm.get_parent_name(b)) for b in sm.get_all_bone_names()}


QUAD_CHAINS = [  # (체인 이름, 시작 뼈, 끝 뼈) — VARCO quadruped 뼈대
    ("Spine", "spine_001", "spine_003"), ("Neck", "spine_004", "spine_006"),
    ("ShoulderL", "shoulder_L", "shoulder_L"), ("ShoulderR", "shoulder_R", "shoulder_R"),
    ("FrontLegL", "upper_arm_L", "f_toe_L"), ("FrontLegR", "upper_arm_R", "f_toe_R"),
    ("HindLegL", "thigh_L", "toe_L"), ("HindLegR", "thigh_R", "toe_R"),
    ("Tail", "tail", "tail_002"),
]


def _quad_rig(path, mesh_path, chains):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    rig = unreal.load_asset(path)
    if rig is None:
        d, n = path.rsplit("/", 1)
        rig = tools.create_asset(n, d, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    c = unreal.IKRigController.get_controller(rig)
    if not c.set_skeletal_mesh(unreal.load_asset(mesh_path)):
        raise RuntimeError("IK 리그 메시 지정 실패")
    for ch in [str(x.chain_name) for x in c.get_retarget_chains()]:
        c.remove_retarget_chain(ch)
    c.set_retarget_root("spine")
    for n, a, b in chains:
        c.add_retarget_chain(n, a, b, "")
    EAL.save_loaded_asset(rig, False)
    return rig


def quad_self_retarget(name, keys, src_mesh=None, chains=None):
    """관절을 옮긴(leg_fix) 네발 메시로, 옮기기 전 메시(_Orig)에 맞는 동작을 FK 체인 리타깃으로 옮긴다.
    체인 안에서 회전을 길이 비율로 나눠 주므로 관절 높이가 달라도 다리 모양이 유지된다(2026-12-15 늑대 앞다리).
    keys = ["Walk", ...] → 원본 AS_<name>_<키>를 읽어 AS_<name>_<키>_RT로 만든다."""
    chains = chains or QUAD_CHAINS
    src_mesh = src_mesh or _mesh_path(name) + "_Orig"
    d = _dir(name)
    src = _quad_rig(f"{d}/IK_{name}_Orig", src_mesh, chains)
    dst = _quad_rig(f"{d}/IK_{name}_Fixed", _mesh_path(name), chains)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    rtg_path = f"{d}/RTG_{name}_Self"
    rtg = unreal.load_asset(rtg_path) or tools.create_asset(f"RTG_{name}_Self", d, unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    S, T = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
    rc.set_ik_rig(S, src)
    rc.set_ik_rig(T, dst)
    rc.set_preview_mesh(S, unreal.load_asset(src_mesh))
    rc.set_preview_mesh(T, unreal.load_asset(_mesh_path(name)))
    rc.remove_all_ops()
    rc.add_default_ops()
    rc.assign_ik_rig_to_all_ops(S, src)
    rc.assign_ik_rig_to_all_ops(T, dst)
    rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
    ops = []
    for i in range(rc.get_num_retarget_ops()):
        nm = str(rc.get_op_name(i))
        if "Root Motion" in nm or "IK" in nm and "FK" not in nm:
            rc.set_retarget_op_enabled(i, False)
        ops.append(f"{nm}{'' if rc.get_retarget_op_enabled(i) else ' (off)'}")
    EAL.save_loaded_asset(rtg, False)
    out = {"ops": ops, "made": {}}
    for key in keys:
        p = f"{d}/Anims/AS_{name}_{key}"
        ad = EAL.find_asset_data(p)
        ins = unreal.IKRetargetBatchOperationInputs()
        ins.set_editor_property("assets_to_retarget", [ad])
        ins.set_editor_property("source_mesh", unreal.load_asset(src_mesh))
        ins.set_editor_property("target_mesh", unreal.load_asset(_mesh_path(name)))
        ins.set_editor_property("ik_retarget_asset", rtg)
        ins.set_editor_property("search", f"AS_{name}_{key}")
        ins.set_editor_property("replace", f"AS_{name}_{key}_RT")
        ins.set_editor_property("target_path", f"{d}/Anims")
        ins.set_editor_property("use_source_path", False)
        ins.set_editor_property("include_referenced_assets", False)
        ins.set_editor_property("overwrite_existing_files", True)
        made = [str(m.package_name) for m in unreal.IKRetargetBatchOperation.run_batch_retarget(ins)]
        for m in made:
            a = unreal.load_asset(m)
            if a:
                EAL.save_loaded_asset(a, False)
        out["made"][key] = made
    return out


def retarget_anims(name, seqs):
    """매니퀸 시퀀스 목록 → <dir>/Anims/AS_<name>_<키>. seqs = {"키": "/Game/...시퀀스"}."""
    rtg = unreal.load_asset(f"{_dir(name)}/RTG_Mannequin_{name}")
    if rtg is None:
        raise RuntimeError("리타기터 없음 — mn_rtg 먼저")
    out = {}
    for key, p in seqs.items():
        ad = EAL.find_asset_data(p)
        if not ad.is_valid():
            raise RuntimeError(f"시퀀스 없음: {p}")
        stem = p.rsplit("/", 1)[1].split(".")[0]
        ins = unreal.IKRetargetBatchOperationInputs()
        ins.set_editor_property("assets_to_retarget", [ad])
        ins.set_editor_property("source_mesh", unreal.load_asset(MANNY_MESH))
        ins.set_editor_property("target_mesh", unreal.load_asset(_mesh_path(name)))
        ins.set_editor_property("ik_retarget_asset", rtg)
        ins.set_editor_property("search", stem)
        ins.set_editor_property("replace", f"AS_{name}_{key}")
        ins.set_editor_property("target_path", f"{_dir(name)}/Anims")
        ins.set_editor_property("use_source_path", False)
        ins.set_editor_property("include_referenced_assets", False)
        ins.set_editor_property("overwrite_existing_files", True)
        made = [str(m.package_name) for m in unreal.IKRetargetBatchOperation.run_batch_retarget(ins)]
        for m in made:
            a = unreal.load_asset(m)
            if a:
                EAL.save_loaded_asset(a, False)
        out[key] = made
    return out


def fix_child_translations(name, seq):
    """리타깃한 시퀀스의 뿌리 뼈 배율을 메시 참조 포즈 값으로 되돌린다(이동·회전은 그대로).
    VARCO 뼈대는 엉덩이(뿌리) 뼈에 배율 100이 있고 아래 뼈 이동은 m 단위(약 0.05)다. 리타기터는 뿌리 배율을 1로 써서
    몸이 1/100로 오그라든다(2026-12-15 수비병). 주의: 같은 이유로 손 소켓에 붙이는 무기는 100배가 되므로 절대 배율로 붙인다."""
    from jm_kit import anim_keys
    a = unreal.load_asset(seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    actor, c = anim_keys._posed_component(name, {})
    try:
        root = anim_keys._bones(c)[0]
        ref_scale = c.get_socket_transform(root, unreal.RelativeTransformSpace.RTS_COMPONENT).scale3d
    finally:
        EAS().destroy_actor(actor)
    lib = unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    pos, rot, scl = [], [], []
    for f in range(n + 1):
        x = lib.get_bone_pose_for_frame(a, root, f, False)
        pos.append(x.translation)
        rot.append(x.rotation)
        scl.append(ref_scale)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM fix root scale"), True)
    ctrl.set_bone_track_keys(root, pos, rot, scl, True)
    ctrl.close_bracket(True)
    EAL.save_loaded_asset(a, False)
    return {"seq": a.get_path_name(), "root": root, "scale": round(ref_scale.x, 3), "frames": n + 1}


def ref_translations(name, seq, bones):
    """시퀀스의 지정 뼈 이동 키를 지금 메시 참조 포즈의 지역 이동으로 덮어쓴다(회전·배율 유지).
    leg_fix로 관절을 옮긴 뒤, 옮기기 전 위치가 든 동작(VARCO 반입·옛 템플릿)이 피부를 옛 자리로 끌어 찌그러뜨린다(2026-12-15 늑대 앞다리)."""
    a = unreal.load_asset(seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    sm = unreal.SkeletonModifier()
    sm.set_skeletal_mesh(unreal.load_asset(_mesh_path(name)))
    lib = unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM ref translations"), True)
    out = {}
    for b in bones:
        ref_t = sm.get_bone_transform(b, False).translation
        x0 = lib.get_bone_pose_for_frame(a, b, 0, False).translation
        pos, rot, scl = [], [], []
        for f in range(n + 1):
            x = lib.get_bone_pose_for_frame(a, b, f, False)
            pos.append(ref_t)
            rot.append(x.rotation)
            scl.append(x.scale3d)
        ctrl.set_bone_track_keys(b, pos, rot, scl, True)
        out[b] = {"old": [round(x0.x, 4), round(x0.y, 4), round(x0.z, 4)], "new": [round(ref_t.x, 4), round(ref_t.y, 4), round(ref_t.z, 4)]}
    ctrl.close_bracket(True)
    EAL.save_loaded_asset(a, False)
    return {"seq": a.get_name(), "bones": out}


def rot_fix(name, seq, bone, axis, deg):
    """시퀀스 모든 프레임의 한 뼈에 같은 회전을 더한다(축은 참조 포즈의 컴포넌트 공간).
    VARCO 메시가 고개를 돌린 채 만들어진 경우(2026-12-15 늑대: 머리가 오른쪽으로 약 43도) 머리 뼈를 되돌린다.
    시퀀스마다 한 번만 — 두 번 부르면 두 배가 된다. anim_keys로 다시 만든 시퀀스에는 다시 부른다."""
    from jm_kit import anim_keys
    a = unreal.load_asset(seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}")
    actor, c = anim_keys._posed_component(name, {})
    try:
        q_cs = c.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_COMPONENT).rotation
    finally:
        EAS().destroy_actor(actor)
    local_dq = q_cs.inversed() * anim_keys._axis_quat(axis, deg) * q_cs
    lib = unreal.AnimationLibrary
    n = lib.get_num_frames(a)
    pos, rot, scl = [], [], []
    for f in range(n + 1):
        x = lib.get_bone_pose_for_frame(a, bone, f, False)
        pos.append(x.translation)
        rot.append(x.rotation * local_dq)
        scl.append(x.scale3d)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM rot fix"), True)
    ctrl.set_bone_track_keys(bone, pos, rot, scl, True)
    ctrl.close_bracket(True)
    EAL.save_loaded_asset(a, False)
    return {"seq": a.get_path_name(), "bone": bone, "deg": deg, "frames": n + 1}


def float_pose(name, seq, lift, still=1.0, bob_cm=0.0, tilt_deg=0.0):
    """걷는 다리를 멈추고 골반을 올려 떠 있는 동작으로 바꾼다(긴 로브를 입은 사람형). 시퀀스마다 한 번만.
    lift = 올릴 높이(cm), still = 다리를 기준 자세(곧게 늘어뜨림)로 바꾸는 정도(0~1). 둘 다 [[초, 값], ...]로 시각별로 줄 수 있다
      — 사망은 높이와 정도를 0으로 줄여 바닥에 떨어지게 한다.
    bob_cm = 한 번 재생하는 동안 한 번 오르내리는 폭의 절반, tilt_deg = 앞(+Y)으로 기울이는 각도(이동)."""
    from jm_kit import anim_keys
    path = seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}"
    a = unreal.load_asset(path)
    if a is None:
        raise RuntimeError(f"동작 없음: {path}")
    if EAL.get_metadata_tag(a, "JMFloat"):
        raise RuntimeError(f"이미 띄운 동작: {path} — 다시 하려면 mn_crop부터")
    lib = unreal.AnimationLibrary
    tracks = {str(b).lower() for b in lib.get_animation_track_names(a)}   # FName은 처음 만들어진 표기로 나온다(소문자일 수 있음)
    parents = {f"{side}{b}": f"{side}{p}" if p != "Hips" else p for side in ("Left", "Right")
               for b, p in (("UpLeg", "Hips"), ("Leg", "UpLeg"), ("Foot", "Leg"), ("ToeBase", "Foot"))}
    missing = {b for b in [*parents, "Hips"] if b.lower() not in tracks}
    if missing:
        raise RuntimeError(f"다리 뼈 트랙 없음: {sorted(missing)}")
    actor, c = anim_keys._posed_component(name, {})
    try:
        cs = {b: c.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT).rotation for b in set(parents) | {"Hips"}}
    finally:
        EAS().destroy_actor(actor)
    hang = {b: cs[p].inversed() * cs[b] for b, p in parents.items()}
    n, length = lib.get_num_frames(a), a.get_play_length()

    def value(v, t):
        return _interp_keys(v, t) if isinstance(v, list) else float(v)
    keys = {}
    for b in list(parents) + ["Hips"]:
        poses = [lib.get_bone_pose_for_frame(a, b, f, False) for f in range(n + 1)]
        pos, rot, scl = [x.translation for x in poses], [x.rotation for x in poses], [x.scale3d for x in poses]
        for f in range(n + 1):
            t = length * f / n
            if b == "Hips":
                # 뿌리 뼈라 지역 좌표 = 컴포넌트 좌표
                up = value(lift, t) + bob_cm * math.sin(2 * math.pi * f / n)
                pos[f] = unreal.Vector(pos[f].x, pos[f].y, pos[f].z + up)
                rot[f] = anim_keys._axis_quat((1, 0, 0), -tilt_deg) * rot[f]
            else:
                rot[f] = unreal.MathLibrary.quat_slerp(rot[f], hang[b], value(still, t))
        keys[b] = (pos, rot, scl)
    ctrl = a.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM float"), True)
    for b, k in keys.items():
        ctrl.set_bone_track_keys(b, *k, True)
    ctrl.close_bracket(True)
    EAL.set_metadata_tag(a, "JMFloat", f"lift {lift} still {still} bob {bob_cm} tilt {tilt_deg}")
    if not EAL.save_loaded_asset(a, False):
        raise RuntimeError(f"저장 실패: {path}")
    z = [p.z for p in keys["Hips"][0]]
    return {"seq": path, "frames": n + 1, "hips_z": [round(min(z), 1), round(max(z), 1)]}


def turn(name, seq, base, turns):
    """동작의 몇몇 뼈를 시각에 따라 돌린다. base = 고치기 전 동작의 사본(처음 부를 때 만든다) — 늘 사본에서 다시 만들므로 값을 바꿔 여러 번 불러도 쌓이지 않는다.
    turns는 순서대로 적용하고 앞에서 돌린 결과 위에 뒤가 쌓인다. 축과 방향은 모두 몸 좌표(+Y 앞, +Z 위)다.
      {"bone", "axis": [x, y, z], "deg": 값 또는 [[초, 도], ...]}
      {"bone", "aim": [x, y, z], "held": {"seq", "t", "dir"}, "weight": 값 또는 [[초, 0~1], ...]}
        — 손에 쥔 물건의 방향을 aim으로 향하게 한다. held는 그 물건의 방향(dir)을 아는 자세다
      {"bone": 골반, "lift": 값 또는 [[초, cm], ...]} — 높이를 더한다"""
    from jm_kit import anim_keys
    path = seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}"
    if not EAL.does_asset_exist(base) and EAL.duplicate_asset(path, base) is None:
        raise RuntimeError(f"사본을 만들지 못함: {base}")
    lib, src, dst = unreal.AnimationLibrary, unreal.load_asset(base), unreal.load_asset(path)
    parents = hierarchy(_mesh_path(name))

    def chain(bone):
        out = []
        while bone in parents:
            out.insert(0, bone)
            bone = parents[bone]
        return out

    def world(anim, bone, frame, local=None):
        q = unreal.Quat(0, 0, 0, 1)
        for b in chain(bone):
            q = q * (local[b] if local and b in local else lib.get_bone_pose_for_frame(anim, b, frame, False).rotation)
        return q

    def value(v, t):
        return _interp_keys(v, t) if isinstance(v, list) else float(v)
    n, length = lib.get_num_frames(src), src.get_play_length()
    for t in turns:
        if t["bone"] not in parents:
            raise RuntimeError(f"뼈 없음: {t['bone']}")
        if "held" in t:
            h = unreal.load_asset(t["held"]["seq"])
            f = round(t["held"]["t"] / h.get_play_length() * lib.get_num_frames(h))
            t["_dir"] = world(h, t["bone"], f).inversed().rotate_vector(unreal.Vector(*t["held"]["dir"]))
    bones = list(dict.fromkeys(t["bone"] for t in turns))
    keys = {b: ([], [], []) for b in bones}
    for f in range(n + 1):
        sec, poses = f / n * length, {b: lib.get_bone_pose_for_frame(src, b, f, False) for b in bones}
        local, pos = {b: x.rotation for b, x in poses.items()}, {b: x.translation for b, x in poses.items()}
        for t in turns:
            b = t["bone"]
            if "lift" in t:
                pos[b] = pos[b] + unreal.Vector(0, 0, value(t["lift"], sec))
                continue
            q = world(src, b, f, local)
            if "aim" in t:
                cur, to = q.rotate_vector(t["_dir"]), unreal.Vector(*t["aim"]).normal()
                axis = cur.cross(to)
                deg = math.degrees(math.atan2(axis.length(), cur.dot(to))) * value(t.get("weight", 1.0), sec)
                axis = (axis.x, axis.y, axis.z) if axis.length() > 1e-4 else (0, 0, 1)
            else:
                axis, deg = t["axis"], value(t["deg"], sec)
            local[b] = local[b] * (q.inversed() * anim_keys._axis_quat(axis, deg) * q)
        for b in bones:
            keys[b][0].append(pos[b])
            keys[b][1].append(local[b])
            keys[b][2].append(poses[b].scale3d)
    ctrl = dst.get_editor_property("controller")
    ctrl.open_bracket(unreal.Text("JM turn"), True)
    for b, k in keys.items():
        ctrl.set_bone_track_keys(b, *k, True)
    ctrl.close_bracket(True)
    if not EAL.save_loaded_asset(dst, False):
        raise RuntimeError(f"저장 실패: {path}")
    return {"seq": path, "bones": bones, "frames": n + 1}


def _pose_mesh(mesh_path, seq_path, t):
    a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
    c = a.skeletal_mesh_component
    c.set_skeletal_mesh_asset(unreal.load_asset(mesh_path))
    c.set_update_animation_in_editor(True)
    r = unreal.AnimAssetBuilder.pose_component_at_time(c, seq_path, float(t))
    if r.startswith("ERROR"):
        EAS().destroy_actor(a)
        raise RuntimeError(r)
    return a, c


def grip(name, seq, manny_seq, t, hand, socket="WeaponSocket_TwoHand", manny_hand="hand_r", manny_mesh=None, yaw=0.0, manny_height=None):
    """리타깃 몬스터의 손 뼈 기준 무기 부착 변환을 구한다: 매니퀸이 같은 원본 동작 t초에 쥔 무기 소켓의
    (손 대비 위치, 컴포넌트 회전)을 몬스터 손의 컴포넌트 회전 기준 지역 값으로 옮긴다. 위치는 키 비율로 줄인다.
    반환 loc·rot(쿼터니언 xyzw)·scale(키 비율)은 손 뼈에 붙일 때의 상대 변환(뼈의 월드 배율은 무시 — 절대 배율로 붙임).
    yaw = 몬스터 동작을 mn_crop으로 돌린 각도(도) — 매니퀸 쪽도 같은 만큼 돌려 맞춘다(2026-12-15 수비병 방향 보정)."""
    RTS = unreal.RelativeTransformSpace.RTS_COMPONENT
    am, cm = _pose_mesh(manny_mesh or MANNY_MESH, manny_seq, t)
    if not cm.does_socket_exist(socket):
        EAS().destroy_actor(am)
        raise RuntimeError(f"소켓 없음: {socket} — 소켓이 있는 매니퀸 메시를 manny_mesh로")
    try:
        sm = cm.get_socket_transform(socket, RTS)
        hm = cm.get_socket_transform(manny_hand, RTS)
        # 소켓만 실은 메시(Dev/Sockets/SKM_SocketCarrier)는 경계가 3cm라 키를 직접 준다(매니퀸 약 180)
        h_m = float(manny_height) if manny_height else cm.get_skeletal_mesh_asset().get_bounds().box_extent.z * 2
    finally:
        EAS().destroy_actor(am)
    ag, cg = _pose_mesh(_mesh_path(name), f"{_dir(name)}/Anims/AS_{name}_{seq}", t)
    try:
        hg = cg.get_socket_transform(hand, RTS)
        h_g = cg.get_skeletal_mesh_asset().get_bounds().box_extent.z * 2
    finally:
        EAS().destroy_actor(ag)
    k = h_g / h_m
    qy = unreal.Quat()
    qy.set_from_euler(unreal.Vector(0.0, 0.0, float(yaw)))
    off = qy.rotate_vector((sm.translation - hm.translation) * k)
    qinv = hg.rotation.inversed()
    loc = qinv.rotate_vector(off)
    rot = qinv * (qy * sm.rotation)
    return {"loc": [loc.x, loc.y, loc.z], "rot": [rot.x, rot.y, rot.z, rot.w], "scale": k,
            "height_manny": round(h_m, 1), "height_mesh": round(h_g, 1)}


# 리깅 검사 기준(2026-12-15 GP1 재작업): VARCO 자동 리깅이 메시 자세·비율에 따라 관절을 엉뚱한 곳에 둔 사례
# (짐승인 무릎이 엉덩이 높이, 늑대 목이 중심선에서 6cm) 이후, 동작을 만들기 전에 반드시 통과시킨다.
RIG_RULES = {
    "humanoid": {
        "center": ["Hips", "Spine", "Spine1", "Spine2", "Neck", "Head"],
        "pairs": [("LeftArm", "RightArm"), ("LeftForeArm", "RightForeArm"), ("LeftHand", "RightHand"),
                  ("LeftUpLeg", "RightUpLeg"), ("LeftLeg", "RightLeg"), ("LeftFoot", "RightFoot"),
                  ("LeftToeBase", "RightToeBase")],
        # 뼈: (최소, 최대) 키 대비 높이 비율
        "height": {"Hips": (0.42, 0.62), "LeftLeg": (0.2, 0.36), "LeftFoot": (0.02, 0.12),
                   "LeftToeBase": (-0.02, 0.05), "Head": (0.75, 0.95), "LeftArm": (0.65, 0.88)},
        # 손가락 뼈 이름은 리깅마다 다르다: Mixamo 꼴 또는 VARCO humanoid-fingers 꼴(둘 중 하나만 있으면 됨)
        "fingers": [("LeftHandIndex1", "HandLoRA_Bip01_L_Finger1"), ("RightHandIndex1", "HandLoRA_Bip01_R_Finger1")],
    },
    "quadruped": {
        "center": ["spine", "spine_001", "spine_002", "spine_003", "spine_004", "spine_005", "spine_006"],
        "pairs": [("upper_arm_L", "upper_arm_R"), ("hand_L", "hand_R"), ("f_toe_L", "f_toe_R"),
                  ("thigh_L", "thigh_R"), ("foot_L", "foot_R"), ("toe_L", "toe_R")],
        "height": {"f_toe_L": (-0.02, 0.08), "toe_L": (-0.02, 0.08), "hand_L": (0.0, 0.2)},
        # 머리 끝 뼈가 메시 앞쪽 끝(+Y)에서 이만큼 비율 안에 있어야 함(주둥이에 뼈가 닿는지)
        "front": ("spine_006", 0.25),
    },
}


def rig_check(name, kind, tol_cm=2.0):
    """참조 포즈 관절 위치를 메시 크기와 비교해 합격/불합격 목록을 낸다(동작 제작 전 관문)."""
    from jm_kit import anim_keys
    rules = RIG_RULES[kind]
    actor, c = anim_keys._posed_component(name, {})
    try:
        names = set(anim_keys._bones(c))
        RTS = unreal.RelativeTransformSpace.RTS_COMPONENT
        P = {b: c.get_socket_transform(b, RTS).translation for b in names}
        bb = c.get_skeletal_mesh_asset().get_bounds()
    finally:
        EAS().destroy_actor(actor)
    zmin = bb.origin.z - bb.box_extent.z
    H = bb.box_extent.z * 2
    fails, notes = [], []
    for b in rules["center"]:
        if b in P and abs(P[b].x - bb.origin.x) > tol_cm:
            fails.append(f"중심선 벗어남 {b} x={P[b].x - bb.origin.x:.1f}cm")
    for l, r in rules["pairs"]:
        if l in P and r in P:
            d = abs(P[l].x + P[r].x - 2 * bb.origin.x), abs(P[l].y - P[r].y), abs(P[l].z - P[r].z)
            if max(d) > tol_cm:
                fails.append(f"좌우 비대칭 {l}/{r} dx={d[0]:.1f} dy={d[1]:.1f} dz={d[2]:.1f}cm")
    for b, (lo, hi) in rules["height"].items():
        if b not in P:
            fails.append(f"뼈 없음 {b}")
            continue
        f = (P[b].z - zmin) / H
        (notes if lo <= f <= hi else fails).append(f"높이 {b} {f:.2f} (기준 {lo}~{hi})")
    for b in rules.get("fingers", []):
        if not any(x in P for x in b):
            notes.append(f"손가락 뼈 없음 {b[0]} —무기를 쥐려면 humanoid-fingers 리깅")
    if "front" in rules:
        b, frac = rules["front"]
        ymax = bb.origin.y + bb.box_extent.y
        gap = (ymax - P[b].y) / (bb.box_extent.y * 2)
        (notes if gap <= frac else fails).append(f"머리 끝 {b}가 메시 앞끝에서 {gap:.2f} (기준 {frac} 이하)")
    return {"name": name, "kind": kind, "height_cm": round(H, 1), "bones": len(names),
            "pass": not fails, "fails": fails, "ok": notes}


def rom_spec(name, kind, fingers=True):
    """관절 가동 시험(ROM) 동작 정의: 1초마다 한 부위씩 크게 굽혔다 편다(피부 찢어짐·가중치 확인용, 리깅 관문 2단계).
    축은 컴포넌트 공간. 방향(앞/뒤)이 틀려도 변형 확인에는 지장 없음."""
    def bump(t0, deg):  # t0~t0+1초: 0 → deg → 0
        return [[t0, 0], [t0 + 0.5, deg], [t0 + 1.0, 0]]
    rot = {}
    def add(b, axis, t0, deg):
        rot[b] = {"axis": axis, "keys": bump(t0, deg)} if b not in rot else rot[b]
    if kind == "humanoid":
        # 0~1 팔 내리기 · 1~2 팔꿈치 · 2~3 허벅지·무릎 · 3~4 허리 숙이기 · 4~5 목 돌리기 · 5~6 손가락 쥐기
        steps = [("LeftArm", [0, 1, 0], 0, 70), ("RightArm", [0, 1, 0], 0, -70),
                 ("LeftForeArm", [0, 0, 1], 1, 100), ("RightForeArm", [0, 0, 1], 1, -100),
                 ("LeftUpLeg", [1, 0, 0], 2, 70), ("LeftLeg", [1, 0, 0], 2, -110),
                 ("RightUpLeg", [1, 0, 0], 2, -40),
                 ("Spine1", [1, 0, 0], 3, 35), ("Spine2", [1, 0, 0], 3, 25),
                 ("Neck", [0, 0, 1], 4, 50), ("Head", [1, 0, 0], 4, 25)]
        if fingers:
            for side, sg in (("Left", 1), ("Right", -1)):
                for f in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
                    for j in (1, 2, 3):
                        steps.append((f"{side}Hand{f}{j}", [0, 1, 0], 5, 60 * sg))
                # VARCO humanoid-fingers 리깅의 뼈 이름(Finger0 = 엄지 … Finger4 = 새끼, 마디는 "", "1", "2")
                for f in range(5):
                    for j in ("", "1", "2"):
                        steps.append((f"HandLoRA_Bip01_{side[0]}_Finger{f}{j}", [0, 1, 0], 5, 60 * sg))
        length = 6.0
    else:
        # 0~1 목 들기/숙이기 · 1~2 고개 좌우 · 2~3 앞다리 · 3~4 뒷다리 · 4~5 등 휘기 · 5~6 꼬리
        steps = [("spine_004", [1, 0, 0], 0, 35), ("spine_005", [0, 0, 1], 1, 40),
                 ("upper_arm_L", [1, 0, 0], 2, -50), ("forearm_L", [1, 0, 0], 2, 90),
                 ("thigh_R", [1, 0, 0], 3, 50), ("shin_R", [1, 0, 0], 3, -80),
                 ("spine_002", [0, 0, 1], 4, 25), ("spine_003", [1, 0, 0], 4, -20),
                 ("tail", [0, 0, 1], 5, 50), ("tail_001", [1, 0, 0], 5, 40)]
        length = 6.0
    for b, axis, t0, deg in steps:
        add(b, axis, t0, deg)
    return {"name": name, "out": "ROM", "base": {}, "length": length, "rot": rot}


def _polyline_at_height(pts, z):
    """위에서 아래로 내려가는 점 목록에서 높이 z인 지점(선형 보간)."""
    for a, b in zip(pts, pts[1:]):
        if (a.z - z) * (b.z - z) <= 0 and abs(a.z - b.z) > 1e-6:
            t = (a.z - z) / (a.z - b.z)
            return a + (b - a) * t
    return pts[-1]


def leg_fix(name, chains, heights, leg_bones, backup=True, stiffness=0.2, voxel=256, mode="max", min_w=0.05):
    """자동 리깅이 다리 관절을 한 칸씩 위에 둔 경우(2026-12-15 늑대 앞다리: 손목이 다리 중간 30cm) 고친다.
    1) 관절을 같은 다리 선 위의 정상 높이(키 대비 비율)로 옮긴다(회전·자식 위치 유지, SkeletonModifier).
    2) 메시 전체 자동 가중치를 별도 프로필에 계산해, 원래 가장 큰 가중치가 다리 뼈였던 정점만 그 값으로 바꾼다.
    chains = [["upper_arm_L","forearm_L","hand_L","f_toe_L"], ...] (위→아래, 마지막은 고정)
    heights = {"upper_arm": 0.64, ...} 뼈 이름 앞부분 → 키 대비 높이 비율."""
    mesh_path = _mesh_path(name)
    mesh = unreal.load_asset(mesh_path)
    if backup and not EAL.does_asset_exist(mesh_path + "_Orig"):
        EAL.duplicate_asset(mesh_path, mesh_path + "_Orig")
    bb = mesh.get_bounds()
    H = bb.box_extent.z * 2
    zmin = bb.origin.z - bb.box_extent.z
    sm = unreal.SkeletonModifier()
    sm.set_skeletal_mesh(mesh)
    moved = {}
    for chain in chains:
        pts = [sm.get_bone_transform(b, True).translation for b in chain]
        targets = {}
        for b in chain[:-1]:
            key = next((k for k in heights if b.startswith(k)), None)
            if key is not None:
                targets[b] = _polyline_at_height(pts, zmin + heights[key] * H)
        for b in chain[:-1]:          # 위에서부터: 부모 전역 변환이 바뀐 뒤 지역 값을 계산
            if b not in targets:
                continue
            par = str(sm.get_parent_name(b))
            pg = sm.get_bone_transform(par, True)
            loc = sm.get_bone_transform(b, False)
            new_local_t = pg.inverse_transform_location(targets[b])
            ok = sm.set_bone_transform(b, unreal.Transform(new_local_t, loc.rotation.rotator(), loc.scale3d), False)
            g = sm.get_bone_transform(b, True).translation
            moved[b] = {"ok": ok, "to": [round(g.x, 1), round(g.y, 1), round(g.z, 1)]}
    if moved and not sm.commit_skeleton_to_skeletal_mesh():
        raise RuntimeError("뼈 위치 반영 실패")
    # 가중치: DynamicMesh로 꺼내 자동 가중치(프로필 Auto)를 계산하고 다리 정점만 바꾼다
    GA, GB = unreal.GeometryScript_AssetUtils, unreal.GeometryScript_BoneWeights
    dm = unreal.DynamicMesh()
    dm, oc = GA.copy_mesh_from_skeletal_mesh(mesh, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(),
                                              unreal.GeometryScriptMeshReadLOD())
    opt = unreal.GeometryScriptSmoothBoneWeightsOptions()
    opt.set_editor_property("stiffness", stiffness)
    opt.set_editor_property("voxel_resolution", voxel)
    auto = unreal.GeometryScriptBoneWeightProfile()
    auto.set_editor_property("profile_name", "Auto")
    dm = GB.compute_smooth_bone_weights(dm, mesh.skeleton, opt, auto)
    bones_info = GB.get_all_bones_info(dm)
    bone_names = [str(i.name) for i in (bones_info[1] if isinstance(bones_info, tuple) else bones_info)]
    leg_idx = {bone_names.index(b) for b in leg_bones if b in bone_names}
    changed = 0
    nverts = unreal.GeometryScript_MeshQueries.get_vertex_count(dm)
    for v in range(nverts):
        if mode == "any":
            _, ws, ok = GB.get_vertex_bone_weights(dm, v)
            if not ok or not any(w.bone_index in leg_idx and w.weight > min_w for w in ws):
                continue
        else:
            _, bw, ok = GB.get_largest_vertex_bone_weight(dm, v)
            if not ok or bw.bone_index not in leg_idx:
                continue
        _, aw, ok2 = GB.get_vertex_bone_weights(dm, v, auto)
        if ok2 and len(aw):
            GB.set_vertex_bone_weights(dm, v, aw)
            changed += 1
    dm, oc2 = GA.copy_mesh_to_skeletal_mesh(dm, mesh, unreal.GeometryScriptCopyMeshToAssetOptions(),
                                             unreal.GeometryScriptMeshWriteLOD())
    EAL.save_loaded_asset(mesh, False)
    return {"moved": moved, "verts": nverts, "reweighted": changed, "outcome": str(oc2)}


SHOW_PREFIX = "MN_View_"


def weapon_socket(name, bone, grip, socket="WeaponSocket"):
    """mn_grip 결과(grip)를 몬스터 메시의 소켓으로 굳힌다(GP1 수비병 양손검, D-344) — 게임은 이 소켓에 무기 메시를 붙인다.
    VARCO 뼈대는 뼈 배율이 100이라 소켓 지역 위치·배율을 컴포넌트 공간 뼈 배율로 나눠 넣는다
    (붙인 무기는 상대 배율 1 = 소켓 배율 × 액터 배율 → 키 비율 크기)."""
    mesh = unreal.load_asset(_mesh_path(name))
    a, c = _pose_mesh(_mesh_path(name), "", 0.0)
    try:
        bs = c.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_COMPONENT).scale3d.x or 1.0
    finally:
        EAS().destroy_actor(a)
    smes = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    made = False
    if mesh.find_socket(socket) is None:
        # socket_name은 Python에서 읽기 전용 — kit_sockets.apply와 같은 우회(기본 이름으로 넣고 rename_socket)
        so = unreal.new_object(unreal.SkeletalMeshSocket, outer=mesh)
        so.set_socket_parent(mesh, bone)
        mesh.modify()
        mesh.add_socket(so, False)
        if not smes.rename_socket(mesh, str(so.socket_name), socket):
            raise RuntimeError(f"소켓 이름 바꾸기 실패: {so.socket_name} → {socket}")
        made = True
    so = mesh.find_socket(socket)
    if str(so.bone_name).lower() != bone.lower():
        so.set_socket_parent(mesh, bone)
    k = 1.0 / bs
    so.set_socket_local_transform(unreal.Transform(
        location=unreal.Vector(grip["loc"][0] * k, grip["loc"][1] * k, grip["loc"][2] * k),
        rotation=unreal.Quat(*grip["rot"]).rotator(),
        scale=unreal.Vector(grip["scale"] * k, grip["scale"] * k, grip["scale"] * k)))
    EAL.save_loaded_asset(mesh, False)
    return {"socket": socket, "made": made, "bone": bone, "bone_scale": round(bs, 3)}


def _attach_weapon(c, wp, scale, label):
    """정적 무기 메시를 뼈에 붙인다. wp = {"mesh", "bone", "grip": mn_grip 결과} 또는 {"mesh", "socket"}. scale = 액터 배율."""
    loc0 = c.get_owner().get_actor_location()
    wa = EAS().spawn_actor_from_class(unreal.StaticMeshActor, loc0)
    wa.set_actor_label(label)
    w = wa.static_mesh_component
    w.set_mobility(unreal.ComponentMobility.MOVABLE)
    w.set_static_mesh(unreal.load_asset(wp["mesh"]))
    w.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if wp.get("socket"):
        # 게임과 같은 방식(mn_weapon_socket으로 굳힌 소켓에 상대 변환 없이 붙임) — 확인용
        w.attach_to_component(c, wp["socket"], unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.SNAP_TO_TARGET,
                              unreal.AttachmentRule.SNAP_TO_TARGET, False)
        return wa
    w.attach_to_component(c, wp["bone"], unreal.AttachmentRule.SNAP_TO_TARGET,
                          unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.KEEP_WORLD, False)
    w.set_absolute(False, False, True)   # VARCO 뼈대 배율 100을 물려받지 않게
    g = wp["grip"]
    ws = g["scale"] * scale
    # 상대 위치는 뼈의 월드 배율(VARCO 뼈대는 100 × 액터 배율)이 곱해지므로 나눠 넣고, 무기 크기는 키 비율
    bs = c.get_socket_transform(wp["bone"], unreal.RelativeTransformSpace.RTS_WORLD).scale3d.x or 1.0
    k = scale / bs
    w.set_relative_transform(unreal.Transform(unreal.Vector(g["loc"][0] * k, g["loc"][1] * k, g["loc"][2] * k),
                                              unreal.Quat(*g["rot"]).rotator(), unreal.Vector(1, 1, 1)), False, False)
    w.set_world_scale3d(unreal.Vector(ws, ws, ws))
    return wa


def showcase(rows, origin=(0.0, 3000.0, 0.0), spacing=220.0, row_gap=320.0, scale=1.5, label=True):
    """TestLevel에 몬스터별 한 줄, 동작마다 한 마리씩 세워 반복 재생한다(에디터 뷰포트에서 바로 보임 — 실시간 켜기 필요).
    rows = [{"name": "Wolf", "yaw": 0, "anims": ["Idle", ...]}, ...]. 이름표(TextRender)를 머리 위에 단다.
    줄마다 "scale"(게임 크기 — MonsterTable.Scale)을 주면 그 줄만 그 크기, "t"(초)를 주면 그 자세로 멈춤, label=False면 이름표 없음(촬영용).
    origin을 맵 좌표로 주면 그 맵(사냥터·던전 조명)에 세운다(GP9). 레벨은 저장하지 않는다(정리는 mn_showcase_clear)."""
    from jm_kit import preview
    preview.clear(SHOW_PREFIX)
    ox, oy, oz = origin
    placed = []
    for r, row in enumerate(rows):
        name = row["name"]
        rs = float(row.get("scale", scale))
        mesh = unreal.load_asset(_mesh_path(name))
        h = mesh.get_bounds().box_extent.z * 2 * rs
        x = ox - r * row_gap
        n = len(row["anims"])
        for i, key in enumerate(row["anims"]):
            y = oy + ((n - 1) / 2.0 - i) * spacing
            a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(x, y, oz), unreal.Rotator(0, 0, row.get("yaw", 0)))
            a.set_actor_label(f"{SHOW_PREFIX}{name}_{key}")
            a.set_actor_scale3d(unreal.Vector(rs, rs, rs))
            c = a.skeletal_mesh_component
            c.set_skeletal_mesh_asset(mesh)
            c.set_update_animation_in_editor(True)
            c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            seq = unreal.load_asset(f"{_dir(name)}/Anims/AS_{name}_{key}")
            if seq is None:
                raise RuntimeError(f"동작 없음: {name} {key}")
            c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
            tt = row.get("t")
            if isinstance(tt, dict):
                tt = tt.get(key)
            if tt is not None:
                # 전후 비교 촬영용: 그 시각 자세로 멈춰 세움(GP9) — "t": 초 또는 {동작: 초}
                c.override_animation_data(seq, False, False, float(tt), 0.0)
                c.set_animation(seq)
                c.set_position(float(tt), False)
            else:
                c.override_animation_data(seq, True, True, 0.0, 1.0)
                c.set_animation(seq)
                c.play(True)
            wp = row.get("weapon")
            if wp:
                _attach_weapon(c, wp, rs, f"{SHOW_PREFIX}{name}_{key}_Weapon")
            placed.append(f"{name} {key} @({x:.0f},{y:.0f})")
            if not label:
                continue
            t = EAS().spawn_actor_from_class(unreal.TextRenderActor, unreal.Vector(x, y, oz + h + 25), unreal.Rotator(0, 0, 0))
            t.set_actor_label(f"{SHOW_PREFIX}{name}_{key}_Label")
            tc = t.text_render
            tc.set_text(unreal.Text(f"{name} {key}"))
            tc.set_editor_property("horizontal_alignment", unreal.HorizTextAligment.EHTA_CENTER)
            tc.set_editor_property("world_size", 22.0)
            tc.set_text_render_color(unreal.Color(255, 230, 80, 255))
    realtime = False
    try:
        # 꺼져 있으면 반복 재생 전시물이 T자세로 멈춰 보임(2026-12-16)
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_set_viewport_realtime(True)
        realtime = True
    except Exception:
        pass
    cam = (ox + 1000, oy, oz + 620)
    preview.look_at(cam, (ox - row_gap, oy, oz + 60))
    return {"placed": placed, "camera": cam, "realtime": realtime}


GALLERY_PREFIX = "Gallery_"   # TestLevel에 저장해 두는 전시(장비와 같은 접두)
GALLERY_CAST = GALLERY_PREFIX + "Cast_"
# 외형 열이 빈 몬스터(Rampage 계열)가 쓰는 ABP_Rampage의 이동 블렌드스페이스
RAMPAGE_LOCOMOTION = "/Game/ParagonRampage/Characters/Heroes/Rampage/Animations/Blendspaces/Locomotion_Quad"


def _idle_of(row):
    """표의 한 줄이 게임에서 서 있을 때 재생하는 동작. NPC는 IdleAnim, 몬스터는 이동 블렌드스페이스의 속도 0 샘플."""
    if row.get("IdleAnim"):
        return unreal.load_asset(row["IdleAnim"].split(".")[0])
    bs = unreal.load_asset((row.get("Locomotion") or RAMPAGE_LOCOMOTION).split(".")[0])
    samples = bs.get_editor_property("sample_data")
    best = min(samples, key=lambda q: q.get_editor_property("sample_value").length())
    return best.get_editor_property("animation")


def gallery_cast(rows_y=(-5000.0, -6300.0), gap=110.0, z=2.0):
    """TestLevel의 Gallery에 NpcTable·MonsterTable의 모든 외형을 게임 크기·Idle로 한 줄씩 세운다(있던 것은 지우고 다시).
    정면은 장비 전시와 같은 +Y이고, 레벨 저장은 부르는 쪽이 한다. 표에 줄을 더하면 이 함수를 다시 부르기만 하면 된다."""
    import csv
    from jm_kit import equip_layout, item_table, preview
    if not preview.UES.get_editor_world().get_path_name().startswith("/Game/Maps/TestLevel."):
        raise RuntimeError("TestLevel을 먼저 연다")
    preview.clear(GALLERY_CAST)
    placed = []
    for table, y in zip(("NpcTable", "MonsterTable"), rows_y):
        with open(os.path.join(item_table.CSV_DIR, table + ".csv"), encoding="utf-8-sig", newline="") as f:
            rows = list(csv.DictReader(f))
        meshes = [unreal.load_asset(r["Mesh"].split(".")[0]) for r in rows]
        scales = [float(r.get("Scale") or 1.0) for r in rows]
        halves = [max(60.0, m.get_bounds().box_extent.x * k) for m, k in zip(meshes, scales)]
        x = -(sum(halves) * 2 + gap * (len(rows) - 1)) / 2.0
        folder = "Gallery/" + ("Npc" if table == "NpcTable" else "Monster")
        for r, mesh, k, half in zip(rows, meshes, scales, halves):
            x += half
            short = mesh.get_name().replace("SK_", "").replace("Npc_", "").replace("Monster_", "")
            pre = f"{GALLERY_CAST}{table[:-5]}_{r['Name']}_{short}"
            a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(x, y, z), unreal.Rotator())
            a.set_actor_label(pre)
            a.set_actor_scale3d(unreal.Vector(k, k, k))
            a.set_folder_path(folder)
            c = a.skeletal_mesh_component
            c.set_skeletal_mesh_asset(mesh)
            c.set_collision_profile_name("NoCollision")
            c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            idle = _idle_of(r)
            if idle is None:
                raise RuntimeError(f"Idle 동작 없음: {r['Name']}")
            c.set_editor_property("animation_mode", unreal.AnimationMode.ANIMATION_SINGLE_NODE)
            d = unreal.SingleAnimationPlayData()
            d.set_editor_property("anim_to_play", idle)
            d.set_editor_property("saved_looping", True)
            d.set_editor_property("saved_playing", True)
            c.set_editor_property("animation_data", d)
            if r.get("WeaponMesh"):
                w = _attach_weapon(c, {"mesh": r["WeaponMesh"].split(".")[0], "socket": "WeaponSocket"}, k, pre + "_Weapon")
                w.static_mesh_component.set_collision_profile_name("NoCollision")
                w.set_folder_path(folder)
            top = (mesh.get_bounds().origin.z + mesh.get_bounds().box_extent.z) * k
            t = equip_layout._text(pre + "_Label", f"{r['Name']} {short.replace('_', ' ')}", (x, y, z + top + 35.0), 24)
            t.set_folder_path(folder)
            t.set_editor_property("is_editor_only_actor", True)
            t.text_render.set_editor_property("text_render_color", unreal.Color(0, 0, 0, 255))
            for icon in t.get_components_by_class(unreal.BillboardComponent):
                icon.set_visibility(False)
            placed.append({"id": r["Name"], "name": r["DisplayName"], "mesh": mesh.get_name(), "idle": idle.get_name(),
                           "x": round(x), "y": y, "half_width": round(half), "top": round(top)})
            x += half + gap
    return {"placed": placed, "play": gallery_play()}


def gallery_play():
    """TestLevel에 세워 둔 모든 캐릭터를 에디터 화면에서 움직이게 한다. 이 상태는 레벨에 저장되지 않으므로 레벨을 연 뒤마다 부른다(PIE·Simulate에서는 필요 없음)."""
    n = 0
    for a in EAS().get_all_level_actors():
        if isinstance(a, unreal.SkeletalMeshActor):
            c = a.skeletal_mesh_component
            c.set_update_animation_in_editor(True)
            if c.get_editor_property("animation_data").get_editor_property("anim_to_play"):
                n += 1
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_set_viewport_realtime(True)
    return n


def show_side_by_side(names, seq="Idle", origin=(0.0, 3000.0, 0.0), spacing=170.0, yaw=-90.0, lods=None, labels=None):
    """TestLevel에 여러 캐릭터를 옆으로 나란히(+Y 방향) 세워 같은 동작을 반복 재생하고, 에디터 뷰포트를 +X 정면에서 비춘다.
    사용자가 에디터에서 바로 보게 하려고 뷰포트 실시간을 켠다(꺼져 있으면 T자세로 멈춰 보임). yaw -90 = 카메라(+X)를 봄.
    정리는 mn_showcase_clear(같은 접두)."""
    from jm_kit import preview
    preview.clear(SHOW_PREFIX)
    ox, oy, oz = origin
    n = len(names)
    tallest = 0.0
    placed = []
    for i, name in enumerate(names):
        mesh = unreal.load_asset(_mesh_path(name))
        h = mesh.get_bounds().box_extent.z * 2
        tallest = max(tallest, h)
        y = oy + (i - (n - 1) / 2.0) * spacing
        a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(ox, y, oz), unreal.Rotator(0, 0, yaw))
        a.set_actor_label(f"{SHOW_PREFIX}{name}_{seq}_{i}")
        c = a.skeletal_mesh_component
        c.set_skeletal_mesh_asset(mesh)
        if lods:
            c.set_forced_lod(int(lods[i]) + 1)   # 0 = 자동, n = LOD n-1
        c.set_update_animation_in_editor(True)
        c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        anim = unreal.load_asset(f"{_dir(name)}/Anims/AS_{name}_{seq}")
        if anim is None:
            raise RuntimeError(f"동작 없음: {name} {seq}")
        c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
        c.override_animation_data(anim, True, True, 0.0, 1.0)
        c.set_animation(anim)
        c.play(True)
        t = EAS().spawn_actor_from_class(unreal.TextRenderActor, unreal.Vector(ox, y, oz + h + 20), unreal.Rotator(0, 0, 0))
        t.set_actor_label(f"{SHOW_PREFIX}{name}_{seq}_{i}_Label")
        tc = t.text_render
        tc.set_text(unreal.Text(labels[i] if labels else name))
        tc.set_editor_property("horizontal_alignment", unreal.HorizTextAligment.EHTA_CENTER)
        tc.set_editor_property("world_size", 18.0)
        tc.set_text_render_color(unreal.Color(255, 230, 80, 255))
        placed.append(f"{name} @({ox:.0f},{y:.0f}) 키 {h:.0f}cm")
    realtime = False
    try:
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_set_viewport_realtime(True)
        realtime = True
    except Exception:
        pass
    cam = (ox + max(380.0, n * spacing * 1.1), oy, oz + tallest * 0.6)
    preview.look_at(cam, (ox, oy, oz + tallest * 0.5))
    return {"placed": placed, "camera": cam, "realtime": realtime}


def foot_speed(name, seq, samples=60, stance_cm=3.0, bones=None):
    """제자리 이동 동작의 자연 속도: 땅에 닿은 발(가장 낮은 높이 근처)이 뒤로 미끄러지는 속도(cm/s, 크기 1·배율 1).
    게임 속도 v·크기 s에서 발이 미끄러지지 않는 재생 배율 = v / (속도 × s)."""
    mesh = unreal.load_asset(_mesh_path(name))
    if not seq.startswith("/"):
        seq = f"{_dir(name)}/Anims/AS_{name}_{seq}"
    length = unreal.load_asset(seq).get_play_length()
    a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
    try:
        c = a.skeletal_mesh_component
        c.set_skeletal_mesh_asset(mesh)
        c.set_update_animation_in_editor(True)
        names = [str(b) for b in c.get_all_socket_names()]
        # 네발짐승은 네 발끝으로 잰다. 뒷발목만 재면 앞발을 놓치고 발목이 덜 움직여 실제보다 느리게 나온다(2026-12-24 늑대 구보 283 → 529)
        paws = [b for b in names if b.lower().startswith(("f_toe", "toe_"))]
        bones = bones or (paws if any(b.lower().startswith("f_toe") for b in paws)
                          else [b for b in names if any(k in b.lower() for k in ("foot", "ankle"))])
        base = a.get_actor_location()
        track = {b: [] for b in bones}
        for i in range(samples + 1):
            t = length * i / samples
            unreal.AnimAssetBuilder.pose_component_at_time(c, seq, float(t))
            for b in bones:
                p = c.get_socket_location(b) - base
                track[b].append((t, p.x, p.y, p.z))
    finally:
        EAS().destroy_actor(a)
    out = {"length": round(length, 3), "feet": {}}
    for b, pts in track.items():
        zmin = min(p[3] for p in pts)
        # 디딤 판정 높이: 뒤꿈치→발끝으로 구르는 걷기는 발목이 디딤 중에도 올라가 3cm 안에 표본이 없음(2026-12-15 수비병 걷기)
        # — 표본이 한 바퀴의 1/6보다 적으면 문턱을 넓혀 다시 잰다
        for cut in (stance_cm, stance_cm * 2, stance_cm * 3.4):
            speeds = []
            for p0, p1 in zip(pts, pts[1:]):
                if p0[3] < zmin + cut and p1[3] < zmin + cut:
                    speeds.append(((p1[1] - p0[1]) ** 2 + (p1[2] - p0[2]) ** 2) ** 0.5 / (p1[0] - p0[0]))
            if len(speeds) >= samples // 6:
                break
        speeds.sort()
        xs = [p[1] for p in pts]
        ys = [p[2] for p in pts]
        out["feet"][b] = {"stance_samples": len(speeds), "stance_cm": round(cut, 1),
                          "swing_range_cm": round(max(max(xs) - min(xs), max(ys) - min(ys)), 1),
                          "lift_cm": round(max(p[3] for p in pts) - zmin, 1),
                          "median_cm_s": round(speeds[len(speeds) // 2], 1) if speeds else None}
    meds = [f["median_cm_s"] for f in out["feet"].values() if f["median_cm_s"]]
    out["natural_cm_s"] = round(sum(meds) / len(meds), 1) if meds else None   # 발별 중앙값의 평균 = 이 동작의 자연 속도
    return out


def find_loop(name, seq, sec_min, sec_max, swing_cm, top=8, fps=30):
    """사람형 이동 동작에서 한 바퀴가 잘 이어지는 구간을 찾는다. VARCO 이동은 길게 돌아다니므로 mn_crop에 넣을 구간을 고를 때 쓴다.
    몸 방향을 뺀 자세로 비교하고, 발이 앞뒤로 swing_cm보다 적게 움직이는 구간(서 있음)은 버린다.
    반환: [시작초, 끝초, 자세 차이(cm, 작을수록 좋음), 골반 방향(도, +Y = 90), 방향 흔들림(도), 발 움직임(cm)]"""
    seq = seq if seq.startswith("/") else f"{_dir(name)}/Anims/AS_{name}_{seq}"
    actor = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
    names = ("LeftUpLeg", "RightUpLeg", "Hips", "Head", "LeftHand", "RightHand", "LeftFoot", "RightFoot")
    frames, yaws = [], []
    try:
        c = actor.skeletal_mesh_component
        c.set_skeletal_mesh_asset(unreal.load_asset(_mesh_path(name)))
        c.set_update_animation_in_editor(True)
        count = int(unreal.load_asset(seq).get_play_length() * fps)
        for f in range(count + 1):
            unreal.AnimAssetBuilder.pose_component_at_time(c, seq, f / fps)
            at = {b: c.get_socket_location(b) for b in names}
            side = at["LeftUpLeg"] - at["RightUpLeg"]
            yaw = math.atan2(side.y, side.x) + math.pi / 2   # 왼쪽이 +X일 때 앞은 +Y
            co, si, o = math.cos(-yaw), math.sin(-yaw), at["Hips"]
            frames.append([((at[b].x - o.x) * co - (at[b].y - o.y) * si, (at[b].x - o.x) * si + (at[b].y - o.y) * co, at[b].z)
                           for b in names[3:]])
            yaws.append(math.degrees(yaw))
    finally:
        EAS().destroy_actor(actor)
    for i in range(1, len(yaws)):   # 360도 넘어가는 자리 잇기
        yaws[i] += 360.0 * round((yaws[i - 1] - yaws[i]) / 360.0)

    def gap(a, b):
        return sum(math.dist(p, q) for p, q in zip(a, b)) / len(a)
    found = []
    for i in range(1, count):
        for j in range(i + int(sec_min * fps), min(i + int(sec_max * fps), count - 1) + 1):
            swing = min(max(f[k][0] for f in frames[i:j]) - min(f[k][0] for f in frames[i:j]) for k in (3, 4))
            if swing < swing_cm:
                continue
            err = gap(frames[i], frames[j]) + 0.5 * abs(gap(frames[i - 1], frames[i + 1]) - gap(frames[j - 1], frames[j + 1]))
            part = yaws[i:j + 1]
            found.append([round(i / fps, 3), round(j / fps, 3), round(err, 1), round(sum(part) / len(part)) % 360,
                          round(max(part) - min(part)), round(swing, 1)])
    found.sort(key=lambda x: x[2] + 0.1 * x[4])
    picked = []
    for x in found:   # 거의 같은 구간은 하나만
        if all(abs(x[0] - y[0]) > 0.2 for y in picked):
            picked.append(x)
        if len(picked) == top:
            break
    return picked


def fit_locomotion(name, dry_run=True, add=None, remove=None):
    """이동 블렌드스페이스 BS_<name>_Locomotion의 샘플을 동작별 자연 속도(크기 1·재생 배율 1)에 다시 놓는다(GP1, D-346).
    재생 배율은 실행 중 UMonsterAnimInstance가 '실제 속도 ÷ 크기 ÷ 가장 빠른 샘플 속도'로 계산하므로 여기서는 모두 1로 둔다
    — 서버 MoveSpeed·MonsterTable.Scale이 바뀌어도 고칠 것이 없고, 동작 파일을 바꾸면 이 함수만 다시 돌린다.
    대기(동작 이름에 Idle)는 0, 같은 동작이 여러 번 있으면 하나만 남기고, 축 최대값 = 가장 빠른 샘플.
    add = 새로 넣을 동작 키 목록(예 ["Run"] → AS_<name>_Run, GP9 늑대 구보), remove = 뺄 동작 키 목록(빼고 나서 지울 때)."""
    path = f"{_dir(name)}/Anims/BS_{name}_Locomotion"
    bs = unreal.load_asset(path)
    if bs is None:
        raise RuntimeError(f"블렌드스페이스 없음: {path}")
    placed, seen, new = [], set(), []
    drop = {f"AS_{name}_{k}" for k in remove or []}
    anims = [s.get_editor_property("animation") for s in bs.get_editor_property("sample_data")]
    anims = [a for a in anims if a is None or a.get_name() not in drop]
    for key in add or []:
        a = unreal.load_asset(f"{_dir(name)}/Anims/AS_{name}_{key}")
        if a is None:
            raise RuntimeError(f"동작 없음: AS_{name}_{key}")
        anims.append(a)
    for anim in anims:
        if anim is None or anim.get_path_name() in seen:
            continue
        seen.add(anim.get_path_name())
        if "idle" in anim.get_name().lower():
            x = 0.0
        else:
            x = foot_speed(name, anim.get_path_name()).get("natural_cm_s")
            if not x:
                raise RuntimeError(f"자연 속도를 못 잼(땅에 닿은 발 없음): {anim.get_name()}")
            # 축 최대값(FBlendParameter.Max)은 float, 샘플 값은 double로 저장된다 — float로 맞춰 두지 않으면 가장 빠른 샘플이
            # 최대값보다 아주 조금 커져 "sample ... out of bounds" 로드 오류가 난다(2026-12-17 짐승인 75.1)
            x = struct.unpack("f", struct.pack("f", float(x)))[0]
        placed.append((x, anim))
    placed.sort(key=lambda p: p[0])
    for x, anim in placed:
        b = unreal.BlendSample()
        b.set_editor_property("animation", anim)
        b.set_editor_property("sample_value", unreal.Vector(float(x), 0.0, 0.0))
        b.set_editor_property("rate_scale", 1.0)
        new.append(b)
    top = max(p[0] for p in placed)
    out = {"path": path, "samples": [[a.get_name(), x] for x, a in placed], "axis_max": top, "saved": False}
    if dry_run:
        return out
    # 파이썬으로 샘플만 바꾸면 엔진이 실행용 구간(BlendSpaceData)을 다시 계산하지 않아, 샘플이 줄었을 때 몬스터가 움직이는 순간
    # 배열 밖을 읽고 꺼진다(2026-12-24 늑대). 다시 계산까지 하는 만들기 도구로 같은 자리에 새로 만든다(표는 이름으로만 가리킨다).
    axis = bs.get_editor_property("blend_parameters")[0].get_editor_property("display_name")
    skeleton = unreal.load_asset(_mesh_path(name)).get_editor_property("skeleton").get_path_name()
    paths = [a.get_path_name() for _x, a in placed]
    if not EAL.delete_asset(path):
        raise RuntimeError(f"블렌드스페이스를 지우지 못함: {path}")
    made = unreal.AnimAssetBuilder.create_blend_space1d(path, skeleton, axis, 0.0, float(top), paths, [float(x) for x, _a in placed], [])
    if made.startswith("ERROR"):
        raise RuntimeError(made)
    out["saved"] = True
    out["segments"] = blendspace_segments(path)
    return out


def blendspace_segments(path):
    """블렌드스페이스의 실행용 구간을 읽어 샘플과 맞는지 본다. ok가 False면 mn_fit_locomotion으로 다시 만든다."""
    import os
    import re
    bs = unreal.load_asset(path)
    task = unreal.AssetExportTask()
    task.set_editor_property("object", bs)
    task.set_editor_property("filename", os.path.join(unreal.Paths.project_saved_dir(), "bs_export.t3d"))
    task.set_editor_property("exporter", unreal.ObjectExporterT3D())
    task.set_editor_property("automated", True)
    task.set_editor_property("prompt", False)
    task.set_editor_property("replace_identical", True)
    unreal.Exporter.run_asset_export_task(task)
    with open(task.get_editor_property("filename"), "rb") as f:
        raw = f.read()
    text = raw.decode("utf-16" if raw[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8", "replace")
    line = next((x for x in text.splitlines() if x.strip().startswith("BlendSpaceData")), "")
    samples = [s.get_editor_property("sample_value").x for s in bs.get_editor_property("sample_data")]
    top = bs.get_editor_property("blend_parameters")[0].get_editor_property("max")
    # 구간 하나 = (앞 샘플, 뒤 샘플, 앞 위치, 뒤 위치). 위치는 0~1이고 0이면 글자로 나오지 않는다
    segments = []
    for block in re.findall(r"\((SampleIndices.*?)\)", line):
        v = dict(re.findall(r"(\w+\[\d\])=([-\d.]+)", block))
        segments.append([int(v.get("SampleIndices[0]", 0)), int(v.get("SampleIndices[1]", 0)),
                         float(v.get("Vertices[0]", 0.0)), float(v.get("Vertices[1]", 0.0))])
    ok = len(segments) == len(samples) - 1 and all(
        n < len(samples) and abs(samples[n] / top - at) < 0.01 for a, b, x, y in segments for n, at in ((a, x), (b, y)))
    return {"ok": ok, "samples": [round(x, 1) for x in samples], "segments": segments}


def EAS():
    return unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def run(step, args):
    if step == "mn_sheet":
        return sheet(args["name"], args["seq"], args["times"], args.get("yaw", 0.0), args.get("spacing"),
                     args.get("cam_dist"), args.get("label"), args.get("view"), args.get("look"), args.get("weapon"))
    if step in ("mn_rig", "mn_keys"):
        import importlib
        from jm_kit import anim_keys
        importlib.reload(anim_keys)
        return anim_keys.run(step, args)
    if step == "mn_rtg":
        return ensure_retarget(args["name"], bool(args.get("rebuild")))
    if step == "mn_retarget":
        return retarget_anims(args["name"], args["seqs"])
    if step == "mn_fix_scale":
        return [fix_child_translations(args["name"], s) for s in args["seqs"]]
    if step in ("mn_floor", "mn_limb_fix"):
        import importlib
        from jm_kit import limb_fix
        return importlib.reload(limb_fix).run(step, args)
    if step == "mn_bs_check":
        # 블렌드스페이스의 실행용 구간이 샘플과 맞는지: args.paths
        return {p.rsplit("/", 1)[1]: blendspace_segments(p) for p in args["paths"]}
    if step == "mn_axis_fix":
        # args: name, seqs, yaw — 다리를 옆으로 젓는 VARCO 네발짐승 동작의 회전축 바로잡기(axis_fix 참고)
        return [axis_fix(args["name"], x, float(args["yaw"])) for x in args["seqs"]]
    if step == "mn_root_fix":
        return root_fix(args["name"], args["seq"], args["bone"], args["delta_file"])
    if step == "mn_bones_at":
        # 뼈 위치(컴포넌트 기준 cm): seq가 비면 기준 자세(메시 쉰 자세). mesh = 다른 메시 경로(리타깃 원본 비교용)
        mesh = unreal.load_asset(args.get("mesh") or _mesh_path(args["name"]))
        a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
        try:
            c = a.skeletal_mesh_component
            c.set_skeletal_mesh_asset(mesh)
            c.set_update_animation_in_editor(True)
            seq = args.get("seq") or ""
            if seq and not seq.startswith("/"):
                seq = f"{_dir(args['name'])}/Anims/AS_{args['name']}_{seq}"
            unreal.AnimAssetBuilder.pose_component_at_time(c, seq, float(args.get("time", 0.0)))
            base = a.get_actor_location()
            out = {}
            for b in args["bones"]:
                p = c.get_socket_location(b) - base
                out[b] = [round(p.x, 1), round(p.y, 1), round(p.z, 1)]
            return out
        finally:
            EAS().destroy_actor(a)
    if step == "mn_foot_speed":
        # 제자리 이동 동작의 자연 속도(cm/s, 크기 1·배율 1) — foot_speed 참고
        return foot_speed(args["name"], args["seq"], int(args.get("samples", 60)), float(args.get("stance_cm", 3.0)), args.get("bones"))
    if step == "mn_fit_locomotion":
        # 이동 블렌드스페이스 샘플을 동작별 자연 속도에 다시 놓기(동작 파일을 바꾼 뒤 한 번) — fit_locomotion 참고. dry_run 기본 true
        return fit_locomotion(args["name"], bool(args.get("dry_run", True)), args.get("add"), args.get("remove"))
    if step == "mn_find_loop":
        # args: name, seq, min·max(한 바퀴 길이 초), swing(발이 앞뒤로 움직이는 최소 cm)
        return find_loop(args["name"], args["seq"], float(args["min"]), float(args["max"]), float(args["swing"]))
    if step == "mn_facing":
        # 폴더 안 모든 시퀀스의 몸 방향(도, +Y = 90)을 step초마다: [시각, 골반→머리, 발→발끝, 골반 좌우 수직]
        # VARCO 동작은 돌며 움직여 동작마다 방향이 달랐음(2026-12-15 짐승인) — 채택 전 점검용
        import math
        name = args["name"]
        mesh = unreal.load_asset(_mesh_path(name))
        a = EAS().spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, -3000, 0))
        dt = float(args.get("step", 0.25))
        def ang(v):
            return int(round(math.degrees(math.atan2(v.y, v.x))))
        try:
            c = a.skeletal_mesh_component
            c.set_skeletal_mesh_asset(mesh)
            c.set_update_animation_in_editor(True)
            names = {str(c.get_bone_name(i)).lower(): str(c.get_bone_name(i)) for i in range(c.get_num_bones())}
            def bone(*cands):
                for k in cands:
                    if k in names:
                        return names[k]
                return None
            hips = bone(*[x.lower() for x in [args.get("hips", "")] if x], "hips", "pelvis", "root")   # 늑대: spine·spine_006
            head = bone(*[x.lower() for x in [args.get("head", "")] if x], "head")
            feet = [(bone("leftfoot"), bone("lefttoebase")), (bone("rightfoot"), bone("righttoebase"))]
            lu, ru = bone("leftupleg"), bone("rightupleg")
            out = {"bones": {"hips": hips, "head": head, "feet": feet}}
            for p in EAL.list_assets(f"{_dir(name)}/Anims", False, False):
                seq = unreal.load_asset(p)
                if not isinstance(seq, unreal.AnimSequence):
                    continue
                length = seq.get_play_length()
                rows, t = [], 0.0
                while t <= length + 1e-4:
                    unreal.AnimAssetBuilder.pose_component_at_time(c, p.split(".")[0], t)
                    row = [round(t, 2)]
                    if head and hips:
                        row.append(ang(c.get_socket_location(head) - c.get_socket_location(hips)))
                    if all(f and g for f, g in feet):
                        v = unreal.Vector(0, 0, 0)
                        for f, g in feet:
                            v = v + (c.get_socket_location(g) - c.get_socket_location(f))
                        row.append(ang(v))
                    if lu and ru:   # 골반 방향: 왼→오른 허벅지에 수직(발끝 쪽으로)
                        v = c.get_socket_location(ru) - c.get_socket_location(lu)
                        h = ang(unreal.Vector(-v.y, v.x, 0))
                        if len(row) > 2 and abs((h - row[-1] + 180) % 360 - 180) > 90:
                            h = ang(unreal.Vector(v.y, -v.x, 0))
                        row.append(h)
                    rows.append(row)
                    t += dt
                out[p.split(".")[0].rsplit("/", 1)[1]] = {"len": round(length, 2), "t_head_toe": rows}
            return out
        finally:
            EAS().destroy_actor(a)
    if step == "mn_rtg_dump":
        # 리타기터 오퍼레이션과 설정(진단): 매니퀸 사망의 몸 높이가 수비병에 옮겨지지 않음(2026-12-15)
        rtg = unreal.load_asset(f"{_dir(args['name'])}/RTG_Mannequin_{args['name']}")
        rc = unreal.IKRetargeterController.get_controller(rtg)
        out = []
        for i in range(rc.get_num_retarget_ops()):
            row = {"name": str(rc.get_op_name(i)), "on": rc.get_retarget_op_enabled(i)}
            try:
                ctl = rc.get_op_controller(i)
                row["ctl"] = type(ctl).__name__ if ctl else None
                if ctl:
                    row["methods"] = [m for m in dir(ctl) if not m.startswith("_")][:60]
                    for getter in ("get_settings", "get_op_settings"):
                        if hasattr(ctl, getter):
                            s = getattr(ctl, getter)()
                            row["settings_type"] = type(s).__name__
                            st = {}
                            for k in dir(s):
                                if k.startswith("_"):
                                    continue
                                try:
                                    v = s.get_editor_property(k)
                                except Exception:
                                    continue
                                if not callable(v):
                                    st[k] = str(v)
                            row["settings"] = st
                            row.pop("methods", None)
                    if "pelvis" in row["name"].lower() and hasattr(ctl, "get_target_pelvis_bone"):
                        row["pelvis"] = [str(ctl.get_source_pelvis_bone()), str(ctl.get_target_pelvis_bone())]
            except Exception as e:
                row["err"] = str(e)
            out.append(row)
        return out
    if step == "mn_track":
        # 시퀀스의 뼈 지역 변환(키 값)과 재타깃 원본 설정 확인
        a = unreal.load_asset(args["path"])
        lib = unreal.AnimationLibrary
        out = {"retarget_source_asset": str(a.get_retarget_source_asset())}
        try:
            out["retarget_source"] = str(a.get_editor_property("retarget_source"))
        except Exception as e:
            out["retarget_source"] = f"? {e}"
        for b in args["bones"]:
            x = lib.get_bone_pose_for_frame(a, b, int(args.get("frame", 0)), False)
            out[b] = {"t": [round(x.translation.x, 2), round(x.translation.y, 2), round(x.translation.z, 2)],
                      "s": round(x.scale3d.x, 3)}
        sk = a.get_skeleton()
        out["skeleton"] = sk.get_path_name()
        return out
    if step == "mn_float":
        # args: name, items = [{"seq", "lift", "still", "bob_cm", "tilt_deg"}] — mn_crop으로 자른 동작에 한 번만
        return [float_pose(args["name"], it["seq"], it["lift"], it.get("still", 1.0), float(it.get("bob_cm", 0)), float(it.get("tilt_deg", 0)))
                for it in args["items"]]
    if step == "mn_turn":
        # args: name, items = [{"seq", "base"(사본 경로), "turns"}]
        return [turn(args["name"], it["seq"], it["base"], it["turns"]) for it in args["items"]]
    if step == "mn_rot_fix":
        # args: name, seqs, bone, axis, deg — 시퀀스마다 한 번만
        return [rot_fix(args["name"], q, args["bone"], args["axis"], args["deg"]) for q in args["seqs"]]
    if step == "mn_weapon_socket":
        # args: name, bone, grip(mn_grip 결과), socket(기본 WeaponSocket)
        return weapon_socket(args["name"], args["bone"], args["grip"], args.get("socket", "WeaponSocket"))
    if step == "mn_grip":
        return grip(args["name"], args["seq"], args["manny_seq"], args.get("t", 0.0), args["hand"], manny_mesh=args.get("manny_mesh"),
                    yaw=args.get("yaw", 0.0), manny_height=args.get("manny_height"))
    if step == "mn_rig_check":
        return rig_check(args["name"], args["kind"], args.get("tol_cm", 2.0))
    if step == "mn_rom":
        # 관절 가동 시험 동작을 만들고 0.5초 간격(굽힌 순간) 시트를 찍는다. args: name, kind, fingers, template
        import importlib
        from jm_kit import anim_keys
        importlib.reload(anim_keys)
        spec = rom_spec(args["name"], args["kind"], args.get("fingers", True))
        actor, c = anim_keys._posed_component(args["name"], {})
        try:
            bones = set(anim_keys._bones(c))
        finally:
            EAS().destroy_actor(actor)
        spec["rot"] = {b: v for b, v in spec["rot"].items() if b in bones}
        if args.get("template"):
            spec["template"] = args["template"]
        r = anim_keys.build(spec)
        r["bones_used"] = sorted(spec["rot"])
        return r
    if step == "mn_api":
        # 엔진 Python API 이름 찾기(읽기 전용): args.keys = ["Skin", "Skeleton"...], args.cls = 클래스 이름이면 그 멤버
        if args.get("cls") and args.get("doc"):
            c = getattr(unreal, args["cls"])
            return {m: (getattr(c, m).__doc__ or "")[:1500] for m in args["doc"]}
        if args.get("cls"):
            return [m for m in dir(getattr(unreal, args["cls"])) if not m.startswith("_")]
        ks = [k.lower() for k in args["keys"]]
        return sorted(n for n in dir(unreal) if any(k in n.lower() for k in ks))
    if step == "mn_lod_settings":
        # 간소화 설정 에셋(SkeletalMeshLODSettings) 만들기 — 값은 ObjectTools.set_properties로 채운다
        d, n = args["dir"], args["asset"]
        p = f"{d}/{n}"
        if EAL.does_asset_exist(p):
            return {"asset": p, "new": False}
        f = unreal.DataAssetFactory()
        f.set_editor_property("data_asset_class", unreal.SkeletalMeshLODSettings)
        a = unreal.AssetToolsHelpers.get_asset_tools().create_asset(n, d, unreal.SkeletalMeshLODSettings, f)
        EAL.save_asset(p)
        return {"asset": a.get_path_name(), "new": True}
    if step == "mn_lod_regen":
        # 메시에 간소화 설정을 걸고 LOD를 다시 만든다: args.mesh, args.settings(경로), args.count
        m = unreal.load_asset(args["mesh"])
        ss = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
        if args.get("strip"):
            n = ss.get_lod_count(m)
            if n > 1:
                ss.remove_lods(m, list(range(1, n)))
            return {"lods": ss.get_lod_count(m)}
        if args.get("settings"):
            m.set_editor_property("lod_settings", unreal.load_asset(args["settings"]))
        ok = ss.regenerate_lod(m, args.get("count", 0), True, bool(args.get("base", False)))
        EAL.save_asset(args["mesh"])
        if args.get("settings"):
            EAL.save_asset(args["settings"])
        return {"ok": ok, "lods": ss.get_lod_count(m),
                "verts": [ss.get_num_verts(m, i) for i in range(ss.get_lod_count(m))]}
    if step == "mn_lod_probe":
        # 배치한 캐릭터가 실제로 그리는 LOD(읽기 전용)
        out = {}
        for a in EAS().get_all_level_actors():
            if a.get_actor_label().startswith(SHOW_PREFIX) and isinstance(a, unreal.SkeletalMeshActor):
                c = a.skeletal_mesh_component
                out[a.get_actor_label()] = {"forced": c.get_forced_lod(), "predicted": c.get_predicted_lod_level()}
        return out
    if step == "mn_npc_save":
        # NPC 폴더의 바뀐 에셋 저장
        return {"saved": EAL.save_directory(NPC_ROOT, only_if_is_dirty=True, recursive=True)}
    if step == "mn_npc_delete_dir":
        # NPC 폴더 통째 지우기(시험·교체용, NPC_ROOT 아래만): args.name
        d = _dir(args["name"])
        if not d.startswith(NPC_ROOT + "/"):
            raise RuntimeError(f"NPC 폴더가 아님: {d}")
        return {"dir": d, "deleted": EAL.delete_directory(d) if EAL.does_directory_exist(d) else "없음"}
    if step == "mn_leg_fix":
        return leg_fix(args["name"], args["chains"], args["heights"], args["leg_bones"],
                       args.get("backup", True), args.get("stiffness", 0.2), args.get("voxel", 256),
                       args.get("mode", "max"), args.get("min_w", 0.05))
    if step == "mn_ref_trans":
        return [ref_translations(args["name"], q, args["bones"]) for q in args["seqs"]]
    if step == "mn_hier":
        return hierarchy(args["mesh"])
    if step == "mn_quad_rt":
        return quad_self_retarget(args["name"], args["keys"], args.get("src_mesh"))
    if step == "mn_showcase":
        return showcase(args["rows"], origin=tuple(args.get("origin", (0.0, 3000.0, 0.0))), spacing=args.get("spacing", 220.0),
                        row_gap=args.get("row_gap", 320.0), scale=args.get("scale", 1.5), label=args.get("label", True))
    if step == "mn_gallery_action":
        import importlib
        from jm_kit import gallery_loop
        return importlib.reload(gallery_loop).run(step, args)
    if step == "mn_gallery":
        return gallery_cast(tuple(args.get("rows_y", (-5000.0, -6300.0))), args.get("gap", 110.0))
    if step == "mn_gallery_play":
        return gallery_play()
    if step == "mn_showcase_clear":
        from jm_kit import preview
        preview.clear(SHOW_PREFIX)
        return "ok"
    if step == "mn_delete":
        # 시험용 시퀀스 지우기: args.seqs = ["AxisTest", ...] (이 몬스터의 Anims 폴더 안만). 몽타주는 이름 전체("AM_Wolf_Attack")로 준다
        out = {}
        for q in args["seqs"]:
            p = f"{_dir(args['name'])}/Anims/" + (q if q.startswith("AM_") else f"AS_{args['name']}_{q}")
            out[q] = EAL.delete_asset(p) if EAL.does_asset_exist(p) else "없음"
        return out
    if step == "mn_crop":
        # args: name, items = [{"src": "XBIdle", "out": "CBIdle", "segments": [[3.23, 4.77, 1.54]], "hold": 0}, ...]
        # 선택: "yaw": 도 또는 [[결과초, 도], ...], "floor_z": cm, "drop_root_xy": Root 이동 JSON 경로, "loop_blend": 초, "center": [x, y], "fps": 30
        return [crop(args["name"], it["src"], it["out"], it["segments"], it.get("hold", 0.0), int(it.get("fps", 30)),
                     yaw=it.get("yaw", 0.0), floor_z=it.get("floor_z"), drop_root_xy=it.get("drop_root_xy"),
                     loop_xy=it.get("loop_xy", False), loop_blend=float(it.get("loop_blend", 0.0)), center=it.get("center"))
                for it in args["items"]]
    if step == "mn_anim_cleanup":
        # args: name, delete = ["X*", "Idle", ...], renames = {"NIdle": "Idle", ...}, dry_run(기본 true)
        return anim_cleanup(args["name"], args["delete"], args["renames"], dry_run=args.get("dry_run", True))
    if step == "mn_finalize":
        return finalize(args["drop_dirs"], args["renames"], dry_run=args.get("dry_run", True))
    if step == "mn_probe":
        a = unreal.load_asset(args["path"])
        names = [n for n in dir(a) if any(k in n.lower() for k in args.get("keys", ["control", "model", "track", "key"]))]
        out = {"type": type(a).__name__, "attrs": names}
        if args.get("controller"):
            c = a.get_editor_property("controller") if "controller" in names else None
            out["controller"] = type(c).__name__ if c else None
            if c:
                out["controller_attrs"] = [n for n in dir(c) if not n.startswith("_")]
        return out
    if step == "mn_clear":
        from jm_kit import preview
        preview.clear(SHEET_PREFIX)
        return "ok"
    if step == "mn_npc_show":
        return show_side_by_side(args["names"], args.get("seq", "Idle"), lods=args.get("lods"), labels=args.get("labels"))
    if step == "mn_basecolor":
        return set_base_color(args["name"], args.get("png"), args.get("tex"), args.get("param", "BaseColor"))
    if step == "mn_pbr":
        return [use_pbr(n) for n in args["names"]]
    if step == "mn_import":
        name = args["name"]
        out = {"mesh": import_mesh(name, args["mesh"], args.get("scale", 1.0)) if args.get("mesh") else None, "anims": {}}
        for key, fbx in (args.get("anims") or {}).items():
            out["anims"][key] = import_anim(name, key, fbx, args.get("scale", 1.0))
        return out
    if step == "mn_info":
        return info(args["name"])
    raise ValueError(f"모르는 단계: {step}")
