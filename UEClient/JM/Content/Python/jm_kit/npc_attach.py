"""캐릭터 통짜 메시에 단단한 부착물(검·장부·등불 등)을 합쳐 스켈레탈 메시 하나로 만든다.

부착물은 런타임에 붙이지 않는다. 정적 메시를 뼈 하나에 가중치 100%로 묶어 몸 메시에 합치므로 휘지 않고, 게임 코드는 메시 하나만 안다.
world_step(name="", step="at_*", args) 으로 부른다(에디터 재시작 불필요).
  at_atlas {"material": "/Game/.../MI_Npc_X_Attach", "base_color": png, "normal": png, "orm": png} → 부착물 공용 머티리얼
  at_shot {"mesh", "seq", "t", "yaw", "look": [x, y, z], "dist", "label", "items": [...]} → 그 자세로 찍은 PNG. items를 주면 합치기 전 자리를 미리 본다
  at_place {"rows": [{"mesh", "seq", "t", "at": [x, y, z], "yaw", "scale"}]} → 지금 연 레벨에 세워 둔다(실제 조명 확인용, 빈 목록이면 치움)
  at_bones {"mesh", "bones": [이름], "seq", "t"} → 그 자세에서 뼈의 몸 좌표(cm). 쥐는 물건의 자리를 정할 때 쓴다
  at_merge {"body": 몸 메시, "out": 합친 메시, "material": 부착물 머티리얼, "items": [{"mesh", "bone", "grip", "cell"}], "render_lod": 0, "cut_below": cm}
    cut_below를 주면 몸에서 그 높이보다 낮은 삼각형을 지운다(떠 있는 캐릭터의 옷단 아래로 나온 신발)
  at_move {"mesh", "moves": [{"bone", "loc": [x, y, z], "rot": [pitch, yaw, roll], "pivot": [x, y, z]}]} → 합친 뒤에 그 뼈에 묶인 부착물만 옮긴다(파지 교정).
    값은 모두 뼈 기준(cm·도)이고 pivot(쥐는 점)을 중심으로 돌린다. 처음 부른 때의 사본(_Attach/base/)에서 다시 계산하므로 여러 번 불러도 쌓이지 않고, 양손에 든 것은 한 번에 함께 준다.
    moves가 비면 처음 상태로 되돌린다. 교정이 승인되면 사본을 지운다
  at_import {"fbx", "name", "length_cm"} → 부착물 원본 정적 메시를 /Game/Character/Npc/_Attach/<name>에 가져온다(합친 뒤에는 필요 없음).
    length_cm을 주면 긴 축 +Z·얇은 축 +X로 세우고 실제 길이로 맞춘다(VARCO의 막대 모양은 비스듬히 누워 나온다).
    slim = [배율, z 시작, z 끝]을 주면 세운 뒤 그 구간의 자루만 가늘게 한다(손이 감싸지 못할 만큼 굵게 나온 자루)
items의 자리는 grip 또는 place로 준다. place = {"loc": [x, y, z], "rot": [pitch, yaw, roll], "scale"}는 몸의 기준 자세(T자)에서 본 자리(cm·도)다.
  손에 쥐는 물건은 place에 "seq"·"t"를 더해 그 동작의 자세에서 본 자리로 준다.
items의 grip은 mn_grip·mn_showcase의 weapon과 같은 형식({"loc", "rot"(쿼터니언 xyzw), "scale"}) — 미리보기에서 맞춘 값을 그대로 쓴다.
cell = [u0, v0, 크기]: 공용 텍스처 한 장(Tools/Varco/attach_atlas.py)에서 그 부착물이 차지하는 칸.
tris를 주면 합칠 때 그 부착물을 그 삼각형 수까지 줄인다.
"""
import unreal

EAL = unreal.EditorAssetLibrary
A = unreal.GeometryScript_AssetUtils
BW = unreal.GeometryScript_BoneWeights
ED = unreal.GeometryScript_MeshEdits
L = unreal.GeometryScript_List
MAT = unreal.GeometryScript_Materials
Q = unreal.GeometryScript_MeshQueries
UV = unreal.GeometryScript_UVs


