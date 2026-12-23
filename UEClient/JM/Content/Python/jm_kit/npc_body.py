"""고폴리 캐릭터 메시(VARCO 15만 삼각형)를 게임용으로 줄이고, 줄이며 사라진 요철을 노멀맵에 굽는다.

VARCO는 삼각형 수를 크게 주면 노멀맵 없이 형상만 준다. 얼굴·손을 먼저 남기는 간소화 설정(LODS_Npc)으로 줄인 LOD에 원본 LOD0의 요철을 굽는다.
world_step(name="", step="nb_*", args) 으로 부른다(에디터 재시작 불필요).
  nb_weights {"name", "cell": 1.0, "passes": 3, "keep": []} → 원본의 갈라진 가중치를 고친다(감면 전에, 한 번만)
  nb_reduce {"name", "settings": "/Game/Character/Npc/LODS_Npc"} → LOD1(약 3만)을 만든다
  nb_bake_normal {"name", "render_lod": 1, "size": 2048} → 그 LOD의 UV에 노멀을 구워 폴더의 normal로 저장(이어서 mn_pbr)
  nb_game_lods {"mesh": 합친 메시, "settings": "/Game/Character/Npc/LODS_NpcGame"} → 게임에서 쓰는 LOD 3단계
  nb_finish {"name", "mesh": 합친 메시, "color_size": 4096, "anims": ["Idle"](남길 동작, 비우면 모두 남김)} → 고폴리 몸을 지우고 합친 메시에 최종 이름을 준다. 안 쓰는 텍스처를 지우고 BaseColor를 줄인다
  nb_region {"mesh", "render_lod", "min": [x, y, z], "max": [x, y, z]} → 그 상자 안의 삼각형 수
UV는 간소화해도 원본과 같은 배치라 BaseColor·ORM은 그대로 쓴다.
"""
import unreal

EAL = unreal.EditorAssetLibrary


HAND_PARTS = ("Hand", "Finger")


def _read_weights(dm):
    """정점별 (위치, {뼈 번호: 가중치})."""
    from jm_kit import npc_attach
    weights, query = unreal.GeometryScript_BoneWeights, unreal.GeometryScript_MeshQueries
    out = {}
    for v in npc_attach._vertex_ids(dm):
        r = query.get_vertex_position(dm, v)
        p = next(x for x in (r if isinstance(r, tuple) else (r,)) if isinstance(x, unreal.Vector))
        found = weights.get_vertex_bone_weights(dm, v)[1]
        out[v] = ((p.x, p.y, p.z), {w.bone_index: w.weight for w in found if w.weight > 1e-4})
    return out


def _add(into, weights, amount):
    for bone, w in weights.items():
        into[bone] = into.get(bone, 0.0) + w * amount


def _normalized(weights, limit=None):
    if limit:
        weights = dict(sorted(weights.items(), key=lambda kv: -kv[1])[:limit])
    total = sum(weights.values())
    return {b: w / total for b, w in weights.items()}


