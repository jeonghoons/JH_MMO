"""캐릭터 통짜 메시에 단단한 부착물(검·장부·등불 등)을 합쳐 스켈레탈 메시 하나로 만든다.

부착물은 런타임에 붙이지 않는다. 정적 메시를 뼈 하나에 가중치 100%로 묶어 몸 메시에 합치므로 휘지 않고, 게임 코드는 메시 하나만 안다.
world_step(name="", step="at_*", args) 으로 부른다(에디터 재시작 불필요).
  at_atlas {"material": "/Game/.../MI_Npc_X_Attach", "base_color": png, "normal": png, "orm": png} → 부착물 공용 머티리얼
  at_shot {"mesh", "seq", "t", "yaw", "look": [x, y, z], "dist", "label", "items": [...]} → 그 자세로 찍은 PNG. items를 주면 합치기 전 자리를 미리 본다
  at_merge {"body": 몸 메시, "out": 합친 메시, "material": 부착물 머티리얼, "items": [{"mesh", "bone", "grip", "cell"}], "render_lod": 0}
items의 grip은 mn_grip·mn_showcase의 weapon과 같은 형식({"loc", "rot"(쿼터니언 xyzw), "scale"}) — 미리보기에서 맞춘 값을 그대로 쓴다.
cell = [u0, v0, 크기]: 공용 텍스처 한 장(Tools/Varco/attach_atlas.py)에서 그 부착물이 차지하는 칸.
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


def _reference_bones(mesh_path, names):
    """기준 자세에서 뼈의 컴포넌트 공간 (위치, 회전). VARCO 뼈의 배율 100은 쓰지 않는다."""
    from jm_kit import monster
    actor, comp = monster._pose_mesh(mesh_path, "", 0.0)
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


def _item_transform(bone, grip):
    """뼈 기준 부착 값을 기준 자세의 컴포넌트 공간 변환으로 바꾼다."""
    loc, rot = bone
    offset = rot.rotate_vector(unreal.Vector(*grip["loc"]))
    s = float(grip.get("scale", 1.0))
    return unreal.Transform(loc + offset, (rot * unreal.Quat(*grip["rot"])).rotator(), unreal.Vector(s, s, s))


def _load_item(item):
    from jm_kit import garment
    dm = garment._dm_static(item["mesh"])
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


def merge(body, out, items, material, render_lod=None):
    """body에 items를 합쳐 out(없으면 body를 복제해 만듦)에 쓴다. body는 바꾸지 않아 자리를 고쳐 다시 합칠 수 있다."""
    from jm_kit import garment
    garment._not_playing()
    if body == out:
        raise RuntimeError("body와 out이 같음 — 다시 합칠 때 부착물이 겹쳐 쌓인다")
    mats = [m.material_interface for m in unreal.load_asset(body).get_editor_property("materials")]
    if len(mats) != 1:
        raise RuntimeError(f"몸 재질은 1개여야 함: {len(mats)}개")
    dm = _read_body(body, render_lod)
    bone_index = {str(i.name): i.index for i in BW.get_all_bones_info(dm)[1]}
    refs = _reference_bones(body, {i["bone"] for i in items})
    report = {"body_tris": len(_triangle_ids(dm)), "items": []}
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


def shot(mesh, seq, t, yaw=0.0, look=(0.0, 0.0, 90.0), dist=300.0, height=0.1, label="AT_Shot", items=(), size=(720, 960)):
    """메시를 seq의 t초 자세로 TestLevel에 세워 한 장 찍고 치운다. look = 세운 자리 기준 보는 점(cm)."""
    from jm_kit import monster, preview
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    ox, oy, oz = monster.SHEET_ORIGIN
    actor, comp = monster._pose_mesh(mesh, "", 0.0)
    spawned = [actor]
    try:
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


def run(step, args):
    if step == "at_shot":
        return shot(**args)
    if step == "at_merge":
        return merge(args["body"], args["out"], args["items"], args.get("material"), args.get("render_lod"))
    if step == "at_atlas":
        return attach_material(args["material"], args["base_color"], args["normal"], args["orm"])
    raise ValueError(f"모르는 단계: {step}")