def _read_body(path, render_lod):
    """render_lod가 있으면 감면이 끝난 렌더 데이터의 그 LOD를, 없으면 원본 LOD0을 읽는다."""
    lod = unreal.GeometryScriptMeshReadLOD()
    if render_lod is not None:
        lod.set_editor_property("lod_type", unreal.GeometryScriptLODType.RENDER_DATA)
        lod.set_editor_property("lod_index", int(render_lod))
    dm, outcome = A.copy_mesh_from_skeletal_mesh(unreal.load_asset(path), unreal.DynamicMesh(),
                                                 unreal.GeometryScriptCopyMeshFromAssetOptions(), lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"몸 메시 읽기 실패: {path} (렌더 LOD {render_lod})")
    return dm


def _vertex_ids(dm):
    return set(L.convert_index_list_to_array(Q.get_all_vertex_i_ds(dm)[1]))


def _triangle_ids(dm):
    return set(L.convert_index_list_to_array(Q.get_all_triangle_i_ds(dm)[1]))


def _bones(mesh_path, names, seq="", t=0.0):
    """기준 자세(seq를 주면 그 동작의 t초 자세)에서 뼈의 컴포넌트 공간 (위치, 회전). VARCO 뼈의 배율 100은 쓰지 않는다."""
    from jm_kit import monster
    actor, comp = monster._pose_mesh(mesh_path, seq, t)
    try:
        out = {}
        for n in names:
            if comp.get_bone_index(n) < 0:
                raise RuntimeError(f"뼈 없음: {n} ({mesh_path})")
            t = comp.get_socket_transform(n, unreal.RelativeTransformSpace.RTS_COMPONENT)
            out[n] = (t.translation, t.rotation)
        return out
    finally:
        unreal.get_editor_subsystem(unreal.EditorActorSubsystem).destroy_actor(actor)


def _with_grips(body, items):
    """place(몸 좌표)로 준 자리를 뼈 기준 grip으로 바꾼 사본을 돌려준다."""
    out = []
    for item in items:
        item = dict(item)
        if "place" in item:
            place = item.pop("place")
            loc, rot = _bones(body, {item["bone"]}, place.get("seq", ""), float(place.get("t", 0.0)))[item["bone"]]
            pitch, yaw, roll = place.get("rot", (0.0, 0.0, 0.0))
            offset = rot.unrotate_vector(unreal.Vector(*place["loc"]) - loc)
            q = rot.inversed() * unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll).quaternion()
            item["grip"] = {"loc": [offset.x, offset.y, offset.z], "rot": [q.x, q.y, q.z, q.w], "scale": float(place.get("scale", 1.0))}
        out.append(item)
    return out


def _item_transform(bone, grip):
    """뼈 기준 부착 값을 기준 자세의 컴포넌트 공간 변환으로 바꾼다."""
    loc, rot = bone
    offset = rot.rotate_vector(unreal.Vector(*grip["loc"]))
    s = float(grip.get("scale", 1.0))
    return unreal.Transform(loc + offset, (rot * unreal.Quat(*grip["rot"])).rotator(), unreal.Vector(s, s, s))


def _load_item(item):
    from jm_kit import garment
    dm = garment._simplify(garment._dm_static(item["mesh"]), item.get("tris"))
    dm = MAT.clear_material_i_ds(dm, 1)
    u0, v0, size = item.get("cell") or (0.0, 0.0, 1.0)
    if (u0, v0, size) != (0.0, 0.0, 1.0):
        everything = unreal.GeometryScriptMeshSelection()
        dm = UV.scale_mesh_u_vs(dm, 0, unreal.Vector2D(size, size), unreal.Vector2D(0.0, 0.0), everything)
        dm = UV.translate_mesh_u_vs(dm, 0, unreal.Vector2D(u0, v0), everything)
    return dm


def _bind_rigid(dm, vertex_ids, bone_index):
    w = unreal.GeometryScriptBoneWeight()
    w.bone_index, w.weight = bone_index, 1.0
    for v in vertex_ids:
        r = BW.set_vertex_bone_weights(dm, v, [w])
        dm = r[0] if isinstance(r, tuple) else r
    return dm


def _check_rigid(dm, vertex_ids, bone_index):
    bad = 0
    for v in vertex_ids:
        ws = [w for w in BW.get_vertex_bone_weights(dm, v)[1] if w.weight > 1e-4]
        bad += len(ws) != 1 or ws[0].bone_index != bone_index
    return bad


