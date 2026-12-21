# -*- coding: utf-8 -*-
"""사냥터 세 갈래 길(GP4, D-353) 길가 표식 도구 — WorldTools.world_step(name="continent01", step="ws_…")로 부른다.

ws_material : 바퀴 자국 마스크(SourceArt/Textures/GP4/T_WheelRut_Mask.png, Tools/Art/wheel_rut_mask.py가 만듦)를 가져와
              데칼 머티리얼 /Game/Maps/Continent01/Decals/M_WheelRut 를 (다시) 만든다. 색은 젖은 흙(Tint), 불투명도 = 마스크 R × Opacity.
ws_ruts     : 정의의 wayside.ruts(길 이름·시작/끝 거리·데칼 길이·폭)대로 길 선을 따라 데칼을 이어 놓는다(라벨 WS_Rut_*, 폴더 Wayside).
              다시 부르면 지우고 다시. {"clear": true}면 지우기만. 데칼은 충돌·내비메시와 무관하다(D-353 — 지형 격자 1m로는 두 줄이 뭉개져 데칼로 함).
ws_orm      : 소품 ORM 텍스처를 손본 PNG로 바꾼다(VARCO가 나무·가죽에 넣은 금속성 0.1~0.3 정리 — Tools/Art/npc_orm_fix.py 결과, 가죽 짐 상자).
"""
import math
import os

import unreal

DECAL_DIR = "/Game/Maps/Continent01/Decals"
TEX_NAME = "T_WheelRut_Mask"
MAT_NAME = "M_WheelRut"
LABEL = "WS_Rut_"


def _repo_root():
    proj = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.normpath(os.path.join(proj, "..", ".."))


def build_material(args):
    src = args.get("tex") or os.path.join(_repo_root(), "SourceArt", "Textures", "GP4", "T_WheelRut_Mask.png")
    if not os.path.exists(src):
        raise RuntimeError(f"마스크 없음: {src} — Tools/Art/wheel_rut_mask.py로 먼저 만든다")
    if not unreal.EditorAssetLibrary.does_directory_exist(DECAL_DIR):
        unreal.EditorAssetLibrary.make_directory(DECAL_DIR)
    t = unreal.AssetImportTask()
    t.filename = src
    t.destination_path = DECAL_DIR
    t.destination_name = TEX_NAME
    t.automated = True
    t.save = True
    t.replace_existing = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    tex = unreal.load_asset(f"{DECAL_DIR}/{TEX_NAME}")
    if tex is None:
        raise RuntimeError("텍스처 가져오기 실패")
    tex.set_editor_property("srgb", False)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
    unreal.EditorAssetLibrary.save_asset(f"{DECAL_DIR}/{TEX_NAME}")

    mel = unreal.MaterialEditingLibrary
    path = f"{DECAL_DIR}/{MAT_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.load_asset(path)
        for _ in range(8):   # 한 번에 절반만 지워진다(editor-mcp 스킬 "메시·머티리얼")
            mel.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(MAT_NAME, DECAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    samp = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -700, 100)
    samp.set_editor_property("texture", tex)
    samp.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -400, -200)
    tint.set_editor_property("parameter_name", "Tint")
    c = args.get("tint", [0.05, 0.036, 0.024])   # 젖은 흙 — 길 흙보다 어둡게
    tint.set_editor_property("default_value", unreal.LinearColor(c[0], c[1], c[2], 1.0))
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -400, -60)
    rough.set_editor_property("parameter_name", "Roughness")
    rough.set_editor_property("default_value", float(args.get("roughness", 0.75)))
    op = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -700, 300)
    op.set_editor_property("parameter_name", "Opacity")
    op.set_editor_property("default_value", float(args.get("opacity", 0.9)))
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 200)
    mel.connect_material_expressions(samp, "R", mul, "A")
    mel.connect_material_expressions(op, "", mul, "B")
    mel.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(path)
    return {"material": path, "texture": f"{DECAL_DIR}/{TEX_NAME}"}


def _clear():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    n = 0
    for a in eas.get_all_level_actors():
        if a.get_actor_label().startswith(LABEL):
            eas.destroy_actor(a)
            n += 1
    return n