def _blur_cells(points, cell, passes):
    """점들의 가중치를 cell 크기 칸으로 모아 이웃 칸과 passes번 섞는다. 겹친 옷감과 갈라진 이음매가 같은 칸에 들어 함께 움직인다."""
    cells = {}
    for p, w in points:
        _add(cells.setdefault(tuple(int(c // cell) for c in p), {}), w, 1.0)
    cells = {k: _normalized(w) for k, w in cells.items()}
    around = [(x, y, z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1)]
    for _ in range(passes):
        mixed = {}
        for k in cells:
            total = {}
            for d in around:
                near = cells.get((k[0] + d[0], k[1] + d[1], k[2] + d[2]))
                if near:
                    _add(total, near, 1.0 / (1 + abs(d[0]) + abs(d[1]) + abs(d[2])))
            mixed[k] = _normalized(total)
        cells = mixed
    return cells


def _sample(cells, p, cell):
    """점 둘레 8칸을 거리로 섞어 읽는다. 위치만으로 정해지므로 맞닿은 정점은 늘 같은 값이 된다."""
    base = [c / cell - 0.5 for c in p]
    low = [int(c // 1) for c in base]
    total = {}
    for x in (0, 1):
        for y in (0, 1):
            for z in (0, 1):
                near = cells.get((low[0] + x, low[1] + y, low[2] + z))
                share = 1.0
                for i, side in enumerate((x, y, z)):
                    part = base[i] - low[i]
                    share *= part if side else 1.0 - part
                if near and share > 0:
                    _add(total, near, share)
    return _normalized(total, 8)


def fix_weights(name, cell, passes, keep):
    """VARCO 자동 리깅은 뒷머리를 목·등뼈에 묶거나 맞닿은 정점에 다른 가중치를 줘, 움직이면 머리가 갈라지고 옷에 틈이 난다.
    머리뼈보다 위는 머리뼈에만 묶고, 손을 뺀 나머지는 가까운 정점끼리 가중치를 섞는다. keep = 머리 위에 있어도 그대로 둘 뼈(긴 관·모자 장식)."""
    from jm_kit import garment, monster, npc_attach
    garment._not_playing()
    path = monster._mesh_path(name)
    dm = npc_attach._read_body(path, None)
    weights = unreal.GeometryScript_BoneWeights
    bones = {i.index: str(i.name) for i in weights.get_all_bones_info(dm)[1]}
    head = next(i for i, n in bones.items() if n == "Head")
    head_z = npc_attach._bones(path, {"Head"})["Head"][0].z
    hands = {i for i, n in bones.items() if any(part in n for part in HAND_PARTS)}
    arms = {i for i, n in bones.items() if "Arm" in n} | hands
    before = _read_weights(dm)
    was_split = 0
    fixed = {}
    for v, (p, w) in before.items():
        top = max(w, key=w.get)
        if p[2] > head_z and top not in arms and bones[top] not in keep:
            was_split += w.get(head, 0.0) < 0.99
            w = {head: 1.0}
        fixed[v] = (p, w)
    cells = _blur_cells(list(fixed.values()), cell, passes)
    for v, (p, w) in fixed.items():
        if max(w, key=w.get) not in hands:
            w = _sample(cells, p, cell)
        rows = []
        for bone, amount in w.items():
            row = unreal.GeometryScriptBoneWeight()
            row.bone_index, row.weight = bone, amount
            rows.append(row)
        weights.set_vertex_bone_weights(dm, v, rows)
    opt = unreal.GeometryScriptCopyMeshToAssetOptions()
    opt.set_editor_property("replace_materials", False)
    lod = unreal.GeometryScriptMeshWriteLOD()
    lod.lod_index = 0
    _dm, outcome = npc_attach.A.copy_mesh_to_skeletal_mesh(dm, unreal.load_asset(path), opt, lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"메시 쓰기 실패: {path}")
    EAL.save_asset(path, False)
    return {"verts": len(before), "head_z": round(head_z, 1), "head_split": was_split, "cells": len(cells)}


def reduce(name, settings):
    from jm_kit import monster
    return monster.run("mn_lod_regen", {"mesh": monster._mesh_path(name), "settings": settings, "count": 2})


def game_lods(mesh, settings):
    """합치기까지 끝난 게임용 메시에 LOD 3단계를 만든다. 감면용 설정(LODS_Npc)은 최소 LOD가 1이라, 복제해 온 값을 0으로 되돌려야 LOD0이 보인다."""
    from jm_kit import monster
    monster.run("mn_lod_regen", {"mesh": mesh, "strip": True})
    asset = unreal.load_asset(mesh)
    out = monster.run("mn_lod_regen", {"mesh": mesh, "settings": settings, "count": 3})
    zero = unreal.PerPlatformInt()
    zero.set_editor_property("default", 0)
    asset.set_editor_property("min_lod", zero)
    EAL.save_loaded_asset(asset)
    return out


def _with_tangents(dm):
    """UE가 메시를 만들 때 쓰는 MikkT 탄젠트로 맞춘다. 굽는 기준이 다르면 음영에 이음매가 보인다.
    탄젠트를 만들 수 없는 퇴화 삼각형이 하나라도 있으면 굽기가 거부되므로 굽는 사본에서만 뺀다. 반환: (메시, 뺀 수)"""
    from jm_kit import npc_attach
    opt = unreal.GeometryScriptTangentsOptions()
    opt.set_editor_property("type", unreal.GeometryScriptTangentTypes.STANDARD_MIKK_T)
    dm = unreal.GeometryScript_Normals.compute_tangents(dm, opt)
    query, edit = unreal.GeometryScript_MeshQueries, unreal.GeometryScript_MeshEdits
    bad = []
    for t in npc_attach._triangle_ids(dm):
        r = [x for x in query.get_triangle_normal_tangents(dm, t) if not isinstance(x, unreal.DynamicMesh)]
        ok, vectors = r[0], [getattr(tri, f"vector{i}") for tri in r[2:4] for i in range(3)]
        if not ok or any(v.length() < 1e-3 or v.is_nan() for v in vectors):
            bad.append(t)
    for t in bad:
        edit.delete_triangle_from_mesh(dm, t)
    return dm, len(bad)


def bake_normal(name, render_lod=1, size=2048):
    from jm_kit import garment, monster, npc_attach
    garment._not_playing()
    path = monster._mesh_path(name)
    source = npc_attach._read_body(path, 0)
    target, dropped = _with_tangents(npc_attach._read_body(path, render_lod))
    bake = unreal.GeometryScript_Bake
    opt = unreal.GeometryScriptBakeTextureOptions()
    opt.set_editor_property("resolution", getattr(unreal.GeometryScriptBakeResolution, f"RESOLUTION{size}"))
    opt.set_editor_property("samples_per_pixel", unreal.GeometryScriptBakeSamplesPerPixel.SAMPLE4)
    opt.set_editor_property("projection_distance", 1.5)
    opt.set_editor_property("projection_in_world_space", True)
    textures = bake.bake_texture(target, unreal.Transform(), unreal.GeometryScriptBakeTargetMeshOptions(),
                                 source, unreal.Transform(), unreal.GeometryScriptBakeSourceMeshOptions(),
                                 [bake.make_bake_type_tangent_normal()], opt)
    if not textures:
        raise RuntimeError(f"노멀 굽기 실패: {path}")
    out = f"{monster._dir(name)}/normal"
    create = unreal.GeometryScriptCreateNewTexture2DAssetOptions()
    create.set_editor_property("overwrite_if_exists", True)
    result = unreal.GeometryScript_NewAssetUtils.create_new_texture2d_asset(textures[0], out, create)
    tex = unreal.load_asset(out)
    if tex is None:
        raise RuntimeError(f"노멀 저장 실패: {out} ({result})")
    tex.set_editor_property("srgb", False)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    EAL.save_loaded_asset(tex)
    return {"normal": out, "source_tris": len(npc_attach._triangle_ids(source)), "target_tris": len(npc_attach._triangle_ids(target)),
            "degenerate": dropped}


def _delete_unused(path):
    """다른 에셋이 참조하지 않을 때만 지운다. 반환: 지웠으면 True."""
    if any(str(p) != path for p in EAL.find_package_referencers_for_asset(path, True)):
        return False
    return EAL.delete_asset(path)


def finish(name, mesh, color_size, keep_anims):
    from jm_kit import monster, tex
    folder, final = monster._dir(name), monster._mesh_path(name)
    if not EAL.does_asset_exist(mesh):
        raise RuntimeError(f"합친 메시가 없음: {mesh}")
    skeleton = unreal.load_asset(mesh).get_editor_property("skeleton").get_path_name()
    out = {"skeleton": skeleton, "deleted": []}
    if mesh != final:
        if EAL.does_asset_exist(final) and not EAL.delete_asset(final):
            raise RuntimeError(f"고폴리 몸을 지우지 못함: {final}")
        if not EAL.rename_asset(mesh, final):
            raise RuntimeError(f"이름을 바꾸지 못함: {mesh} → {final}")
        out["deleted"].append("고폴리 몸")
    paths = [a.split(".")[0] for a in EAL.list_assets(folder, recursive=False)]
    out["deleted"] += [p.rsplit("/", 1)[1] for p in paths
                       if isinstance(unreal.load_asset(p), unreal.Texture2D) and _delete_unused(p)]
    if keep_anims:
        for p in [a.split(".")[0] for a in EAL.list_assets(f"{folder}/Anims", recursive=False)]:
            if p.rsplit("/", 1)[1].split(f"AS_{name}_")[-1] not in keep_anims and _delete_unused(p):
                out["deleted"].append(p.rsplit("/", 1)[1])
    body = unreal.load_asset(f"{folder}/material_0")
    color = unreal.MaterialEditingLibrary.get_material_instance_texture_parameter_value(body, "BaseColor")
    out["color"] = tex.reduce([color.get_path_name().split(".")[0]], color_size, False)["mb_after"]
    EAL.save_directory(folder, only_if_is_dirty=True)
    out["assets"] = sorted(EAL.list_assets(folder, recursive=True))
    return out


def region_tris(mesh, render_lod, box_min, box_max):
    """기준 자세에서 상자 안에 든 삼각형 수. 감면 뒤 얼굴·손에 삼각형이 얼마나 남았는지 본다."""
    from jm_kit import npc_attach
    dm = npc_attach._read_body(mesh, render_lod)
    query = unreal.GeometryScript_MeshQueries
    ids = npc_attach._triangle_ids(dm)
    inside = 0
    for t in ids:
        r = query.get_triangle_positions(dm, t)
        c = [sum(getattr(v, a) for v in r if isinstance(v, unreal.Vector)) / 3.0 for a in "xyz"]
        inside += all(box_min[i] <= c[i] <= box_max[i] for i in range(3))
    return {"tris": len(ids), "inside": inside}


def run(step, args):
    if step == "nb_reduce":
        return reduce(args["name"], args.get("settings", "/Game/Character/Npc/LODS_Npc"))
    if step == "nb_weights":
        return fix_weights(args["name"], float(args.get("cell", 1.0)), int(args.get("passes", 3)), set(args.get("keep", ())))
    if step == "nb_bake_normal":
        return bake_normal(args["name"], int(args.get("render_lod", 1)), int(args.get("size", 2048)))
    if step == "nb_game_lods":
        return game_lods(args["mesh"], args.get("settings", "/Game/Character/Npc/LODS_NpcGame"))
    if step == "nb_finish":
        return finish(args["name"], args["mesh"], int(args.get("color_size", 4096)), set(args.get("anims", ())))
    if step == "nb_region":
        return region_tris(args["mesh"], int(args.get("render_lod", 0)), args["min"], args["max"])
    raise ValueError(f"모르는 단계: {step}")