def _cut_below(dm, z):
    """기준 자세에서 세 꼭짓점이 모두 높이 z(cm)보다 낮은 몸 삼각형을 지운다. 반환: 지운 수."""
    low = []
    for t in _triangle_ids(dm):
        corners = [v for v in Q.get_triangle_positions(dm, t) if isinstance(v, unreal.Vector)]
        if all(v.z < z for v in corners):
            low.append(t)
    ED.delete_triangles_from_mesh(dm, L.convert_array_to_index_list(low, unreal.GeometryScriptIndexType.TRIANGLE))
    return len(low)


def merge(body, out, items, material, render_lod=None, cut_below=None):
    """body에 items를 합쳐 out(없으면 body를 복제해 만듦)에 쓴다. body는 바꾸지 않아 자리를 고쳐 다시 합칠 수 있다."""
    from jm_kit import garment
    garment._not_playing()
    if body == out:
        raise RuntimeError("body와 out이 같음 — 다시 합칠 때 부착물이 겹쳐 쌓인다")
    mats = [m.material_interface for m in unreal.load_asset(body).get_editor_property("materials")]
    if len(mats) != 1:
        raise RuntimeError(f"몸 재질은 1개여야 함: {len(mats)}개")
    items = _with_grips(body, items)
    dm = _read_body(body, render_lod)
    cut = _cut_below(dm, float(cut_below)) if cut_below else 0
    bone_index = {str(i.name): i.index for i in BW.get_all_bones_info(dm)[1]}
    refs = _bones(body, {i["bone"] for i in items})
    report = {"body_tris": len(_triangle_ids(dm)), "cut_tris": cut, "items": []}
    for item in items:
        before_v, before_t = _vertex_ids(dm), len(_triangle_ids(dm))
        part = _load_item(item)
        dm = ED.append_mesh(dm, part, _item_transform(refs[item["bone"]], item["grip"]))
        added = _vertex_ids(dm) - before_v
        index = bone_index[item["bone"]]
        dm = _bind_rigid(dm, added, index)
        bad = _check_rigid(dm, added, index)
        if bad:
            raise RuntimeError(f"가중치 100%가 아닌 정점 {bad}개: {item['mesh']}")
        report["items"].append({"mesh": item["mesh"], "bone": item["bone"], "verts": len(added),
                                "tris": len(_triangle_ids(dm)) - before_t})
    _write(dm, body, out, mats + ([unreal.load_asset(material)] if items else []), report)
    return report


def _write(dm, body, out, mats, report):
    if any(m is None for m in mats):
        raise RuntimeError("머티리얼이 비어 있음")
    mesh = unreal.load_asset(out) if EAL.does_asset_exist(out) else EAL.duplicate_asset(body, out)
    opt = unreal.GeometryScriptCopyMeshToAssetOptions()
    opt.set_editor_property("replace_materials", True)
    opt.set_editor_property("new_materials", mats)
    opt.set_editor_property("new_material_slot_names", ["Body", "Attach"][:len(mats)])
    opt.set_editor_property("remap_bone_indices_to_match_asset", True)
    lod = unreal.GeometryScriptMeshWriteLOD()
    lod.lod_index = 0
    _dm, outcome = A.copy_mesh_to_skeletal_mesh(dm, mesh, opt, lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"메시 쓰기 실패: {out}")
    EAL.save_loaded_asset(mesh)
    report["out"] = out
    report["materials"] = [str(m.material_slot_name) for m in mesh.get_editor_property("materials")]


def move(mesh, moves):
    from jm_kit import garment
    garment._not_playing()
    base = f"/Game/Character/Npc/_Attach/base/{mesh.rsplit('/', 1)[1]}"
    if not EAL.does_asset_exist(base) and EAL.duplicate_asset(mesh, base) is None:
        raise RuntimeError(f"사본을 만들지 못함: {base}")
    mats = [m.material_interface for m in unreal.load_asset(base).get_editor_property("materials")]
    dm = _read_body(base, None)
    before = len(_triangle_ids(dm))
    index = {str(i.name): i.index for i in BW.get_all_bones_info(dm)[1]}
    owned = {m["bone"]: _attached_tris(dm, index[m["bone"]]) for m in moves}
    refs = _bones(base, set(owned)) if moves else {}
    report = {"moved_tris": {b: len(t) for b, t in owned.items()}, "tris": before}
    parts = []
    for m in moves:
        tris = owned[m["bone"]]
        if not tris:
            raise RuntimeError(f"{m['bone']}에 묶인 부착물이 없음")
        # 같은 메시를 한 번 더 읽어(번호가 같다) 부착물만 남긴 것을 옮겨 붙인다
        part = _read_body(base, None)
        _delete(part, _triangle_ids(part) - tris)
        if len(_triangle_ids(part)) != len(tris):
            raise RuntimeError(f"부착물 복사 수가 다름: {len(_triangle_ids(part))} / {len(tris)}")
        parts.append((m, part))
    if moves:
        _delete(dm, set().union(*owned.values()))
    for m, part in parts:
        kept = _vertex_ids(dm)
        dm = ED.append_mesh(dm, part, _pivot_move(refs[m["bone"]], m))
        added = _vertex_ids(dm) - kept
        dm = _bind_rigid(dm, added, index[m["bone"]])
        if _check_rigid(dm, added, index[m["bone"]]):
            raise RuntimeError(f"옮긴 뒤 가중치가 100%가 아님: {m['bone']}")
    if len(_triangle_ids(dm)) != before:
        raise RuntimeError("옮긴 뒤 삼각형 수가 다름")
    _write(dm, base, mesh, mats, report)
    return report