def place_ruts(name, args):
    from jm_kit import world
    removed = _clear()
    if args.get("clear"):
        return {"removed": removed}
    d = world.load_def(name)
    cfg = dict(d.get("wayside", {}).get("ruts", {}))
    cfg.update(args)
    road = next(r for r in d["roads"] if r["name"] == cfg.get("road", "east"))
    pts = road["points"]
    seg_len = [math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(pts, pts[1:])]
    total = sum(seg_len)
    start = float(cfg.get("from_m", 4.0))
    end = min(total, float(cfg.get("to_m") or total))
    step = float(cfg.get("len_m", 8.0))
    half_w = float(cfg.get("width_m", 2.2)) * 50.0
    skip = set(int(i) for i in cfg.get("skip", []))   # 군데군데 끊긴 자국(데칼 번호)
    h = world.height_fn(d)
    mat = unreal.load_asset(f"{DECAL_DIR}/{MAT_NAME}")
    if mat is None:
        raise RuntimeError("M_WheelRut 없음 — ws_material 먼저")
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    def at(s):
        for (a, b), L in zip(zip(pts, pts[1:]), seg_len):
            if s <= L or L == seg_len[-1] and (a, b) == (pts[-2], pts[-1]):
                t = min(1.0, s / L)
                return a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
            s -= L
        return pts[-1][0], pts[-1][1]

    placed = 0
    i = 0
    s = start
    while s < end - 0.5:
        L = min(step, end - s)
        x0, y0 = at(s)
        x1, y1 = at(s + L)
        if i not in skip:
            cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
            yaw = math.degrees(math.atan2(y1 - y0, x1 - x0))
            zs = [h(x0, y0), h(cx, cy), h(x1, y1)]
            depth = max(60.0, (max(zs) - min(zs)) * 50.0 + 60.0)   # 반 두께(cm) — 비탈에서도 양 끝까지 닿게
            a = eas.spawn_actor_from_class(unreal.DecalActor, unreal.Vector(cx * 100.0, cy * 100.0, sum(zs) / 3 * 100.0),
                                           unreal.Rotator(roll=0.0, pitch=-90.0, yaw=yaw - 90.0 + (180.0 if i % 2 else 0.0)))   # 위치 인자 순서는 (roll, pitch, yaw)라 이름으로 준다
            a.set_actor_label(f"{LABEL}{i:02d}")
            a.set_folder_path("Wayside")
            comp = a.decal
            comp.set_decal_material(mat)
            # 데칼 상자 반쪽 크기: X = 투영 깊이, Y = 길 방향(텍스처 V — 자국이 이어지는 쪽), Z = 길 폭 방향(텍스처 U).
            # pitch -90이면 로컬 Y가 월드 yaw+90 쪽이라 yaw를 90 빼 Y를 길 방향에 맞춘다(2026-12-16 빨간 시험 색으로 확인)
            comp.set_editor_property("decal_size", unreal.Vector(depth, L * 50.0, half_w))
            comp.set_editor_property("fade_screen_size", 0.002)
            placed += 1
        s += L
        i += 1
    return {"removed": removed, "placed": placed, "road": road["name"], "from_m": start, "to_m": round(end, 1), "road_len_m": round(total, 1)}


def replace_orm(args):
    """소품 ORM 텍스처를 손본 PNG로 바꾼다(VARCO 금속성 정리 — Tools/Art/npc_orm_fix.py 결과). args = {"png", "asset"(예: /Game/.../T_X_ORM)}.
    선형·마스크 압축을 유지한다(prop_import가 만든 설정과 같음)."""
    asset = args["asset"]
    d, n = asset.rsplit("/", 1)
    t = unreal.AssetImportTask()
    t.filename = args["png"]
    t.destination_path = d
    t.destination_name = n
    t.automated = True
    t.save = True
    t.replace_existing = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    tex = unreal.load_asset(asset)
    tex.set_editor_property("srgb", False)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    unreal.EditorAssetLibrary.save_asset(asset)
    return {"asset": asset, "srgb": tex.get_editor_property("srgb")}


def run(name, step, args):
    if step == "ws_orm":
        return replace_orm(args)
    if step == "ws_material":
        return build_material(args)
    if step == "ws_ruts":
        return place_ruts(name, args)
    raise ValueError(f"모르는 ws 단계: {step}")