def _delete(dm, tris):
    ED.delete_triangles_from_mesh(dm, L.convert_array_to_index_list(list(tris), unreal.GeometryScriptIndexType.TRIANGLE))


def _attached_tris(dm, bone_index):
    """부착물 재질(1번)이면서 세 꼭짓점이 모두 이 뼈에 100% 묶인 삼각형."""
    owned = {}
    for v in _vertex_ids(dm):
        ws = [w for w in BW.get_vertex_bone_weights(dm, v)[1] if w.weight > 1e-4]
        owned[v] = len(ws) == 1 and ws[0].bone_index == bone_index
    out = set()
    for t in _triangle_ids(dm):
        mat = MAT.get_triangle_material_id(dm, t)
        if (mat[0] if isinstance(mat, tuple) else mat) != 1:
            continue
        c = Q.get_triangle_indices(dm, t)
        c = next(x for x in c if isinstance(x, unreal.IntVector)) if isinstance(c, tuple) else c
        if owned[c.x] and owned[c.y] and owned[c.z]:
            out.add(t)
    return out


def _pivot_move(ref, m):
    """뼈 기준 변화(pivot 둘레 회전 + 이동)를 기준 자세의 컴포넌트 공간 변환으로 바꾼다."""
    loc, rot = ref
    pitch, yaw, roll = m.get("rot", (0.0, 0.0, 0.0))
    dq = unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll).quaternion()
    p = unreal.Vector(*m.get("pivot", (0.0, 0.0, 0.0)))
    q = rot * dq * rot.inversed()
    shift = loc + rot.rotate_vector(p - dq.rotate_vector(p) + unreal.Vector(*m.get("loc", (0.0, 0.0, 0.0)))) - q.rotate_vector(loc)
    return unreal.Transform(shift, q.rotator(), unreal.Vector(1.0, 1.0, 1.0))


def _principal_axes(points):
    """점 무리의 (중심, 긴 축, 가장 얇은 축). 공분산 행렬의 고유벡터를 거듭제곱법으로 구한다."""
    n = float(len(points))
    c = [sum(p[i] for p in points) / n for i in range(3)]
    m = [[sum((p[i] - c[i]) * (p[j] - c[j]) for p in points) / n for j in range(3)] for i in range(3)]

    def top(mat):
        v = [0.62, 0.51, 0.59]
        for _ in range(200):
            v = [sum(mat[i][j] * v[j] for j in range(3)) for i in range(3)]
            size = sum(x * x for x in v) ** 0.5
            v = [x / size for x in v]
        return v, sum(v[i] * mat[i][j] * v[j] for i in range(3) for j in range(3))

    long_axis, value = top(m)
    rest = [[m[i][j] - value * long_axis[i] * long_axis[j] for j in range(3)] for i in range(3)]
    wide_axis, _ = top(rest)
    thin_axis = [long_axis[1] * wide_axis[2] - long_axis[2] * wide_axis[1],
                 long_axis[2] * wide_axis[0] - long_axis[0] * wide_axis[2],
                 long_axis[0] * wide_axis[1] - long_axis[1] * wide_axis[0]]
    return unreal.Vector(*c), unreal.Vector(*long_axis), unreal.Vector(*thin_axis)


def _slim_shaft(dm, factor, z_from, z_to, blend_cm=12.0):
    """z_from~z_to의 자루만 자루 가운데 축을 기준으로 가늘게 한다. 양 끝은 blend_cm에 걸쳐 원래 굵기로 이어진다."""
    ids = list(L.convert_index_list_to_array(Q.get_all_vertex_i_ds(dm)[1]))
    at = {}
    for v in ids:
        r = Q.get_vertex_position(dm, v)
        p = next(x for x in (r if isinstance(r, tuple) else (r,)) if isinstance(x, unreal.Vector))
        if z_from <= p.z <= z_to:
            at[v] = p
    # 양 끝에는 날이나 쇠붙이가 걸칠 수 있어 가운데 절반으로만 축을 구한다
    quarter = (z_to - z_from) / 4
    core = [p for p in at.values() if z_from + quarter <= p.z <= z_to - quarter]
    cx = (min(p.x for p in core) + max(p.x for p in core)) / 2
    cy = (min(p.y for p in core) + max(p.y for p in core)) / 2
    for v, p in at.items():
        amount = min(1.0, (p.z - z_from) / blend_cm, (z_to - p.z) / blend_cm)
        k = 1.0 + (factor - 1.0) * amount
        ED.set_vertex_position(dm, v, unreal.Vector(cx + (p.x - cx) * k, cy + (p.y - cy) * k, p.z))
    return dm


def _stand_up(mesh, length_cm, slim=None):
    """긴 축을 +Z, 가장 얇은 축을 +X로 세우고 길이를 length_cm에 맞춘 뒤 한가운데를 원점에 둔다."""
    from jm_kit import garment
    math, transforms = unreal.MathLibrary, unreal.GeometryScript_MeshTransforms
    dm = garment._dm_static(mesh)
    positions = L.convert_vector_list_to_array(Q.get_all_vertex_positions(dm, False)[1])
    _c, long_axis, thin_axis = _principal_axes([(p.x, p.y, p.z) for p in list(positions)[::5]])
    turn = math.invert_transform(unreal.Transform(rotation=math.make_rot_from_zx(long_axis, thin_axis)))
    dm = transforms.transform_mesh(dm, turn)
    box = Q.get_mesh_bounding_box(dm)
    size = length_cm / (box.max.z - box.min.z)
    mid = (box.min + box.max) * (-0.5 * size)
    dm = transforms.transform_mesh(dm, unreal.Transform(mid, unreal.Rotator(), unreal.Vector(size, size, size)))
    if slim:
        dm = _slim_shaft(dm, *slim)
    opt = unreal.GeometryScriptCopyMeshToAssetOptions()
    opt.set_editor_property("replace_materials", False)
    _dm, outcome = A.copy_mesh_to_static_mesh(dm, unreal.load_asset(mesh), opt, unreal.GeometryScriptMeshWriteLOD())
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"메시 쓰기 실패: {mesh}")
    EAL.save_asset(mesh, False)


def import_item(fbx, name, length_cm=None, slim=None):
    """부착물 FBX를 정적 메시로 가져와 크기를 알려 준다. length_cm을 주면 비스듬한 막대 모양 원본을 똑바로 세운다."""
    from jm_kit import garment
    garment._not_playing()
    if not name or "/" in name:
        raise RuntimeError(f"부착물 이름이 잘못됨: {name!r}")
    mesh = garment.import_fbx(fbx, f"/Game/Character/Npc/_Attach/{name}")
    if length_cm:
        _stand_up(mesh, float(length_cm), slim)
    b = unreal.load_asset(mesh).get_bounds()
    return {"mesh": mesh, "tris": unreal.load_asset(mesh).get_num_triangles(0),
            "origin": [round(v, 1) for v in (b.origin.x, b.origin.y, b.origin.z)],
            "size": [round(v * 2, 1) for v in (b.box_extent.x, b.box_extent.y, b.box_extent.z)]}


def attach_material(path, base_color, normal, orm):
    """부착물 공용 머티리얼(M_Equip_PBR 자식)을 만들고 묶음 텍스처 세 장을 꽂는다."""
    from jm_kit import garment, glove_paint
    folder, name = path.rsplit("/", 1)
    texs = {"BaseColor": glove_paint.import_texture(base_color, folder, linear_mask=False),
            "Normal": glove_paint.import_texture(normal, folder, linear_mask=False),
            "ORM": glove_paint.import_texture(orm, folder, linear_mask=True)}
    n = texs["Normal"]
    n.set_editor_property("srgb", False)
    n.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    n.set_editor_property("flip_green_channel", True)   # VARCO GLB·FBX 노멀은 OpenGL 방식
    EAL.save_loaded_asset(n)
    mi = unreal.load_asset(path) if EAL.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_parent(mi, unreal.load_asset(garment.ensure_pbr_master()))
    for param, tex in texs.items():
        mel.set_material_instance_texture_parameter_value(mi, param, tex)
    mel.update_material_instance(mi)
    EAL.save_loaded_asset(mi)
    return {"material": path, "textures": {k: t.get_path_name().split(".")[0] for k, t in texs.items()}}


def shot(mesh, seq, t, yaw=0.0, look=(0.0, 0.0, 90.0), dist=300.0, height=0.1, label="AT_Shot", items=(), size=(720, 960), lod=0, origin=None):
    """메시를 seq의 t초 자세로 지금 연 레벨(origin, 기본은 TestLevel의 빈자리)에 세워 한 장 찍고 치운다. look = 세운 자리 기준 보는 점(cm).
    lod를 고정하는 이유: 캡처는 LOD를 고르지 않고 에디터 화면 기준(멀면 낮은 LOD)을 그대로 쓴다."""
    from jm_kit import monster, preview
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    ox, oy, oz = origin or monster.SHEET_ORIGIN
    items = _with_grips(mesh, items)
    actor, comp = monster._pose_mesh(mesh, "", 0.0)
    spawned = [actor]
    try:
        comp.set_forced_lod(int(lod) + 1)
        comp.set_skeletal_mesh_asset(None)   # 고정한 LOD는 렌더 상태를 새로 만들 때 반영된다
        comp.set_skeletal_mesh_asset(unreal.load_asset(mesh))
        actor.set_actor_location_and_rotation(unreal.Vector(ox, oy, oz), unreal.Rotator(0, 0, yaw), False, True)
        r = unreal.AnimAssetBuilder.pose_component_at_time(comp, seq, float(t))
        if r.startswith("ERROR"):
            raise RuntimeError(r)
        for i, item in enumerate(items):
            spawned.append(monster._attach_weapon(comp, item, 1.0, f"{monster.SHEET_PREFIX}Attach_{i}"))
        at = (ox + look[0], oy + look[1], oz + look[2])
        return {"png": preview.shot(label, (at[0] + dist, at[1], at[2] + dist * height), at, fov=30.0, w=size[0], h=size[1])}
    finally:
        for a in reversed(spawned):
            eas.destroy_actor(a)


PLACE_PREFIX = "AT_Place_"


def place(rows):
    """자세를 잡은 메시를 지금 연 레벨에 세워 둔다. at_shot은 한 프레임만 그려 간접광이 빠지므로, 실제 조명은 이렇게 세우고 뷰포트로 본다.
    rows = [{"mesh", "seq", "t", "at": [x, y, z], "yaw", "scale"}]. 부르면 앞서 세운 것은 치운다. 레벨은 저장하지 않는다."""
    from jm_kit import monster, preview
    preview.clear(PLACE_PREFIX)
    for i, r in enumerate(rows):
        actor, comp = monster._pose_mesh(r["mesh"], r.get("seq", ""), float(r.get("t", 0.0)))
        actor.set_actor_label(f"{PLACE_PREFIX}{i}")
        actor.set_actor_scale3d(unreal.Vector(*[float(r.get("scale", 1.0))] * 3))
        comp.set_forced_lod(1)
        actor.set_actor_location_and_rotation(unreal.Vector(*r["at"]), unreal.Rotator(0, 0, float(r.get("yaw", 0.0))), False, True)
    return {"placed": len(rows)}


def run(step, args):
    if step == "at_place":
        return place(args["rows"])
    if step == "at_bones":
        found = _bones(args["mesh"], args["bones"], args.get("seq", ""), float(args.get("t", 0.0)))
        return {n: [round(v, 1) for v in (loc.x, loc.y, loc.z)] for n, (loc, _rot) in found.items()}
    if step == "at_shot":
        return shot(**args)
    if step == "at_merge":
        return merge(args["body"], args["out"], args["items"], args.get("material"), args.get("render_lod"), args.get("cut_below"))
    if step == "at_move":
        return move(args["mesh"], args["moves"])
    if step == "at_import":
        return import_item(args["fbx"], args["name"], args.get("length_cm"), args.get("slim"))
    if step == "at_atlas":
        return attach_material(args["material"], args["base_color"], args["normal"], args["orm"])
    raise ValueError(f"모르는 단계: {step}")
