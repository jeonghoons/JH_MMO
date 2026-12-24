"""의상 맞춤·스키닝 (MC2.1 재작성).

원칙: **키트 기본 의상(틀)을 복제해 형상만 새 메시로 바꾼다.** 뼈대·바인드 포즈·물리 에셋은 틀에서 그대로 물려받으므로
Leader Pose에서 몸과 벌어질 수 없다(이전 도구는 새 스켈레탈 메시를 만들다 프로젝트 SK_Mannequin 바인드로 묶여 실패 — DECISIONS 2026-11-04).

순서
  1. 원본(정적 메시, 예: VARCO FBX 임포트)을 복사, (선택) 슬롯 예산까지 단순화
  2. 틀 상자에 맞춤: 크기 = ratio × 틀 크기, 중심 = 틀 중심 + rel_off × 틀 크기 (EditImage로 틀 실루엣을 유지했다면 ratio 1, rel_off 0)
  3. 몸 안쪽으로 얕게 들어간 정점을 몸 밖으로(관통 보정)
  4. 가중치: 틀 표면 tpl_max_cm 안의 정점 = 틀 가중치, 먼 정점 = 몸(리더) 가중치. 틀과 리더는 본 89개·순서가 같다(MC1.3)
  5. 슬롯 허용 본으로 정리(허용 안 된 본 → 허용된 조상 본)
  6. 틀 에셋을 out_path로 복제 → copy_mesh_to_skeletal_mesh로 LOD0 형상·가중치·머티리얼만 교체
  7. skeleton_check.check 통과 여부를 보고서에 넣는다

예)
  import importlib, jm_kit.garment as g; importlib.reload(g)
  src = g.import_fbx("C:/.../top.fbx", "/Game/Dev/MC/Source/top")
  g.build(src, "M", "top", "/Game/Dev/MC/Fit/SK_TestTop_M")
"""
import math

import unreal

from . import material_graph, profiles, skeleton_check

A = unreal.GeometryScript_AssetUtils
BW = unreal.GeometryScript_BoneWeights
T = unreal.GeometryScript_MeshTransforms
Q = unreal.GeometryScript_MeshQueries
L = unreal.GeometryScript_List
SP = unreal.GeometryScript_MeshSpatial
ED = unreal.GeometryScript_MeshEdits
SIM = unreal.GeometryScript_MeshSimplification
EAL = unreal.EditorAssetLibrary

# 슬롯 규칙: 허용 본 접두사, 삼각형 예산(Docs/Art/ArtConcept.md "슬롯별 기준"). 틀이 없는 슬롯(장갑)은 리더 기준(MC2.2 장갑에서 보완)
SLOT_RULES = {
    "top":    {"bones": ("pelvis", "spine", "clavicle", "neck", "upperarm", "lowerarm"), "tris": 6000},
    "bottom": {"bones": ("pelvis", "spine_01", "thigh", "calf"), "tris": 5000},
    "boots":  {"bones": ("calf", "foot", "ball"), "tris": 3000},
    "gloves": {"bones": ("lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky"), "tris": 2000},
}


# ---------------------------------------------------------------- 입출력
def flip_varco_normals(object_paths):
    """VARCO 노멀 맵은 OpenGL 방식(초록 = 위)이라 UE(DirectX 방식)에서는 초록 채널을 뒤집어야 한다.
    안 뒤집으면 요철이 반대로 보여 얼굴이 코를 따라 갈리고 저폴리 소품이 찌그러져 보인다(2026-12-19 PL4).
    object_paths 중 노멀 압축 텍스처만 뒤집는다. 반환: 뒤집은 경로 목록."""
    done = []
    for p in object_paths:
        t = unreal.load_asset(p.split(".")[0])
        if not isinstance(t, unreal.Texture2D):
            continue
        if t.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_NORMALMAP:
            continue
        if not t.get_editor_property("flip_green_channel"):
            t.set_editor_property("flip_green_channel", True)
            EAL.save_loaded_asset(t)
        done.append(p.split(".")[0])
    return done


def is_varco_normal(tex):
    """VARCO FBX에서 들어온 노멀인지: 가져온 원본이 <이름>.fbm/normal.png(FBX 안에 든 이미지)."""
    aid = tex.get_editor_property("asset_import_data")
    fs = aid.extract_filenames() if aid else []
    return bool(fs) and fs[0].replace("\\", "/").lower().endswith(".fbm/normal.png")


def varco_normals(root="/Game", apply=False):
    """root 아래 VARCO 출처 노멀 텍스처를 찾아(apply=True면) 초록 채널 뒤집기를 켠다.
    다른 팩(Paragon·_ThirdParty·CoreC·polyhaven DX)의 노멀은 이미 DirectX 방식이라 건드리지 않는다.
    반환: {found, flipped_now, already, paths(뒤집지 않은 것)}."""
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    flt = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "Texture2D")],
                          package_paths=[root], recursive_paths=True)
    found, todo = [], []
    for ad in ar.get_assets(flt):
        p = str(ad.package_name)
        t = unreal.load_asset(p)
        if t is None or t.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_NORMALMAP:
            continue
        if not is_varco_normal(t):
            continue
        found.append(p)
        if not t.get_editor_property("flip_green_channel"):
            todo.append(p)
    if apply:
        flip_varco_normals(todo)
    return {"found": len(found), "flipped_now": len(todo) if apply else 0,
            "already": len(found) - len(todo), "paths": todo}


def import_fbx(fbx_path, dest_dir, replace=True):
    """FBX를 정적 메시(+머티리얼·텍스처)로 가져온다. 반환: 정적 메시 경로. 경로가 길면 조용히 실패하므로 짧은 경로에서 가져올 것."""
    t = unreal.AssetImportTask()
    t.filename = fbx_path
    t.destination_path = dest_dir
    t.automated = True
    t.save = True
    t.replace_existing = replace
    o = unreal.FbxImportUI()
    o.import_mesh = True
    o.import_as_skeletal = False
    o.import_materials = True
    o.import_textures = True
    o.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    o.static_mesh_import_data.combine_meshes = True
    t.options = o
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    flip_varco_normals(t.imported_object_paths)   # VARCO FBX 노멀은 OpenGL 방식
    meshes = [p.split(".")[0] for p in t.imported_object_paths if isinstance(unreal.load_asset(p), unreal.StaticMesh)]
    if not meshes:
        raise RuntimeError(f"임포트 실패(경로 길이 확인): {fbx_path} → {list(t.imported_object_paths)}")
    return meshes[0]


def _not_playing():
    """Simulate/PIE 중에는 이름 변경·저장이 실패하고, 빌드 안 된 메시 복사로 에디터가 죽을 수 있다(MC2.2 크래시)."""
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None:
        raise RuntimeError("Simulate/PIE 중 — stop_simulate() 후 다음 호출에서 실행")


def _dm_static(path):
    st = unreal.load_asset(path)
    if st is None or st.get_num_triangles(0) <= 0:
        # 렌더 데이터가 없는 메시를 복사하면 CopyMeshFromStaticMesh가 어서트로 에디터를 종료시킨다
        raise RuntimeError(f"정적 메시가 비었거나 아직 빌드 전: {path}")
    dm = unreal.DynamicMesh()
    dm, _ = A.copy_mesh_from_static_mesh(unreal.load_asset(path), dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    return dm


def _dm_skel(path):
    return skeleton_check._dm(path)


def _tris(dm):
    dm, ids, _ = Q.get_all_triangle_i_ds(dm)
    return len(L.convert_index_list_to_array(ids))


def _bbox(dm):
    b = Q.get_mesh_bounding_box(dm)
    return [b.min.x, b.min.y, b.min.z], [b.max.x, b.max.y, b.max.z]


# ---------------------------------------------------------------- 맞춤
def template_path(body, slot):
    return profiles.body(body)["outfit"].get(slot)


def _place(dm, body, slot, ratio, rel_off, yaw):
    """원본을 틀 상자에 맞춘다(원본 상자 중심 → 원점 → 회전 → 축별 스케일 → 목표 중심)."""
    tlo, thi = _bbox(_dm_skel(template_path(body, slot)))
    tsize = [h - l for l, h in zip(tlo, thi)]
    tctr = [(h + l) / 2 for l, h in zip(tlo, thi)]
    if yaw:
        dm = T.transform_mesh(dm, unreal.Transform(rotation=unreal.Rotator(0, 0, yaw)))
    lo, hi = _bbox(dm)
    raw = [h - l for l, h in zip(lo, hi)]
    ctr = [(h + l) / 2 for l, h in zip(lo, hi)]
    scale = [ratio[i] * tsize[i] / raw[i] for i in range(3)]
    target = [tctr[i] + rel_off[i] * tsize[i] for i in range(3)]
    dm = T.translate_mesh(dm, unreal.Vector(-ctr[0], -ctr[1], -ctr[2]))
    dm = T.scale_mesh(dm, unreal.Vector(*scale), unreal.Vector(0, 0, 0))
    dm = T.translate_mesh(dm, unreal.Vector(*target))
    return dm, [round(s, 3) for s in scale], [round(c, 1) for c in target]


def _simplify(dm, target):
    if not target or _tris(dm) <= target:
        return dm
    return SIM.apply_simplify_to_triangle_count(dm, target, unreal.GeometryScriptSimplifyMeshOptions())


def _dist(a, b):
    return math.sqrt((a.x - b.x) ** 2 + (a.y - b.y) ** 2 + (a.z - b.z) ** 2)


def _push_out(dm, body_dm, bvh, max_depth, margin, clear_cm=0.0):
    """몸 안쪽 max_depth 이내 정점을 몸 표면 밖 margin까지. 반환: (dm, 옮긴 수)
    clear_cm > 0이면 몸 밖이지만 clear_cm보다 가까운 정점도 clear_cm까지 띄운다 — 삼각형이 큰 단단한 장비(판금 상의 6천)는
    정점이 몸 밖이어도 정점 사이로 몸(등 윗부분)이 튀어나와 피부가 보였다(MC2.3, 바인드 자세에서도)."""
    opt = unreal.GeometryScriptSpatialQueryOptions()
    dm, vids, _ = Q.get_all_vertex_i_ds(dm)
    moved = 0
    for v in L.convert_index_list_to_array(vids):
        p, _ = Q.get_vertex_position(dm, v)
        _m, inside, _o = SP.is_point_inside_mesh(body_dm, bvh, p, opt)
        if not inside and clear_cm <= 0:
            continue
        _m, hit, _o = SP.find_nearest_point_on_mesh(body_dm, bvh, p, opt)
        q = hit.position
        d = _dist(p, q)
        if d < 1e-4:
            continue
        if inside:
            if d > max_depth:
                continue
            k = (d + max(margin, clear_cm)) / d      # 몸 안 → 반대편(밖)으로 margin(또는 clear_cm)까지
        else:
            if d >= clear_cm:
                continue
            np_ =unreal.Vector(q.x + (p.x - q.x) * clear_cm / d, q.y + (p.y - q.y) * clear_cm / d, q.z + (p.z - q.z) * clear_cm / d)
            dm, _ok = ED.set_vertex_position(dm, v, np_, True)
            moved += 1
            continue
        dm, _ok = ED.set_vertex_position(dm, v, unreal.Vector(p.x + (q.x - p.x) * k, p.y + (q.y - p.y) * k, p.z + (q.z - p.z) * k), True)
        moved += 1
    return dm, moved


# ---------------------------------------------------------------- 팔·다리 중심 맞추기
# 정면 이미지 한 장으로 만든 3D는 팔·다리 통의 앞뒤 위치를 모른다 → 상자 맞춤만으로는 소매가 팔에서 수 cm 어긋난다
# (MC2.2 천 상의: 손목 단면 중심이 키트 의상보다 뒤 4.5·아래 4.7cm). 팔다리 축을 따라 단면 중심을 키트 의상에 맞춘다.
LIMBS = {
    "top": [("upperarm_l", "lowerarm_l", "hand_l"), ("upperarm_r", "lowerarm_r", "hand_r")],
    "bottom": [("thigh_l", "calf_l", "foot_l"), ("thigh_r", "calf_r", "foot_r")],
}
LIMB_BIN_CM = 2.0      # 단면 간격
LIMB_RADIUS_CM = 13.0  # 축에서 이 거리 안의 정점만 팔·다리 통으로 본다
LIMB_START = 0.5       # 첫 마디 길이의 이 비율부터 보정 측정(어깨·사타구니 쪽은 몸통 정점이 섞임)
LIMB_RAMP0 = 0.2       # 이 비율까지는 보정 0 → LIMB_START에서 100% (몸통과 이어지는 부분이 찢어지지 않게)
LIMB_TOL_CM = 1.0      # 끝 단면(손목·발목) 중심 차이 허용치


def _v(a):
    return (a.x, a.y, a.z)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _norm(a):
    n = math.sqrt(_dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n), n


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _chain(bones_pos, names):
    """마디 [(시작점, 방향, 길이, 누적 시작 t, u, v)] — u·v는 단면 평면 축."""
    segs, acc = [], 0.0
    pts = [_v(bones_pos[n]) for n in names]
    for a, b in zip(pts, pts[1:]):
        d, n = _norm(_sub(b, a))
        ref = (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)
        u, _ = _norm(_cross(d, ref))
        v = _cross(d, u)
        segs.append((a, d, n, acc, u, v))
        acc += n
    return segs, acc


def _on_chain(p, segs, total, extend=4.0):
    """점 p의 (t, 마디 번호, 단면 좌표 (pu, pv), 축 거리). 마지막 마디는 끝에서 extend cm까지 허용."""
    best = None
    for i, (a, d, n, t0, u, v) in enumerate(segs):
        w = _sub(p, a)
        s = _dot(w, d)
        hi = n + (extend if i == len(segs) - 1 else 0.0)
        if s < (0.0 if i else -extend) or s > hi:
            continue
        perp = (w[0] - s * d[0], w[1] - s * d[1], w[2] - s * d[2])
        r = math.sqrt(_dot(perp, perp))
        if best is None or r < best[3]:
            best = (t0 + s, i, (_dot(perp, u), _dot(perp, v)), r)
    return best


def _bin_centers(points, segs, total, first_len):
    """정점 목록 → {bin: (cu, cv)} (단면 5~95% 범위의 가운데 — 장식 쏠림에 덜 민감)."""
    bins = {}
    for p in points:
        h = _on_chain(p, segs, total)
        if not h or h[3] > LIMB_RADIUS_CM or h[0] < LIMB_START * first_len:
            continue
        bins.setdefault(int(h[0] // LIMB_BIN_CM), []).append(h[2])
    out = {}
    for k, uv in bins.items():
        if len(uv) < 6:
            continue
        us, vs = sorted(x[0] for x in uv), sorted(x[1] for x in uv)
        lo, hi = int(len(us) * 0.05), int(len(us) * 0.95) - 1
        out[k] = ((us[lo] + us[hi]) / 2, (vs[lo] + vs[hi]) / 2)
    return out


def _verts(dm):
    dm, vids, _ = Q.get_all_vertex_i_ds(dm)
    ids = list(L.convert_index_list_to_array(vids))
    return ids, [_v(Q.get_vertex_position(dm, v)[0]) for v in ids]


def _fit_lines(centers, segs):
    """마디별로 단면 중심 c(t) = a + b·t 직선 맞춤(최소제곱). 키트 의상은 저폴리라 단면 중심이 단면마다 2~4cm 튀므로
    단면별로 맞추면 그 잡음이 옮겨진다(MC2.2 측정) → 마디 전체의 추세만 맞춘다. 반환: [((au, bu), (av, bv)) | None]."""
    out = []
    for a, d, n, t0, u, v in segs:
        pts = [((k + 0.5) * LIMB_BIN_CM, c) for k, c in centers.items() if t0 <= (k + 0.5) * LIMB_BIN_CM < t0 + n]
        if len(pts) < 2:
            out.append(None)
            continue
        ts = [t for t, _ in pts]
        mt = sum(ts) / len(ts)
        var = sum((t - mt) ** 2 for t in ts) or 1.0
        line = []
        for axis in (0, 1):
            ys = [c[axis] for _, c in pts]
            my = sum(ys) / len(ys)
            b = sum((t - mt) * (y - my) for t, (y) in zip(ts, ys)) / var
            line.append((my - b * mt, b))
        out.append(tuple(line))
    return out


def _eval(lines, i, t):
    ln = lines[i] if i < len(lines) else None
    if ln is None:   # 이 마디에 측정이 없으면 이웃 마디 직선 사용
        ln = next((x for x in lines if x is not None), None)
        if ln is None:
            return (0.0, 0.0)
    return (ln[0][0] + ln[0][1] * t, ln[1][0] + ln[1][1] * t)


def end_offset(points, segs, total, ref_points=None, length=6.0):
    """끝(손목·발목) 앞 length cm 단면의 평균 중심. ref_points를 주면 두 중심의 차이(cm)."""
    def center(pts):
        acc = []
        for p in pts:
            h = _on_chain(p, segs, total, extend=1.0)
            if h and h[3] <= LIMB_RADIUS_CM and h[0] >= total - length:
                acc.append(h[2])
        if not acc:
            return None
        return (sum(a[0] for a in acc) / len(acc), sum(a[1] for a in acc) / len(acc))
    c = center(points)
    if ref_points is None or c is None:
        return c
    r = center(ref_points)
    return None if r is None else math.dist(c, r)


def _recenter_limbs(dm, body, slot):
    """팔·다리 통의 단면 중심을 키트 의상에 맞춘다. 반환: (dm, {팔다리: {"before_cm", "after_cm", "moved"}})."""
    chains = LIMBS.get(slot)
    if not chains:
        return dm, {}
    tpl_dm = _dm_skel(template_path(body, slot))
    tpl_dm, infos = BW.get_all_bones_info(tpl_dm)
    pos = {str(i.name): i.world_transform.translation for i in infos}
    _tids, tpts = _verts(tpl_dm)
    report = {}
    for names in chains:
        segs, total = _chain(pos, names)
        first_len = segs[0][2]
        t_c = _bin_centers(tpts, segs, total, first_len)
        ids, gpts = _verts(dm)
        g_c = _bin_centers(gpts, segs, total, first_len)
        before = end_offset(gpts, segs, total, tpts)
        t_l, g_l = _fit_lines(t_c, segs), _fit_lines(g_c, segs)
        if all(x is None for x in g_l):
            report[names[0]] = {"before_cm": before, "after_cm": before, "moved": 0}
            continue
        moved = 0
        for vid, p in zip(ids, gpts):
            h = _on_chain(p, segs, total)
            if not h or h[3] > LIMB_RADIUS_CM or h[0] < LIMB_RAMP0 * first_len:
                continue
            tc, gc = _eval(t_l, h[1], h[0]), _eval(g_l, h[1], h[0])
            cu, cv = tc[0] - gc[0], tc[1] - gc[1]
            w = min(1.0, (h[0] - LIMB_RAMP0 * first_len) / ((LIMB_START - LIMB_RAMP0) * first_len))
            u, v = segs[h[1]][4], segs[h[1]][5]
            delta = tuple(w * (cu * u[i] + cv * v[i]) for i in range(3))
            dm, _ok = ED.set_vertex_position(dm, vid, unreal.Vector(p[0] + delta[0], p[1] + delta[1], p[2] + delta[2]), True)
            moved += 1
        # 남은 끝 단면 차이(직선으로 못 잡은 굽은 부분)를 마지막 마디에 0 → 1로 퍼뜨려 없앤다
        ids, gpts = _verts(dm)
        gc_end, tc_end = end_offset(gpts, segs, total), end_offset(tpts, segs, total)
        if gc_end and tc_end:
            ru, rv = tc_end[0] - gc_end[0], tc_end[1] - gc_end[1]
            a, d, n, t0, u, v = segs[-1]
            for vid, p in zip(ids, gpts):
                h = _on_chain(p, segs, total)
                if not h or h[3] > LIMB_RADIUS_CM or h[1] != len(segs) - 1:
                    continue
                w = min(1.0, max(0.0, (h[0] - t0) / n))
                delta = tuple(w * (ru * u[i] + rv * v[i]) for i in range(3))
                dm, _ok = ED.set_vertex_position(dm, vid, unreal.Vector(p[0] + delta[0], p[1] + delta[1], p[2] + delta[2]), True)
        _ids2, gpts2 = _verts(dm)
        after = end_offset(gpts2, segs, total, tpts)
        report[names[0]] = {"before_cm": round(before, 1) if before is not None else None,
                            "after_cm": round(after, 1) if after is not None else None, "moved": moved}
    return dm, report


# ---------------------------------------------------------------- 가중치
def _transfer(src_dm, dst_dm):
    opt = unreal.GeometryScriptTransferBoneWeightsOptions()
    opt.transfer_method = unreal.TransferBoneWeightsMethod.CLOSEST_POINT_ON_SURFACE
    opt.output_target_mesh_bones = unreal.OutputTargetMeshBones.SOURCE_BONES
    return BW.transfer_bone_weights_from_mesh(src_dm, dst_dm, opt)


def _bone_names(dm):
    dm, infos = BW.get_all_bones_info(dm)
    return [str(i.name) for i in infos], infos


def _set_weights(dm, v, ws):
    r = BW.set_vertex_bone_weights(dm, v, ws)
    return r[0] if isinstance(r, tuple) else r


def _blend(dm_tpl_w, dm_body_w, tpl_dm, max_cm):
    """같은 정점 ID의 두 가중치 중 틀 표면 max_cm 안이면 틀, 아니면 몸. 반환: (dm_tpl_w, 틀 가중치 정점 수)."""
    tpl_dm, bvh = SP.build_bvh_for_mesh(tpl_dm)
    opt = unreal.GeometryScriptSpatialQueryOptions()
    dm_tpl_w, vids, _ = Q.get_all_vertex_i_ds(dm_tpl_w)
    near = 0
    for v in L.convert_index_list_to_array(vids):
        p, _ = Q.get_vertex_position(dm_tpl_w, v)
        _m, hit, _o = SP.find_nearest_point_on_mesh(tpl_dm, bvh, p, opt)
        if _dist(p, hit.position) <= max_cm:
            near += 1
            continue
        dm_body_w, ws, _ = BW.get_vertex_bone_weights(dm_body_w, v)
        dm_tpl_w = _set_weights(dm_tpl_w, v, ws)
    return dm_tpl_w, near


def _restrict(dm, allowed):
    """허용 접두사 밖의 본 가중치를 가장 가까운 허용 조상 본으로 옮긴다. 반환: (dm, 바꾼 정점 수)."""
    names, infos = _bone_names(dm)
    parent = {i.index: i.parent_index for i in infos}
    ok = {i.index for i in infos if str(i.name).lower().startswith(allowed)}

    def target(b):
        while b >= 0 and b not in ok:
            b = parent.get(b, -1)
        return b

    dm, vids, _ = Q.get_all_vertex_i_ds(dm)
    changed = 0
    for v in L.convert_index_list_to_array(vids):
        dm, ws, _ = BW.get_vertex_bone_weights(dm, v)
        if all(w.bone_index in ok for w in ws if w.weight > 0):
            continue
        acc = {}
        for w in ws:
            if w.weight <= 0:
                continue
            b = w.bone_index if w.bone_index in ok else target(w.bone_index)
            if b < 0:
                b = min(ok)   # 조상 중 허용 본이 없음(드묾) → 루트에 가까운 허용 본
            acc[b] = acc.get(b, 0.0) + w.weight
        tot = sum(acc.values()) or 1.0
        new = []
        for b, wt in acc.items():
            bw = unreal.GeometryScriptBoneWeight()
            bw.bone_index = b
            bw.weight = wt / tot
            new.append(bw)
        dm = _set_weights(dm, v, new)
        changed += 1
    return dm, changed


# ---------------------------------------------------------------- 머티리얼
def _two_sided(mat):
    """의상 안쪽 면이 검게 보이지 않게 양면으로(정적 메시가 가져온 머티리얼만)."""
    if isinstance(mat, unreal.Material) and not mat.get_editor_property("two_sided"):
        mat.set_editor_property("two_sided", True)
        unreal.MaterialEditingLibrary.recompile_material(mat)
        EAL.save_loaded_asset(mat)
        return True
    return False


# ---------------------------------------------------------------- 생성
def build(src_static, body, slot, out_path, ratio=(1.0, 1.0, 1.0), rel_off=(0.0, 0.0, 0.0), yaw=0.0,
          target_tris=None, push=(4.0, 0.3), tpl_max_cm=6.0, overwrite=False, clear_cm=0.0):
    """src_static(정적 메시)을 체형 body의 슬롯 틀에 맞춰 out_path에 스켈레탈 메시로 만든다. 반환: 보고서 dict.
    target_tris: None = 슬롯 예산, 0 = 단순화 안 함. clear_cm: 몸에서 최소 거리(0 = 관통 정점만 보정, _push_out 참고)."""
    _not_playing()
    rule = SLOT_RULES[slot]
    tpl = template_path(body, slot)
    if not tpl:
        raise RuntimeError(f"{body} {slot}: 키트 틀 없음 — 틀 없는 슬롯은 MC2.2에서 보완")
    leader = profiles.body(body)["leader"]
    if EAL.does_asset_exist(out_path) and not overwrite:
        raise RuntimeError(f"이미 있음(overwrite=True로 덮어쓰기): {out_path}")
    rep = {"body": body, "slot": slot, "out": out_path, "template": tpl}

    # 1·2 형상
    dm = _dm_static(src_static)
    rep["src_tris"] = _tris(dm)
    dm = _simplify(dm, rule["tris"] if target_tris is None else target_tris)
    dm, rep["scale"], rep["center"] = _place(dm, body, slot, ratio, rel_off, yaw)
    rep["tris"] = _tris(dm)
    # 2-1 팔·다리 통 중심을 키트 의상에 맞춤(끝 단면 차이 LIMB_TOL_CM 이하여야 limbs_ok)
    dm, rep["limbs"] = _recenter_limbs(dm, body, slot)
    rep["limbs_ok"] = all(r["after_cm"] is not None and r["after_cm"] <= LIMB_TOL_CM for r in rep["limbs"].values())

    # 3 관통 보정
    body_dm = _dm_skel(leader)
    if push:
        body_dm, bvh = SP.build_bvh_for_mesh(body_dm)
        dm, rep["pushed_verts"] = _push_out(dm, body_dm, bvh, push[0], push[1], clear_cm)

    # 4 가중치(틀·몸 본 목록이 같은지 먼저 확인)
    tpl_dm = _dm_skel(tpl)
    if _bone_names(tpl_dm)[0] != _bone_names(body_dm)[0]:
        raise RuntimeError("틀과 리더의 본 목록이 다름 — skeleton_check.self_test 확인")
    copy = ED.append_mesh(unreal.DynamicMesh(), dm, unreal.Transform())   # 정점 ID 같은 사본
    dm = _transfer(tpl_dm, dm)
    copy = _transfer(body_dm, copy)
    dm, rep["template_weight_verts"] = _blend(dm, copy, tpl_dm, tpl_max_cm)

    # 5 허용 본
    dm, rep["restricted_verts"] = _restrict(dm, rule["bones"])

    # 6 틀 복제 → 형상 교체
    if EAL.does_asset_exist(out_path):
        EAL.delete_asset(out_path)
    EAL.make_directory(out_path.rsplit("/", 1)[0])
    sk = EAL.duplicate_asset(tpl, out_path)
    if sk is None:
        raise RuntimeError(f"틀 복제 실패: {tpl} → {out_path}")
    st = unreal.load_asset(src_static)
    mats = [s.material_interface for s in st.static_materials]
    if any(m is None for m in mats):
        raise RuntimeError(f"원본 메시 머티리얼 슬롯이 비어 있음(assign_source_material 필요): {src_static}")
    names = [s.material_slot_name for s in st.static_materials]
    rep["two_sided"] = [m.get_name() for m in mats if _two_sided(m)]
    copt = unreal.GeometryScriptCopyMeshToAssetOptions()
    copt.set_editor_property("replace_materials", True)
    copt.set_editor_property("new_materials", mats)
    copt.set_editor_property("new_material_slot_names", names)
    copt.set_editor_property("remap_bone_indices_to_match_asset", True)
    lod = unreal.GeometryScriptMeshWriteLOD()
    lod.lod_index = 0
    _dm_out, outcome = A.copy_mesh_to_skeletal_mesh(dm, sk, copt, lod)   # 반환은 (원본 DynamicMesh, 결과)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"형상 교체 실패: {out_path}")
    EAL.save_loaded_asset(sk)

    # 7 뼈대 검사
    chk = skeleton_check.check(out_path, body, slot)
    rep["skeleton_ok"], rep["skeleton_errors"] = chk["ok"], chk["errors"]
    rep["physics_asset"] = sk.physics_asset.get_name() if sk.physics_asset else None
    return rep


# ---------------------------------------------------------------- 틀 없는 슬롯 (장갑) — 몸 메시를 복제 바탕으로
GLOVE_CUFF_CM = 6.0   # 장갑 맞춤 상자에 넣는 손목 위 팔 길이


def _region_box(body, region, side, cuff_cm=0.0):
    """키트 몸에서 영역(손 등) + 같은 쪽 팔의 끝 cuff_cm 구간 정점의 상자."""
    from . import body_mask
    chains = {f"arm_{s}": v for s, v in body_mask.ARM.items()}
    dm, vdata = body_mask._vertex_data(profiles.body(body)["leader"], chains)
    dm, ids, _ = Q.get_all_vertex_i_ds(dm)
    pts = []
    for v in L.convert_index_list_to_array(ids):
        reg, dist = vdata[v]
        p = Q.get_vertex_position(dm, v)[0]
        if (p.x < 0) != (side == "r"):
            continue
        if reg == region or (cuff_cm and reg == "arm" and dist <= cuff_cm):
            pts.append((p.x, p.y, p.z))
    lo = [min(p[i] for p in pts) for i in range(3)]
    hi = [max(p[i] for p in pts) for i in range(3)]
    return lo, hi


def _place_box(dm, lo, hi, ratio=(1.0, 1.0, 1.0), rel_off=(0.0, 0.0, 0.0)):
    tsize = [h - l for l, h in zip(lo, hi)]
    tctr = [(h + l) / 2 for l, h in zip(lo, hi)]
    slo, shi = _bbox(dm)
    raw = [h - l for l, h in zip(slo, shi)]
    ctr = [(h + l) / 2 for l, h in zip(slo, shi)]
    scale = [ratio[i] * tsize[i] / raw[i] for i in range(3)]
    dm = T.translate_mesh(dm, unreal.Vector(-ctr[0], -ctr[1], -ctr[2]))
    dm = T.scale_mesh(dm, unreal.Vector(*scale), unreal.Vector(0, 0, 0))
    dm = T.translate_mesh(dm, unreal.Vector(*[tctr[i] + rel_off[i] * tsize[i] for i in range(3)]))
    return dm


def build_gloves(src_static, body, out_path, ratio=(1.0, 1.0, 1.0), rel_off=(0.0, 0.0, 0.0), target_tris=None, overwrite=False):
    """오른손 장갑 메시 하나 → 오른손에 맞추고 좌우 반전해 왼손에도 → 몸 가중치 → 키트 몸 메시 복제에 형상 교체."""
    _not_playing()
    rule = SLOT_RULES["gloves"]
    leader = profiles.body(body)["leader"]
    if EAL.does_asset_exist(out_path) and not overwrite:
        raise RuntimeError(f"이미 있음(overwrite=True로 덮어쓰기): {out_path}")
    rep = {"body": body, "slot": "gloves", "out": out_path}
    half = (target_tris if target_tris is not None else rule["tris"]) // 2
    src = _simplify(_dm_static(src_static), half)
    rep["src_tris"] = _tris(src)
    right = _place_box(ED.append_mesh(unreal.DynamicMesh(), src, unreal.Transform()), *_region_box(body, "hand", "r", GLOVE_CUFF_CM), ratio, rel_off)
    left = ED.append_mesh(unreal.DynamicMesh(), src, unreal.Transform())
    left = T.scale_mesh(left, unreal.Vector(-1, 1, 1), unreal.Vector(0, 0, 0))
    left = unreal.GeometryScript_Normals.flip_normals(left)   # 반전으로 뒤집힌 면 방향 되돌림
    left = _place_box(left, *_region_box(body, "hand", "l", GLOVE_CUFF_CM), ratio, rel_off)
    dm = ED.append_mesh(right, left, unreal.Transform())
    rep["tris"] = _tris(dm)
    body_dm, bvh = SP.build_bvh_for_mesh(_dm_skel(leader))
    dm, rep["pushed_verts"] = _push_out(dm, body_dm, bvh, 4.0, 0.3)
    dm = _transfer(body_dm, dm)
    dm, rep["restricted_verts"] = _restrict(dm, rule["bones"])
    dm, rep["fingers"] = _finger_weights(dm, body)
    _write_skeletal(dm, leader, src_static, out_path, rep, physics_asset=False)
    chk = skeleton_check.check(out_path, body, "gloves")
    rep["skeleton_ok"], rep["skeleton_errors"] = chk["ok"], chk["errors"]
    return rep


# ---------------------------------------------------------------- 장갑 손가락 가중치 (2026-11-05)
# 가장 가까운 몸 표면 가중치(_transfer)만 쓰면, 장갑 손가락이 실제 손가락 사이에 걸칠 때 한 손가락이 옆 손가락·손바닥 뼈를
# 나눠 받아 손가락을 굽히면 구겨진다(MC2.2 천 장갑, 대기 동작). 그래서 손가락 영역을 연결된 덩어리(= 장갑 손가락 하나)로 나누고,
# 덩어리 전체를 손가락 뼈 사슬 하나에 맡긴 뒤 사슬 위치(t)로 01·02·03 마디 가중치를 준다. 손바닥·손목은 몸 가중치 그대로.
FINGERS = ("thumb", "index", "middle", "ring", "pinky")
FINGER_RADIUS_CM = 4.0   # 손가락 축에서 이 거리 안의 정점만 손가락 영역
FINGER_BLEND_CM = 1.0    # 마디 경계(손가락 시작 포함)에서 두 뼈를 섞는 반폭
FINGER_TIP_RATIO = 0.9   # 끝마디 길이 ≈ 중간마디 × 이 값(03 뼈 뒤에 끝점이 없어서)
FINGER_MIN_VERTS = 8     # 이보다 작은 덩어리는 정점별 투표로 처리


def _finger_chain(pos, finger, side):
    """손가락 하나의 (마디 목록, 길이, 뼈 이름 3개, 시작 쪽 부모 뼈). 엄지는 01이 손바닥 쪽 마디라 부모 = hand."""
    joints = [f"{finger}_0{i}_{side}" for i in (1, 2, 3)]
    a, b = _v(pos[joints[1]]), _v(pos[joints[2]])
    d, n = _norm(_sub(b, a))
    tip = unreal.Vector(b[0] + d[0] * n * FINGER_TIP_RATIO, b[1] + d[1] * n * FINGER_TIP_RATIO, b[2] + d[2] * n * FINGER_TIP_RATIO)
    pts = {j: pos[j] for j in joints}
    pts["tip"] = tip
    segs, total = _chain(pts, joints + ["tip"])
    parent = f"hand_{side}" if finger == "thumb" else f"{finger}_metacarpal_{side}"
    return segs, total, joints, parent


THUMB_RADIUS_CM = 6.0


def _chain_dist(p, segs):
    """p에서 사슬(마디 범위로 자름)까지 가장 가까운 거리."""
    best = None
    for a, d, n, _t0, _u, _v2 in segs:
        w = _sub(p, a)
        s = min(max(_dot(w, d), 0.0), n)
        r = math.dist(p, (a[0] + d[0] * s, a[1] + d[1] * s, a[2] + d[2] * s))
        best = r if best is None else min(best, r)
    return best


def _chain_t(p, segs):
    """p의 사슬 위치 t(마디 범위로 자름, 가장 가까운 마디 기준)."""
    best = None
    for a, d, n, t0, _u, _v2 in segs:
        w = _sub(p, a)
        s = min(max(_dot(w, d), 0.0), n)
        q = (a[0] + d[0] * s, a[1] + d[1] * s, a[2] + d[2] * s)
        r = math.dist(p, q)
        if best is None or r < best[0]:
            best = (r, t0 + s)
    return best[1]


def _finger_bone_weights(t, segs, joints, parent):
    """사슬 위치 t → [(뼈 이름, 가중치)]. 마디 경계 ±FINGER_BLEND_CM에서 두 뼈를 선형으로 섞는다."""
    B = FINGER_BLEND_CM
    bounds = [segs[1][3], segs[2][3]]          # 01|02, 02|03 경계
    if t < B:                                   # 손가락 시작: 부모(손바닥 쪽) ↔ 01
        a = min(max(0.5 + t / (2 * B), 0.0), 1.0)
        return [(parent, 1.0 - a), (joints[0], a)]
    for k, tb in enumerate(bounds):
        if abs(t - tb) < B:
            a = 0.5 + (t - tb) / (2 * B)
            return [(joints[k], 1.0 - a), (joints[k + 1], a)]
    k = 0 if t < bounds[0] else (1 if t < bounds[1] else 2)
    return [(joints[k], 1.0)]


def _components(vs, nb):
    """정점 집합 vs 안에서 이웃(nb)으로 이어진 덩어리 목록."""
    comps, seen = [], set()
    for v in vs:
        if v in seen:
            continue
        stack, comp = [v], []
        seen.add(v)
        while stack:
            x = stack.pop()
            comp.append(x)
            for y in nb[x]:
                if y in vs and y not in seen:
                    seen.add(y)
                    stack.append(y)
        comps.append(comp)
    return comps


def _finger_weights(dm, body):
    """장갑 손가락 영역의 가중치를 손가락 단위로 다시 준다. 반환: (dm, 보고서 {손: {...}})."""
    leader = profiles.body(body)["leader"]
    pos = {n: t.translation for n, _p, t in skeleton_check.bones(leader)}
    dm, infos = BW.get_all_bones_info(dm)
    bone_idx = {str(i.name): i.index for i in infos}
    dm, vids, _ = Q.get_all_vertex_i_ds(dm)
    verts = L.convert_index_list_to_array(vids)
    P = {v: _v(Q.get_vertex_position(dm, v)[0]) for v in verts}
    # VARCO 메시는 UV 경계마다 같은 위치 정점이 따로 있어 삼각형 연결만으로는 손가락이 조각난다 → 같은 위치(0.01cm)끼리도 이웃
    weld = {}
    for v in verts:
        weld.setdefault(tuple(round(c, 2) for c in P[v]), []).append(v)
    nb = {v: set() for v in verts}
    for group in weld.values():
        for v in group:
            nb[v].update(x for x in group if x != v)
    dm, tids, _ = Q.get_all_triangle_i_ds(dm)
    for t in L.convert_index_list_to_array(tids):
        idx, _ = Q.get_triangle_indices(dm, t)
        a, b, c = idx.x, idx.y, idx.z
        nb[a].update((b, c)); nb[b].update((a, c)); nb[c].update((a, b))

    report, new_w = {}, {}
    for side in ("l", "r"):
        hand, other = _v(pos[f"hand_{side}"]), _v(pos[f"hand_{'r' if side == 'l' else 'l'}"])
        chains = {f: _finger_chain(pos, f, side) for f in FINGERS}
        vote = {}
        for v in verts:
            p = P[v]
            if math.dist(p, hand) >= math.dist(p, other):
                continue
            best = None
            for f, (segs, total, _j, _par) in chains.items():
                o = _on_chain(p, segs, total, extend=2.0)
                if o is None or o[0] < 0.0 or o[3] > FINGER_RADIUS_CM:
                    continue   # 손가락 시작(01) 앞 = 손바닥
                if best is None or o[3] < best[1]:
                    best = (f, o[3])
            if best:
                vote[v] = best[0]
        # 장갑 손가락은 뿌리(너클 쪽)가 서로 붙어 있고 실제 손보다 좁을 수 있어(MC2.2 천 장갑) 정점별 최근접 사슬은 믿을 수 없다.
        # 너클 선(middle_01)에서 손끝 쪽으로 자르는 위치를 늘려 가며, 엄지를 뺀 덩어리가 정확히 4개가 되는 지점을 찾는다.
        mid01 = _v(pos[f"middle_01_{side}"])
        fwd, _ = _norm(_sub(mid01, hand))
        lat, _ = _norm(_sub(_v(pos[f"pinky_01_{side}"]), _v(pos[f"index_01_{side}"])))
        side_vs = [v for v in verts if math.dist(P[v], hand) < math.dist(P[v], other)]
        # 엄지: 다섯 사슬 중 엄지 축이 가장 가깝고 THUMB_RADIUS_CM 안(장갑 엄지가 실제 엄지에서 4cm 넘게 떨어진 경우가 있음 — 남 천 장갑)
        thumb_vs = set()
        for v in side_vs:
            d = {f: _chain_dist(P[v], chains[f][0]) for f in FINGERS}
            if min(d, key=d.get) == "thumb" and d["thumb"] < THUMB_RADIUS_CM:
                thumb_vs.add(v)
        s_of = {v: _dot(_sub(P[v], mid01), fwd) for v in side_vs}
        cand = {v for v in side_vs if v not in thumb_vs and s_of[v] > 0.0}
        found, cut, comps = None, None, []
        for i in range(1, 17):                       # 0.5 ~ 8cm
            cut = 0.5 * i
            comps = [c for c in _components({v for v in cand if s_of[v] > cut}, nb) if len(c) >= FINGER_MIN_VERTS]
            if len(comps) == 4:
                found = comps
                break
        label = {v: "thumb" for v in thumb_vs}
        if found:
            mode = "order"
            # 손끝 덩어리 4개의 옆방향 위치 = 장갑 손가락 4개의 위치. 손가락은 거의 평행하므로, 뿌리 쪽 붙은 부분도
            # 옆방향 좌표가 가장 가까운 손가락으로 나눈다(이웃 따라 퍼뜨리면 한 손가락이 붙은 부분을 다 가져감 — 검지 202 / 약지 16).
            centers = sorted(sum(_dot(P[v], lat) for v in c) / len(c) for c in found)
            for v in cand:
                x = _dot(P[v], lat)
                k = min(range(4), key=lambda i: abs(x - centers[i]))
                label[v] = ("index", "middle", "ring", "pinky")[k]
        else:
            mode = "vote"                            # 끝까지 4개로 안 갈라짐 → 정점별 최근접 사슬
            label.update({v: f for v, f in vote.items() if f != "thumb"})
        for v, f in label.items():
            segs, _total, joints, parent = chains[f]
            new_w[v] = _finger_bone_weights(_chain_t(P[v], segs), segs, joints, parent)
        report[side] = {"mode": mode, "cut_cm": cut if found else None, "pieces": [len(c) for c in comps],
                        "per_finger": {f: sum(1 for x in label.values() if x == f) for f in FINGERS}}
    for v, ws in new_w.items():
        acc = {}
        for name, wt in ws:
            if wt > 0.0:
                acc[bone_idx[name]] = acc.get(bone_idx[name], 0.0) + wt
        tot = sum(acc.values()) or 1.0
        out = []
        for b, wt in acc.items():
            bw = unreal.GeometryScriptBoneWeight()
            bw.bone_index = b
            bw.weight = wt / tot
            out.append(bw)
        dm = _set_weights(dm, v, out)
    return dm, report


# ---------------------------------------------------------------- 장갑 = 키트 손 (2026-11-05, 방법 B)
# VARCO 장갑은 손가락 뿌리가 붙어 있고 실제 손보다 좁아, 가중치를 손가락별로 나눠도 굽힐 때 구겨졌다(MC2.2 천 장갑).
# 그래서 형상은 키트 몸의 손(+손목 GLOVE_CUFF_CM)을 잘라 GLOVE_OFFSET_CM만큼 부풀려 쓰고(정점·가중치가 몸과 같아 구김 없음),
# 무늬는 glove_paint가 영역별로 칠한다(텍스처 베이크는 VARCO 장갑과 모양이 달라 무늬가 옮겨지지 않았음). 소매 장식의 두께는 평평한 그림이 된다.
GLOVE_OFFSET_CM = 0.3          # 손 표면에서 부풀리는 거리


def _hand_triangles(dm, body_mid, vdata, cuff_cm):
    """손 + 손목 위 cuff_cm 안의 몸 섹션 삼각형 (남길 목록, 지울 목록)."""
    keep_v = {v for v, (reg, dist) in vdata.items() if reg == "hand" or (reg == "arm" and dist <= cuff_cm)}
    dm, tids, _ = Q.get_all_triangle_i_ds(dm)
    keep, drop = [], []
    for t in L.convert_index_list_to_array(tids):
        idx, _ = Q.get_triangle_indices(dm, t)
        mid, _ok = unreal.GeometryScript_Materials.get_triangle_material_id(dm, t)
        (keep if mid == body_mid and all(v in keep_v for v in (idx.x, idx.y, idx.z)) else drop).append(t)
    return keep, drop


def _kit_hand_mesh(body, cuff_cm=GLOVE_CUFF_CM, target_tris=None, clean_cuff=False):
    """키트 몸(리더)에서 손 + 손목 위 cuff_cm 삼각형만 남긴 DynamicMesh(가중치 포함, 머티리얼 ID 0). 반환: (dm, 원래 손 삼각형 수).
    target_tris: 손 부분이 이 정도가 되도록 **몸 전체를 먼저 단순화**한 뒤 자른다. 잘라낸 뒤 단순화하면 열린 소매 가장자리가
    안쪽으로 접혀 손목 위 띠가 사라졌다(2026-11-05 — 마스크로 지운 손목 피부와 함께 구멍이 보임)."""
    from . import body_mask
    leader = profiles.body(body)["leader"]
    chains = {f"arm_{s}": v for s, v in body_mask.ARM.items()}
    body_mid = body_mask._body_slot_index(unreal.load_asset(leader))
    dm, vdata = body_mask._vertex_data(leader, chains)
    keep, _drop = _hand_triangles(dm, body_mid, vdata, cuff_cm)
    kit_tris = len(keep)
    if target_tris and kit_tris > target_tris:
        dm = _simplify(dm, int(_tris(dm) * target_tris / kit_tris))
        dm, vdata = body_mask._vertex_data(leader, chains, dm=dm)
    _keep, drop = _hand_triangles(dm, body_mid, vdata, cuff_cm)
    lst = L.convert_array_to_index_list(drop, unreal.GeometryScriptIndexType.TRIANGLE)
    r = ED.delete_triangles_from_mesh(dm, lst)
    dm = r[0] if isinstance(r, tuple) else r
    dm = unreal.GeometryScript_Materials.remap_material_i_ds(dm, body_mid, 0)
    if clean_cuff:
        dm, _n = _flatten_cuff(dm, leader, vdata, cuff_cm)
    return dm, kit_tris


def _flatten_cuff(dm, leader, vdata, cuff_cm):
    """잘린 손목 가장자리(열린 경계 정점)를 팔뚝 축을 따라 손목에서 cuff_cm 높이로 옮긴다(MC4.2e).
    삼각형 통째로 남기는 자르기라 단순화한 메시에서는 가장자리가 톱니 모양(뾰족한 조각)이 된다. 남긴 정점은 모두 cuff_cm 이하라
    바깥(팔꿈치 쪽)으로만 늘어나 삼각형이 뒤집히지 않는다. 가중치는 그대로. 반환: (dm, 옮긴 정점 수)."""
    bones = {n: t.translation for n, _p, t in skeleton_check.bones(leader)}
    axis = {}
    for s in ("l", "r"):
        d, _ = _norm(_sub(_v(bones[f"lowerarm_{s}"]), _v(bones[f"hand_{s}"])))
        axis[s] = d
    edges = {}
    dm, tids, _ = Q.get_all_triangle_i_ds(dm)
    for t in L.convert_index_list_to_array(tids):
        idx, _ = Q.get_triangle_indices(dm, t)
        for a, b in ((idx.x, idx.y), (idx.y, idx.z), (idx.z, idx.x)):
            k = (min(a, b), max(a, b))
            edges[k] = edges.get(k, 0) + 1
    boundary = {v for k, c in edges.items() if c == 1 for v in k}
    moved = 0
    for v in boundary:
        reg, dist = vdata.get(v, ("", 0.0))
        if reg != "arm" or dist >= cuff_cm:
            continue
        p, _ = Q.get_vertex_position(dm, v)
        s = "l" if _dist(p, bones["hand_l"]) < _dist(p, bones["hand_r"]) else "r"
        k = cuff_cm - dist
        a = axis[s]
        r = ED.set_vertex_position(dm, v, unreal.Vector(p.x + a[0] * k, p.y + a[1] * k, p.z + a[2] * k), False)
        dm = r[0] if isinstance(r, tuple) else r
        moved += 1
    return dm, moved


def _glove_mi(src_static, path, base_color, normal, orm=None):
    """원본 장갑 머티리얼(M_<Item>)을 부모로 하는 MI — 칠한 색·노멀(·ORM)로 바꾼다.
    부모가 M_Equip_PBR 계열(UE 5.8 가져오기, MC2.3 판금)이면 BaseColor/Normal/ORM, 옛 FBX 머티리얼이면 DiffuseColorMap/NormalMap."""
    parent = unreal.load_asset(src_static).static_materials[0].material_interface
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    folder, name = path.rsplit("/", 1)
    mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MEL = unreal.MaterialEditingLibrary
    MEL.set_material_instance_parent(mi, parent)
    pbr = "BaseColor" in [str(n) for n in MEL.get_texture_parameter_names(parent)] if hasattr(MEL, "get_texture_parameter_names") else False
    if pbr:
        MEL.set_material_instance_texture_parameter_value(mi, "BaseColor", base_color)
        MEL.set_material_instance_texture_parameter_value(mi, "Normal", normal)
        if orm is not None:
            MEL.set_material_instance_texture_parameter_value(mi, "ORM", orm)
    else:
        MEL.set_material_instance_texture_parameter_value(mi, "DiffuseColorMap", base_color)
        MEL.set_material_instance_texture_parameter_value(mi, "NormalMap", normal)
    MEL.update_material_instance(mi)
    EAL.save_loaded_asset(mi)
    return mi


def build_gloves_kit_hand(src_static, body, out_path, paint="Cloth", overwrite=False, clean_cuff=False,
                          *, target_tris=None, cuff_cm=GLOVE_CUFF_CM, offset_cm=GLOVE_OFFSET_CM, style_options=None):
    """장갑 = 키트 손을 부풀린 형상(방법 B) + glove_paint 무늬(paint = 스타일 이름). 텍스처·MI는 out_path와 같은 폴더."""
    _not_playing()
    if EAL.does_asset_exist(out_path) and not overwrite:
        raise RuntimeError(f"이미 있음(overwrite=True로 덮어쓰기): {out_path}")
    rule = SLOT_RULES["gloves"]
    leader = profiles.body(body)["leader"]
    folder, name = out_path.rsplit("/", 1)
    stem = name[3:] if name.startswith("SK_") else name          # SK_00_Gloves_M → 00_Gloves_M
    rep = {"body": body, "slot": "gloves", "out": out_path, "method": "kit_hand", "paint": paint}
    dm, rep["kit_tris"] = _kit_hand_mesh(body, cuff_cm, target_tris or rule["tris"], clean_cuff)   # 키트 손 약 5천 → 슬롯 예산
    rep["tris"] = _tris(dm)
    oo = unreal.GeometryScriptMeshOffsetOptions()
    oo.offset_distance = offset_cm
    oo.solve_steps = 0      # 기본 스무딩(5단계)은 열린 소매 끝을 오그라뜨려 손목 위 부분이 피부 밑으로 숨었다(2026-11-05)
    oo.smooth_alpha = 0.0
    dm = unreal.GeometryScript_MeshModeling.apply_mesh_offset(dm, oo)
    ro = unreal.GeometryScriptRepackUVsOptions()
    ro.target_image_width = 1024
    dm = unreal.GeometryScript_UVs.repack_mesh_u_vs(dm, 0, ro)   # 몸 아틀라스의 손 조각 → 0~1 전체로
    dm, rep["restricted_verts"] = _restrict(dm, rule["bones"])
    # 무늬: VARCO 장갑에서 자른 패턴을 영역별로 칠한다(베이크는 모양이 달라 무늬가 옮겨지지 않았음 — glove_paint 설명)
    from . import glove_paint
    png, rep["paint_report"] = glove_paint.paint(dm, body, paint, f"T_{stem}_BaseColor", style_options)
    t_bc = glove_paint.import_texture(png, folder)
    t_nm = unreal.load_asset("/Engine/EngineMaterials/DefaultNormal")
    t_orm = None
    if rep["paint_report"].get("orm_png"):   # 판금 등 금속 영역이 있는 스타일
        t_orm = glove_paint.import_texture(rep["paint_report"]["orm_png"], folder, linear_mask=True)
    mi = _glove_mi(src_static, f"{folder}/MI_{stem}", t_bc, t_nm, t_orm)
    old_nm = f"{folder}/T_{stem}_Normal"                          # 베이크 시절 노멀(더 안 씀)
    if EAL.does_asset_exist(old_nm):
        EAL.delete_asset(old_nm)
    rep["textures"] = [t_bc.get_path_name()]
    _write_skeletal(dm, leader, src_static, out_path, rep, physics_asset=False, materials=[(mi, "Gloves")])
    chk = skeleton_check.check(out_path, body, "gloves")
    rep["skeleton_ok"], rep["skeleton_errors"] = chk["ok"], chk["errors"]
    return rep


def _write_skeletal(dm, base_asset, src_static, out_path, rep, physics_asset=True, materials=None):
    """base_asset(키트 의상 또는 몸)을 out_path로 복제하고 LOD0 형상·가중치·머티리얼을 dm으로 교체.
    materials = [(머티리얼, 슬롯 이름)]를 주면 원본 정적 메시 대신 그것을 쓴다(키트 손 장갑)."""
    if EAL.does_asset_exist(out_path):
        EAL.delete_asset(out_path)
    EAL.make_directory(out_path.rsplit("/", 1)[0])
    sk = EAL.duplicate_asset(base_asset, out_path)
    if sk is None:
        raise RuntimeError(f"복제 실패: {base_asset} → {out_path}")
    if materials:
        mats, slots = [m for m, _s in materials], [s for _m, s in materials]
    else:
        st = unreal.load_asset(src_static)
        mats, slots = [s.material_interface for s in st.static_materials], [s.material_slot_name for s in st.static_materials]
    if any(m is None for m in mats):
        raise RuntimeError(f"원본 메시 머티리얼 슬롯이 비어 있음(assign_source_material 필요): {src_static}")
    rep["two_sided"] = [m.get_name() for m in mats if _two_sided(m)]
    copt = unreal.GeometryScriptCopyMeshToAssetOptions()
    copt.set_editor_property("replace_materials", True)
    copt.set_editor_property("new_materials", mats)
    copt.set_editor_property("new_material_slot_names", slots)
    copt.set_editor_property("remap_bone_indices_to_match_asset", True)
    lod = unreal.GeometryScriptMeshWriteLOD()
    lod.lod_index = 0
    _out, outcome = A.copy_mesh_to_skeletal_mesh(dm, sk, copt, lod)
    if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f"형상 교체 실패: {out_path}")
    if not physics_asset:
        sk.set_editor_property("physics_asset", None)
    EAL.save_loaded_asset(sk)
    rep["physics_asset"] = sk.physics_asset.get_name() if sk.physics_asset else None


# ---------------------------------------------------------------- 정적 부착 (머리·무기)
def _bone_ref(body, bone):
    return {n: t for n, _p, t in skeleton_check.bones(profiles.body(body)["leader"])}[bone]


def _head_box(body):
    lo, hi = _region_box_bones(body, ("head",))
    hb = unreal.load_asset(profiles.body(body)["parts"]["hair"]).get_bounds()
    hlo = [hb.origin.x - hb.box_extent.x, hb.origin.y - hb.box_extent.y, hb.origin.z - hb.box_extent.z]
    hhi = [hb.origin.x + hb.box_extent.x, hb.origin.y + hb.box_extent.y, hb.origin.z + hb.box_extent.z]
    return [min(a, b) for a, b in zip(lo, hlo)], [max(a, b) for a, b in zip(hi, hhi)]


def _region_box_bones(body, prefixes):
    dm = _dm_skel(profiles.body(body)["leader"])
    dm, infos = BW.get_all_bones_info(dm)
    names = {i.index: str(i.name) for i in infos}
    dm, ids, _ = Q.get_all_vertex_i_ds(dm)
    pts = []
    for v in L.convert_index_list_to_array(ids):
        dm, ws, _ = BW.get_vertex_bone_weights(dm, v)
        top = max(ws, key=lambda w: w.weight) if ws else None
        if top and names.get(top.bone_index, "").startswith(prefixes):
            p = Q.get_vertex_position(dm, v)[0]
            pts.append((p.x, p.y, p.z))
    return [min(p[i] for p in pts) for i in range(3)], [max(p[i] for p in pts) for i in range(3)]


def _helm_world(at, raw_c, raw_e, body):
    """투구(MC2.3) 월드 배치 — 단단한 물건이라 축별로 늘리지 않고 균일 배율(두건 방식은 찌그러졌음).
    yaw로 VARCO FBX의 정면을 캐릭터 정면(+Y)에 맞춘 뒤(생성마다 정면 축이 달랐음), 헤어를 뺀 머리 상자 기준
    배율 = max(폭 × width_ratio, 깊이 × depth_ratio), 꼭대기 = 정수리 + top_cm, 앞뒤 = 머리 중심 + y_off_cm."""
    rot = unreal.Rotator(roll=0.0, pitch=0.0, yaw=at.get("yaw", 0.0))
    q = rot.quaternion()
    rc, re = q.rotate_vector(unreal.Vector(*raw_c)), q.rotate_vector(unreal.Vector(*raw_e))
    rc, re = (rc.x, rc.y, rc.z), (abs(re.x), abs(re.y), abs(re.z))
    lo, hi = _region_box_bones(body, ("head",))
    size = [h - l for l, h in zip(lo, hi)]
    s = max(at.get("width_ratio", 1.25) * size[0] / re[0], at.get("depth_ratio", 1.15) * size[1] / re[1])
    top = hi[2] + at.get("top_cm", 1.5)
    ctr = [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2 + at.get("y_off_cm", 0.0)]
    loc = [ctr[0] - rc[0] * s, ctr[1] - rc[1] * s, top - (rc[2] + re[2] / 2) * s]
    return unreal.Transform(location=unreal.Vector(*loc), rotation=rot, scale=unreal.Vector(s, s, s))


def _axis(text):
    """"+x"·"-z" → (축 번호, 부호)."""
    return "xyz".index(text[-1]), (-1.0 if text.startswith("-") else 1.0)


def _unit(i, sgn=1.0):
    v = [0.0, 0.0, 0.0]
    v[i] = sgn
    return unreal.Vector(*v)


def shield_frame(at, raw_c, raw_e):
    """방패 메시 로컬 프레임(MC4.2f): (앞면 축, 위 축, 배율, 뒷면 중심 — 메시 로컬 cm).
    at.face·at.up = 메시 축("+x" 등, 가져온 뒤 확인), 배율 = length_cm / 위 축 길이. 뒷면 중심 = 상자 중심에서 앞면 반대쪽 끝(grip_local로 덮어씀)."""
    fi, fs = _axis(at["face"])
    ui, us = _axis(at["up"])
    if fi == ui:
        raise RuntimeError("shield fit: face와 up이 같은 축")
    s = at["length_cm"] / raw_e[ui]
    back = list(raw_c)
    back[fi] = raw_c[fi] - fs * raw_e[fi] / 2
    for k, val in (at.get("grip_local") or {}).items():
        back["xyz".index(k)] = float(val)
    return (fi, fs), (ui, us), s, back


def _shield_rel(at, raw_c, raw_e, body, bone):
    """방패를 쥔 손(socket hand_l) 기준 상대 변환(MC4.2f).
    가운데 손잡이를 주먹으로 쥐는 방식: 방패 앞면 = 손 → 가운데 손가락 방향(주먹 앞), 방패 위 = 손가락 뿌리 선(검지 → 새끼, 활 쥐기와 같은 축)을
    손가락 방향에 수직으로 만든 것(flip이면 반대), 방패 뒷면 중심 = 손바닥 가운데에서 앞면 쪽으로 gap_cm. offset(손 본 로컬 cm)으로 마지막 보정."""
    (fi, fs), (ui, us), s, back = shield_frame(at, raw_c, raw_e)
    side = at["socket"][-1]
    bones = {n: t for n, _p, t in skeleton_check.bones(profiles.body(body)["leader"])}
    hp, mp = (bones[f"{n}_{side}"].translation for n in ("hand", "middle_01"))
    fing, _ = _norm(_sub(_v(mp), _v(hp)))
    knuck = _sub(_v(bones[f"index_01_{side}"].translation), _v(bones[f"pinky_01_{side}"].translation))
    up, _ = _norm(_sub(knuck, tuple(_dot(knuck, fing) * c for c in fing)))
    if at.get("flip"):
        up = tuple(-c for c in up)
    # face_dir: "fingers" = 주먹 앞(가운데 손잡이), "back"/"palm" = 손등/손바닥 법선(팔뚝에 차는 방패 — Mixamo 검·방패 동작)
    fd = at.get("face_dir", "fingers")
    if fd != "fingers":
        n, _ = _norm(_cross(fing, up))
        face = n if fd == "back" else tuple(-c for c in n)
        if at.get("up_along_arm"):
            up = tuple(-c for c in fing)   # 방패 위 = 손 → 손목(팔뚝을 세로로 댈 때)
    else:
        face = fing
    to_local = lambda d: unreal.MathLibrary.inverse_transform_direction(bone, unreal.Vector(*d))
    # 메시 (앞면, 위) → 손 본 로컬 (앞면 방향, 위): 두 프레임을 각각 X·Z로 맞춘 회전을 합성한다
    mesh_rot = unreal.MathLibrary.make_rot_from_xz(_unit(fi, fs), _unit(ui, us))
    hand_rot = unreal.MathLibrary.make_rot_from_xz(to_local(face), to_local(up))
    rot_tf = unreal.MathLibrary.compose_transforms(unreal.MathLibrary.invert_transform(unreal.Transform(rotation=mesh_rot)),
                                                   unreal.Transform(rotation=hand_rot))
    q = rot_tf.rotation
    palm = unreal.MathLibrary.inverse_transform_location(bone, unreal.Vector(*[(a + b) / 2 for a, b in zip(_v(hp), _v(mp))]))
    fl = to_local(face)
    gap = float(at.get("gap_cm", 4.0))
    o = at.get("offset", (0.0, 0.0, 0.0))
    target = (palm.x + fl.x * gap + o[0], palm.y + fl.y * gap + o[1], palm.z + fl.z * gap + o[2])
    off = q.rotate_vector(unreal.Vector(-back[0] * s, -back[1] * s, -back[2] * s))
    return unreal.Transform(location=unreal.Vector(off.x + target[0], off.y + target[1], off.z + target[2]),
                            rotation=q.rotator(), scale=unreal.Vector(s, s, s))


def static_attachment(item_key, body, which="attach", auto=False):
    """정적 아이템의 부착 정보 {"mesh", "socket", "transform"(소켓 기준 상대)}. items.json attach 값으로 계산.
    which = "back"이면 무기를 등에 멜 때의 값(items.json back — attach와 같은 형식, MC4.2d-2).
    attach.fit = "head"(머리+헤어 상자에 ratio·rel_off), "helm"(머리 상자에 균일 배율·yaw, 투구) 또는 "length"(가장 긴 축을 length_cm로, grip_frac 지점을 소켓에, rot 회전)."""
    it = load_items()[item_key]
    at = it[which]
    man = None if auto else it.get("manual", {}).get(which, {}).get(body)
    if man:
        # 사용자가 맞춤 레벨에서 직접 잡은 값(equip_layout.fit_save — D-243). 자동 계산보다 우선
        tf = unreal.Transform(location=unreal.Vector(*man["loc"]), rotation=unreal.Quat(*man["rot"]).rotator(),
                              scale=unreal.Vector(*man["scale"]))
        return {"mesh": it["source"], "socket": at["socket"], "transform": tf, "hide_parts": at.get("hide_parts", []), "manual": True}
    if at["fit"] == "socket":
        # 정규화한 메시(손잡이 = 원점 — weapon_norm, D-247)를 스켈레톤 소켓에 그대로. 위치는 소켓(kit_sockets.json)이 가짐
        return {"mesh": it["source"], "socket": at["socket"], "transform": unreal.Transform(), "hide_parts": at.get("hide_parts", [])}
    st = unreal.load_asset(it["source"])
    b = st.get_bounds()
    raw_c = (b.origin.x, b.origin.y, b.origin.z)
    raw_e = (b.box_extent.x * 2, b.box_extent.y * 2, b.box_extent.z * 2)
    bone = _bone_ref(body, at["socket"])
    if at["fit"] == "head":
        # box "head" = 헤어를 뺀 머리 상자(두건처럼 헤어를 숨기는 장비). 기본 "head_hair"는 머리+헤어 —
        # 여성 긴 머리는 상자가 앞뒤 1.9배·높이 1.6배라 두건이 헐렁해졌다(2026-11-21 IT0)
        lo, hi = _region_box_bones(body, ("head",)) if at.get("box") == "head" else _head_box(body)
        ratio, rel = at.get("ratio", (1.0, 1.0, 1.0)), at.get("rel_off", (0.0, 0.0, 0.0))
        size = [h - l for l, h in zip(lo, hi)]
        ctr = [(h + l) / 2 + rel[i] * size[i] for i, (l, h) in enumerate(zip(lo, hi))]
        scale = [ratio[i] * size[i] / raw_e[i] for i in range(3)]
        world = unreal.Transform(location=unreal.Vector(*[ctr[i] - raw_c[i] * scale[i] for i in range(3)]),
                                 rotation=unreal.Rotator(0, 0, 0), scale=unreal.Vector(*scale))
        rel_tf = unreal.MathLibrary.compose_transforms(world, unreal.MathLibrary.invert_transform(bone))
    elif at["fit"] == "back":
        # 등에 멜 때(MC4.2d-2): 몸(컴포넌트) 공간에서 놓는다 — 정면 +Y, 위 +Z, 캐릭터 왼쪽 +X.
        # 메시의 긴 축(활 길이)을 dir 방향으로, 메시 +X(활: 시위 쪽)를 face 방향으로, 쥐는 점(grip_frac·grip_local)을 center에 둔 뒤 본 기준으로 바꾼다.
        axis = max(range(3), key=lambda i: raw_e[i])
        s = at["length_cm"] / raw_e[axis]
        grip = list(raw_c)
        grip[axis] = raw_c[axis] - raw_e[axis] / 2 + at.get("grip_frac", 0.5) * raw_e[axis]
        for k, val in (at.get("grip_local") or {}).items():
            grip["xyz".index(k)] = float(val)
        d, f = unreal.Vector(*at["dir"]), unreal.Vector(*at["face"])
        mk = {1: unreal.MathLibrary.make_rot_from_xy, 2: unreal.MathLibrary.make_rot_from_xz}
        if axis == 0:
            raise RuntimeError("back fit: 메시 긴 축이 X(시위 쪽 축)와 같아 방향을 정할 수 없음")
        rot = mk[axis](f, d)
        off = rot.quaternion().rotate_vector(unreal.Vector(-grip[0] * s, -grip[1] * s, -grip[2] * s))
        c = at["center"]
        world = unreal.Transform(location=unreal.Vector(off.x + c[0], off.y + c[1], off.z + c[2]), rotation=rot, scale=unreal.Vector(s, s, s))
        rel_tf = unreal.MathLibrary.compose_transforms(world, unreal.MathLibrary.invert_transform(bone))
    elif at["fit"] == "helm":
        rel_tf = unreal.MathLibrary.compose_transforms(_helm_world(at, raw_c, raw_e, body), unreal.MathLibrary.invert_transform(bone))
    elif at["fit"] == "shield":
        rel_tf = _shield_rel(at, raw_c, raw_e, body, bone)
    else:   # length: 무기 — 메시 로컬에서 가장 긴 축의 grip_frac 지점이 소켓 원점, 그다음 rot 회전
        axis = max(range(3), key=lambda i: raw_e[i])
        s = at["length_cm"] / raw_e[axis]
        grip = list(raw_c)
        grip[axis] = raw_c[axis] - raw_e[axis] / 2 + at.get("grip_frac", 0.1) * raw_e[axis]
        # grip_local: 긴 축이 아닌 축의 쥐는 점(메시 로컬 cm, 축소 전). 활은 상자 중앙이 손잡이와 시위 사이라 손잡이 쪽으로 옮긴다
        for k, val in (at.get("grip_local") or {}).items():
            grip["xyz".index(k)] = float(val)
        o = list(at.get("offset", (0.0, 0.0, 0.0)))
        if at.get("align") == "grip":
            # 손 본에서 계산: 긴 축 = 쥐는 축(엄지 방향에서 손가락 방향 성분을 뺀 것), 폭 축 = 손가락 방향, 쥐는 점 = 손바닥 가운데
            side = at["socket"][-1]
            bones = {n: t for n, _p, t in skeleton_check.bones(profiles.body(body)["leader"])}
            hp, mp, tp = (bones[f"{n}_{side}"].translation for n in ("hand", "middle_01", "thumb_01"))
            fing, _ = _norm(_sub(_v(mp), _v(hp)))
            thumb = _sub(_v(tp), _v(hp))
            if at.get("grip_axis") == "knuckles":
                # 주먹 쥔 손잡이는 손가락 뿌리 선(검지 → 새끼)을 따라간다. 엄지 뿌리는 손바닥 쪽 성분이 섞여 활이 옆으로 눕는다(2026-11-09)
                thumb = _sub(_v(bones[f"index_01_{side}"].translation), _v(bones[f"pinky_01_{side}"].translation))
            t_perp = _sub(thumb, tuple(_dot(thumb, fing) * c for c in fing))
            grip_dir, _ = _norm(t_perp)
            if at.get("flip"):
                grip_dir = tuple(-c for c in grip_dir)
            if at.get("depth_to_wrist"):
                # 메시 +X(활: 시위 쪽)를 손목 쪽으로 — 활은 손잡이를 쥐면 시위가 팔뚝 쪽에 온다(2026-11-09)
                fing = tuple(-c for c in fing)
            to_local = lambda d: unreal.MathLibrary.inverse_transform_direction(bone, unreal.Vector(*d))
            gl, fl = to_local(grip_dir), to_local(fing)
            axes = {0: "x", 1: "y", 2: "z"}
            # 메시의 긴 축(axis)을 쥐는 축으로: 긴 축이 Z면 X축=손가락, Z축=쥐는 축
            rot = unreal.MathLibrary.make_rot_from_xz(fl, gl) if axes[axis] == "z" else unreal.MathLibrary.make_rot_from_zx(fl, gl)
            palm = unreal.MathLibrary.inverse_transform_location(bone, unreal.Vector(*[(a + b) / 2 for a, b in zip(_v(hp), _v(mp))]))
            o = [o[0] + palm.x, o[1] + palm.y, o[2] + palm.z]
        else:
            r = at.get("rot", (0.0, 0.0, 0.0))
            rot = unreal.Rotator(r[0], r[1], r[2])
        off = rot.quaternion().rotate_vector(unreal.Vector(-grip[0] * s, -grip[1] * s, -grip[2] * s))
        rel_tf = unreal.Transform(location=unreal.Vector(off.x + o[0], off.y + o[1], off.z + o[2]), rotation=rot, scale=unreal.Vector(s, s, s))
    return {"mesh": it["source"], "socket": at["socket"], "transform": rel_tf, "hide_parts": at.get("hide_parts", [])}


def load_items(include_archived=False):
    """items.json 아이템. "archived": true인 항목(백업 폴더로 옮긴 옛 판금 — D-244)은 기본으로 뺀다(진열·카탈로그·아이콘·표 내보내기에서 제외)."""
    import json, os
    with open(os.path.join(os.path.dirname(__file__), "items.json"), encoding="utf-8") as f:
        return {k: v for k, v in json.load(f).items()
                if not k.startswith("_") and (include_archived or not v.get("archived"))}


BODY_DIR = {"M": "Male", "F": "Female"}


def out_path(it, body):
    """items.json out 틀 → 체형별 결과 메시 경로({body} = M/F, {body_dir} = Male/Female — 장비 폴더 구조 D-241)."""
    return it["out"].format(body=body, body_dir=BODY_DIR[body])


def src_dir(it):
    """원본 머티리얼·텍스처(M_<키>·T_<키>_*) 폴더. 정적 장비(머리·무기·방패)는 메시와 따로 둔다(items.json src_dir — D-241),
    그 밖은 원본 메시와 같은 폴더."""
    return it.get("src_dir") or it["source"].rsplit("/", 1)[0]


def build_item(key, bodies=("M", "F"), overwrite=True):
    """items.json의 아이템 key를 체형별로 만든다. 반환: {체형: 보고서}."""
    it = load_items()[key]
    if "attach" in it:   # 정적 부착 아이템은 만들 메시가 없다(부착값만 계산해 보고)
        return {b: {"attach": str(static_attachment(key, b)["transform"])} for b in bodies}
    fit = it.get("fit", {})
    out = {}
    if fit.get("method") == "fitted":
        from . import armor
        return {b: armor.build_fitted(it, b, overwrite) for b in bodies}
    for b in bodies:
        if it["slot"] == "gloves" and fit.get("method") == "kit_hand":
            out[b] = build_gloves_kit_hand(it["source"], b, out_path(it, b), paint=fit.get("paint", "Cloth"), overwrite=overwrite,
                                           clean_cuff=fit.get("clean_cuff", False))
            continue
        if it["slot"] == "gloves":
            out[b] = build_gloves(it["source"], b, out_path(it, b), ratio=fit.get("ratio", (1.0, 1.0, 1.0)),
                                  rel_off=fit.get("rel_off", (0.0, 0.0, 0.0)), target_tris=fit.get("target_tris"), overwrite=overwrite)
            continue
        out[b] = build(it["source"], b, it["slot"], out_path(it, b),
                       ratio=fit.get("ratio", (1.0, 1.0, 1.0)), rel_off=fit.get("rel_off", (0.0, 0.0, 0.0)),
                       yaw=fit.get("yaw", 0.0), target_tris=fit.get("target_tris"), overwrite=overwrite,
                       clear_cm=fit.get("clear_cm", 0.0))
    return out


def import_source(fbx_path, item_key):
    """VARCO FBX를 items.json의 source 위치로 가져오고 이름을 규칙대로 바꾼다
    (메시 = items.json source 경로 그대로, M_<Item>, T_<Item>_BaseColor/Normal/ORM은 src_dir). 반환: 정적 메시 경로.
    정적 장비는 메시가 src_dir 밖(예 _Weapon/OneHandSword/)에 있을 수 있다 — src_dir로 가져온 뒤 메시만 옮긴다(D-241)."""
    _not_playing()
    it = load_items()[item_key]
    dest_dir = src_dir(it)
    src = import_fbx(fbx_path, dest_dir)
    renames = {src: it["source"]}
    for a in EAL.list_assets(dest_dir, recursive=False):
        p = a.split(".")[0]
        n = p.rsplit("/", 1)[1]
        new = {"material_0": f"M_{item_key}", "base_color": f"T_{item_key}_BaseColor",
               "normal": f"T_{item_key}_Normal", "orm": f"T_{item_key}_ORM"}.get(n)
        if new:
            renames[p] = f"{dest_dir}/{new}"
    for old, new in renames.items():
        if old != new and not EAL.does_asset_exist(new):
            EAL.rename_asset(old, new)
    # 이름 변경으로 남은 리디렉터 정리(머티리얼 → 텍스처 참조)
    reds = [a for a in EAL.list_assets(dest_dir, recursive=False)
            if str(EAL.find_asset_data(a).asset_class_path.asset_name) == "ObjectRedirector"]
    if reds:
        unreal.AssetToolsHelpers.get_asset_tools().fixup_referencers([unreal.load_object(None, a) for a in reds])
    assign_source_textures(item_key)
    assign_source_material(item_key)
    if isinstance(unreal.load_asset(f"{dest_dir}/M_{item_key}"), unreal.MaterialInstanceConstant):
        use_pbr_master(item_key)   # UE 5.8 가져오기(인스턴스) → 장비 공용 PBR로
    target = it.get("attach", {}).get("target_tris")
    if target:
        reduce_static_lods(it["source"], target)
    return it["source"]


def reduce_static_lods(sm_path, target_tris, lod_ratios=(1.0, 0.5, 0.25)):
    """정적 메시를 엔진 메시 축소로 LOD0 = target_tris, LOD1·2 = lod_ratios 비율(설계: LOD 3단계 100·50·25%)로 만든다.
    원본 지오메트리는 그대로 두고 축소 설정만 바꾸므로 UV·텍스처가 유지된다(VARCO Remesh는 텍스처가 깨졌음 — MC2.2).
    고폴리로 생성해야 형상이 잡히는 투구(MC2.3, 3만 → 4천)용. 반환: {"source_tris", "lod_tris": [...]}."""
    sm = unreal.load_asset(sm_path)
    ses = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    # 이미 줄인 메시를 다시 줄이지 않도록 원본 삼각형 수는 축소를 끈 상태에서 잰다
    off = unreal.StaticMeshReductionOptions()
    off.auto_compute_lod_screen_size = False
    off.reduction_settings = [unreal.StaticMeshReductionSettings(percent_triangles=1.0, screen_size=1.0)]
    ses.set_lods(sm, off)
    src = sm.get_num_triangles(0)
    base = min(1.0, float(target_tris) / src)
    opts = unreal.StaticMeshReductionOptions()
    opts.auto_compute_lod_screen_size = True
    # LOD0은 원본 기준, LOD1 이후는 엔진이 LOD0 결과 기준으로 비율을 적용한다(3만 → 4천에서 확인: base×0.5를 주면 266)
    opts.reduction_settings = [unreal.StaticMeshReductionSettings(percent_triangles=base if i == 0 else r, screen_size=1.0)
                               for i, r in enumerate(lod_ratios)]
    ses.set_lods(sm, opts)
    EAL.save_loaded_asset(sm)
    return {"source_tris": src, "lod_tris": [sm.get_num_triangles(i) for i in range(sm.get_num_lods())]}


_TEX_PARAMS = {"DiffuseColorMap": "BaseColor", "NormalMap": "Normal"}   # FBX 가져오기 머티리얼의 텍스처 파라미터 → T_<Item>_<접미사>


def _material_expressions(mat):
    """머티리얼 출력 핀에 연결된 표현식 전부(입력을 따라 내려감). UE 5.6에는 get_material_expressions가 없어서 그래프를 걷는다."""
    MEL = unreal.MaterialEditingLibrary
    MP = unreal.MaterialProperty
    props = [getattr(MP, n) for n in ("MP_BASE_COLOR", "MP_NORMAL", "MP_ROUGHNESS", "MP_METALLIC", "MP_SPECULAR",
                                      "MP_AMBIENT_OCCLUSION", "MP_EMISSIVE_COLOR", "MP_OPACITY", "MP_OPACITY_MASK") if hasattr(MP, n)]
    seen, stack = [], [MEL.get_material_property_input_node(mat, p) for p in props]
    while stack:
        e = stack.pop()
        if e is None or e in seen:
            continue
        seen.append(e)
        stack.extend(MEL.get_inputs_for_material_expression(mat, e))
    return seen


def assign_source_textures(item_key):
    """M_<Item>의 텍스처 파라미터를 T_<Item>_BaseColor/Normal로 다시 지정하고 저장한다.
    (리디렉터 정리 뒤 NormalMap이 지워진 옛 이름 "normal"을 가리킨 채 남는 경우가 있었다 — MC2.2 두건·검·활.
    노멀 샘플러가 비면 머티리얼 컴파일이 실패해 회색 기본 머티리얼로 그려진다)"""
    it = load_items()[item_key]
    dest_dir = src_dir(it)
    mat = unreal.load_asset(f"{dest_dir}/M_{item_key}")
    if mat is None:
        raise RuntimeError(f"머티리얼 없음: {dest_dir}/M_{item_key}")
    MEL = unreal.MaterialEditingLibrary
    changed = []
    if isinstance(mat, unreal.MaterialInstanceConstant):
        # UE 5.8 FBX 가져오기(Interchange)는 FBXLegacyPhongSurfaceMaterial의 인스턴스를 만든다(MC2.3 판금 상의). 파라미터 이름은 같다.
        for param, suffix in _TEX_PARAMS.items():
            tex = unreal.load_asset(f"{dest_dir}/T_{item_key}_{suffix}")
            if tex is None:
                raise RuntimeError(f"텍스처 없음: {dest_dir}/T_{item_key}_{suffix}")
            if MEL.get_material_instance_texture_parameter_value(mat, param) != tex:
                MEL.set_material_instance_texture_parameter_value(mat, param, tex)
                changed.append(suffix)
        if changed:
            MEL.update_material_instance(mat)
            EAL.save_loaded_asset(mat)
        return changed
    for e in _material_expressions(mat):
        if not isinstance(e, unreal.MaterialExpressionTextureSampleParameter):
            continue
        suffix = _TEX_PARAMS.get(str(e.get_editor_property("parameter_name")))
        if not suffix:
            continue
        tex = unreal.load_asset(f"{dest_dir}/T_{item_key}_{suffix}")
        if tex is None:
            raise RuntimeError(f"텍스처 없음: {dest_dir}/T_{item_key}_{suffix}")
        if e.get_editor_property("texture") != tex:
            e.set_editor_property("texture", tex)
            changed.append(suffix)
    if changed:
        MEL.recompile_material(mat)
        EAL.save_loaded_asset(mat)
    missing = [p for p in MEL.get_texture_parameter_names(mat) if MEL.get_material_default_texture_parameter_value(mat, p) is None]
    if missing:
        raise RuntimeError(f"텍스처 지정 실패: M_{item_key} {missing}")
    return changed


def assign_source_material(item_key):
    """원본 정적 메시의 머티리얼 슬롯을 M_<Item>으로 다시 지정하고 저장한다.
    (이름 변경 뒤 정적 메시의 슬롯이 비는 경우가 있었다 — MC2.2 천 상의, 결과 의상이 회색 기본 머티리얼로 나옴)"""
    it = load_items()[item_key]
    dest_dir = src_dir(it)
    mat = unreal.load_asset(f"{dest_dir}/M_{item_key}")
    st = unreal.load_asset(it["source"])
    if mat is None or st is None:
        raise RuntimeError(f"원본 메시·머티리얼 없음: {it['source']}, M_{item_key}")
    for i in range(len(st.static_materials)):
        st.set_material(i, mat)
    EAL.save_loaded_asset(st)
    if any(s.material_interface is None for s in st.static_materials):
        raise RuntimeError(f"머티리얼 지정 실패: {it['source']}")
    return mat


PBR_MASTER = "/Game/Equipment/_Shared/M_Equip_PBR"   # 장비 공용(D-241, 옛 Equipment/Common)


def ensure_pbr_master(rebuild=False):
    """장비 공용 PBR 머티리얼(BaseColor·Normal·ORM 파라미터, ORM = R AO / G 거칠기 / B 금속도 — VARCO 출력 규격)을 만든다.
    UE 5.8 FBX 가져오기가 만드는 FBXLegacyPhongSurfaceMaterial 인스턴스는 ORM을 쓰지 않아 판금이 검은 무광으로 보였다(MC2.3)."""
    if EAL.does_asset_exist(PBR_MASTER) and not rebuild:
        return PBR_MASTER
    MEL = unreal.MaterialEditingLibrary
    folder, name = PBR_MASTER.rsplit("/", 1)
    if EAL.does_asset_exist(PBR_MASTER):
        EAL.delete_asset(PBR_MASTER)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    MP = unreal.MaterialProperty
    ST = unreal.MaterialSamplerType

    def tex_param(pname, default, sampler, y):
        e = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -600, y)
        e.set_editor_property("parameter_name", pname)
        e.set_editor_property("texture", unreal.load_asset(default))
        e.set_editor_property("sampler_type", sampler)
        return e

    bc = tex_param("BaseColor", "/Engine/EngineMaterials/DefaultDiffuse", ST.SAMPLERTYPE_COLOR, -300)
    nm = tex_param("Normal", "/Engine/EngineMaterials/DefaultNormal", ST.SAMPLERTYPE_NORMAL, 0)
    orm = tex_param("ORM", "/Engine/EngineMaterials/DefaultDiffuse_TC_Masks", ST.SAMPLERTYPE_MASKS, 300)
    MEL.connect_material_property(bc, "RGB", MP.MP_BASE_COLOR)
    MEL.connect_material_property(nm, "RGB", MP.MP_NORMAL)
    MEL.connect_material_property(orm, "R", MP.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(orm, "G", MP.MP_ROUGHNESS)
    MEL.connect_material_property(orm, "B", MP.MP_METALLIC)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat)
    ensure_color_params(PBR_MASTER)
    return PBR_MASTER


# 색 보정(D-279): 부모 머티리얼의 BaseColor 입력 앞에 Desaturation(Desat) × Tint를 끼운다. 기본값(0, 흰색)이면 외형 그대로.
COLOR_DEFAULTS = {"Desat": 0.0, "Tint": (1.0, 1.0, 1.0)}


def ensure_color_params(material_path):
    """부모 머티리얼(UMaterial)에 Desat·Tint 매개변수를 그 자리에서 더한다(이미 있으면 그대로). 에셋을 지우지 않으므로 인스턴스 연결이 유지된다.
    반환: {"material", "added": bool}."""
    MEL = unreal.MaterialEditingLibrary
    mat = unreal.load_asset(material_path)
    if not isinstance(mat, unreal.Material):
        raise RuntimeError(f"UMaterial이 아님: {material_path}")
    if "Desat" in [str(n) for n in MEL.get_scalar_parameter_names(mat)]:
        return {"material": material_path, "added": False}
    MP = unreal.MaterialProperty
    src = MEL.get_material_property_input_node(mat, MP.MP_BASE_COLOR)
    if src is None:
        raise RuntimeError(f"BaseColor 입력이 비어 있음: {material_path}")
    src_out = MEL.get_material_property_input_node_output_name(mat, MP.MP_BASE_COLOR)
    x = src.get_editor_property("material_expression_editor_x") + 250
    y = src.get_editor_property("material_expression_editor_y")
    ds = MEL.create_material_expression(mat, unreal.MaterialExpressionDesaturation, x, y)
    MEL.connect_material_expressions(src, src_out, ds, "")
    frac = MEL.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x - 200, y + 150)
    frac.set_editor_property("parameter_name", "Desat")
    frac.set_editor_property("default_value", COLOR_DEFAULTS["Desat"])
    MEL.connect_material_expressions(frac, "", ds, "Fraction")
    tint = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y + 250)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(*COLOR_DEFAULTS["Tint"], 1.0))
    mul = MEL.create_material_expression(mat, unreal.MaterialExpressionMultiply, x + 200, y)
    MEL.connect_material_expressions(ds, "", mul, "A")
    MEL.connect_material_expressions(tint, "", mul, "B")
    MEL.connect_material_property(mul, "", MP.MP_BASE_COLOR)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat)
    return {"material": material_path, "added": True}


def _root_material(mi):
    m = mi
    while isinstance(m, unreal.MaterialInstance):
        m = m.get_editor_property("parent")
    return m


def item_materials(prefix):
    """키가 prefix로 시작하는 아이템(예 "01_")의 메시(원본·남녀 결과)가 실제로 쓰는 머티리얼과 최상위 부모. 반환: {키: [{mesh, material, root}]}."""
    out = {}
    for key, it in load_items().items():
        if not key.startswith(prefix):
            continue
        paths = [it.get("source")]
        if it.get("out"):
            paths += [out_path(it, b) for b in ("M", "F")]
        rows = []
        for p in paths:
            if not p or not EAL.does_asset_exist(p):
                continue
            mesh = unreal.load_asset(p)
            slots = mesh.static_materials if isinstance(mesh, unreal.StaticMesh) else mesh.materials
            for s in slots:
                mi = s.material_interface
                if mi is None:
                    continue
                root = _root_material(mi)
                rows.append({"mesh": p, "material": mi.get_path_name().split(".")[0],
                             "root": root.get_path_name().split(".")[0] if root else None})
        out[key] = rows
    return out


def apply_grade_color(prefix, desat=None, tint=None, keys=None):
    """prefix 등급(예 "01_") 아이템이 쓰는 머티리얼 인스턴스에 Desat·Tint를 넣는다(부모에 매개변수가 없으면 먼저 더함).
    keys로 일부만 고를 수 있다. 주의: use_pbr_master는 매개변수를 모두 지우므로 그 뒤에는 이 함수를 다시 부른다."""
    MEL = unreal.MaterialEditingLibrary
    done, roots = {}, {}
    for key, rows in item_materials(prefix).items():
        if keys and key not in keys:
            continue
        for r in rows:
            if r["material"] in done or not r["root"]:
                continue
            mi = unreal.load_asset(r["material"])
            if not isinstance(mi, unreal.MaterialInstanceConstant):
                done[r["material"]] = {"skip": "인스턴스가 아님"}
                continue
            if r["root"] not in roots:
                roots[r["root"]] = ensure_color_params(r["root"])["added"]
            if desat is not None:
                MEL.set_material_instance_scalar_parameter_value(mi, "Desat", float(desat))
            if tint is not None:
                MEL.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint[:3], 1.0))
            MEL.update_material_instance(mi)
            EAL.save_loaded_asset(mi)
            done[r["material"]] = {"key": key, "desat": desat, "tint": tint}
    return {"materials": done, "roots_added": roots}


GLOW_MASTER = "/Game/Equipment/_Shared/M_Equip_PBR_Glow"   # 03등급 발광(D-267)
GLOW_KEYS = ("03_OneHandSword", "03_TwoHandSword", "03_Bow", "03_Shield")
# 03 컨셉 G05v2(장식 판금)의 금색. 강도 15 = 2026-11-22 TestLevel 캡처로 정함(3은 낮 조명에서 안 보임, 50은 날이 하얗게 날아감 —
# Saved/MCShots/IT2_glow_*). 던전에서 과하면 apply_grade_glow(params)로 덮어쓴다.
GLOW_DEFAULTS = {"GlowColor": (1.0, 0.62, 0.22), "GlowIntensity": 15.0, "MetalMask": 0.8,
                 "FresnelExp": 3.0, "FresnelBase": 0.25, "PulseSpeed": 0.5, "PulseMin": 0.55,
                 "GoldMask": 0.0}   # 1이면 금색 부분만 빛난다


def ensure_glow_master(rebuild=False):
    """M_Equip_PBR과 같은 그래프(BaseColor·Normal·ORM)에 발광을 더한 부모 머티리얼(D-267). rebuild는 그래프만 다시 만들어 인스턴스 값을 지킨다.
    Emissive = BaseColor × GlowColor × GlowIntensity × lerp(1, 금속도(ORM.B), MetalMask) × (Fresnel^FresnelExp + FresnelBase) × 맥동 × 금색 가중,
    맥동 = lerp(PulseMin, 1, 0.5 + 0.5·sin(2π·Time·PulseSpeed)), 금색 가중 = lerp(1, saturate((BaseColor.R - BaseColor.B - 0.1) × 5), GoldMask)."""
    if EAL.does_asset_exist(GLOW_MASTER) and not rebuild:
        return GLOW_MASTER
    MEL = unreal.MaterialEditingLibrary
    folder, name = GLOW_MASTER.rsplit("/", 1)
    if EAL.does_asset_exist(GLOW_MASTER):
        mat = unreal.load_asset(GLOW_MASTER)
        material_graph.clear(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    MP = unreal.MaterialProperty
    ST = unreal.MaterialSamplerType
    E = unreal

    def node(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    def tex_param(pname, default, sampler, y):
        e = node(E.MaterialExpressionTextureSampleParameter2D, -1400, y)
        e.set_editor_property("parameter_name", pname)
        e.set_editor_property("texture", unreal.load_asset(default))
        e.set_editor_property("sampler_type", sampler)
        return e

    def scalar(pname, value, x, y):
        e = node(E.MaterialExpressionScalarParameter, x, y)
        e.set_editor_property("parameter_name", pname)
        e.set_editor_property("default_value", float(value))
        return e

    def op(cls, a, a_out, b, b_out, x, y):
        e = node(cls, x, y)
        MEL.connect_material_expressions(a, a_out, e, "A")
        MEL.connect_material_expressions(b, b_out, e, "B")
        return e

    d = GLOW_DEFAULTS
    bc = tex_param("BaseColor", "/Engine/EngineMaterials/DefaultDiffuse", ST.SAMPLERTYPE_COLOR, -300)
    nm = tex_param("Normal", "/Engine/EngineMaterials/DefaultNormal", ST.SAMPLERTYPE_NORMAL, 0)
    orm = tex_param("ORM", "/Engine/EngineMaterials/DefaultDiffuse_TC_Masks", ST.SAMPLERTYPE_MASKS, 300)
    MEL.connect_material_property(bc, "RGB", MP.MP_BASE_COLOR)
    MEL.connect_material_property(nm, "RGB", MP.MP_NORMAL)
    MEL.connect_material_property(orm, "R", MP.MP_AMBIENT_OCCLUSION)
    MEL.connect_material_property(orm, "G", MP.MP_ROUGHNESS)
    MEL.connect_material_property(orm, "B", MP.MP_METALLIC)

    color = node(E.MaterialExpressionVectorParameter, -1000, 600)
    color.set_editor_property("parameter_name", "GlowColor")
    color.set_editor_property("default_value", unreal.LinearColor(*d["GlowColor"], 1.0))
    inten = scalar("GlowIntensity", d["GlowIntensity"], -1000, 750)
    # 금속 부분 가중: lerp(1, ORM.B, MetalMask)
    mmask = scalar("MetalMask", d["MetalMask"], -1000, 850)
    lerp_m = node(E.MaterialExpressionLinearInterpolate, -800, 400)
    lerp_m.set_editor_property("const_a", 1.0)
    MEL.connect_material_expressions(orm, "B", lerp_m, "B")
    MEL.connect_material_expressions(mmask, "", lerp_m, "Alpha")
    # 테두리: Fresnel^FresnelExp + FresnelBase
    fexp = scalar("FresnelExp", d["FresnelExp"], -1000, 950)
    fres = node(E.MaterialExpressionFresnel, -800, 950)
    fres.set_editor_property("base_reflect_fraction", 0.0)
    MEL.connect_material_expressions(fexp, "", fres, "ExponentIn")
    fbase = scalar("FresnelBase", d["FresnelBase"], -800, 1100)
    rim = op(E.MaterialExpressionAdd, fres, "", fbase, "", -600, 1000)
    # 맥동: lerp(PulseMin, 1, 0.5 + 0.5·sin(Time·PulseSpeed))
    tm = node(E.MaterialExpressionTime, -1000, 1250)
    pspeed = scalar("PulseSpeed", d["PulseSpeed"], -1000, 1350)
    tsp = op(E.MaterialExpressionMultiply, tm, "", pspeed, "", -800, 1300)
    sine = node(E.MaterialExpressionSine, -650, 1300)
    sine.set_editor_property("period", 1.0)
    MEL.connect_material_expressions(tsp, "", sine, "")
    half = node(E.MaterialExpressionMultiply, -500, 1300)
    half.set_editor_property("const_b", 0.5)
    MEL.connect_material_expressions(sine, "", half, "A")
    shift = node(E.MaterialExpressionAdd, -350, 1300)
    shift.set_editor_property("const_b", 0.5)
    MEL.connect_material_expressions(half, "", shift, "A")
    pmin = scalar("PulseMin", d["PulseMin"], -350, 1450)
    pulse = node(E.MaterialExpressionLinearInterpolate, -200, 1350)
    pulse.set_editor_property("const_b", 1.0)
    MEL.connect_material_expressions(pmin, "", pulse, "A")
    MEL.connect_material_expressions(shift, "", pulse, "Alpha")
    # 곱하기 사슬
    m1 = op(E.MaterialExpressionMultiply, bc, "RGB", color, "", -400, 500)
    m2 = op(E.MaterialExpressionMultiply, m1, "", inten, "", -250, 550)
    m3 = op(E.MaterialExpressionMultiply, m2, "", lerp_m, "", -100, 600)
    m4 = op(E.MaterialExpressionMultiply, m3, "", rim, "", 50, 700)
    m5 = op(E.MaterialExpressionMultiply, m4, "", pulse, "", 200, 800)
    # 금색 가중(03 근위 무기): 강철과 남색은 R이 B보다 크지 않아 빠진다
    warm = op(E.MaterialExpressionSubtract, bc, "R", bc, "B", -1000, 1550)
    over = node(E.MaterialExpressionSubtract, -800, 1550)
    over.set_editor_property("const_b", 0.1)
    MEL.connect_material_expressions(warm, "", over, "A")
    gain = node(E.MaterialExpressionMultiply, -650, 1550)
    gain.set_editor_property("const_b", 5.0)
    MEL.connect_material_expressions(over, "", gain, "A")
    sat = node(E.MaterialExpressionSaturate, -500, 1550)
    MEL.connect_material_expressions(gain, "", sat, "")
    gold = node(E.MaterialExpressionLinearInterpolate, -200, 1550)
    gold.set_editor_property("const_a", 1.0)
    MEL.connect_material_expressions(sat, "", gold, "B")
    MEL.connect_material_expressions(scalar("GoldMask", d["GoldMask"], -350, 1650), "", gold, "Alpha")
    m6 = op(E.MaterialExpressionMultiply, m5, "", gold, "", 350, 900)
    MEL.connect_material_property(m6, "", MP.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat)
    return GLOW_MASTER


def apply_grade_glow(keys=GLOW_KEYS, params=None, rebuild_master=False):
    """M_<키>(머티리얼 인스턴스)의 부모를 M_Equip_PBR_Glow로 바꾼다 — 텍스처 값은 그대로, 발광 파라미터만 지정(D-267).
    params = {이름: 값}(모든 키 공통) 또는 {"<키>": {이름: 값}}(키별)을 섞어 쓸 수 있다. GlowColor는 [r, g, b]."""
    params = params or {}
    MEL = unreal.MaterialEditingLibrary
    master = unreal.load_asset(ensure_glow_master(rebuild_master))
    items = load_items()
    out = {}
    for key in keys:
        it = items[key]
        mi = unreal.load_asset(f"{src_dir(it)}/M_{key}")
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            raise RuntimeError(f"머티리얼 인스턴스가 아님: M_{key}")
        texs = {p: MEL.get_material_instance_texture_parameter_value(mi, p) for p in ("BaseColor", "Normal", "ORM")}
        if any(t is None for t in texs.values()):
            raise RuntimeError(f"텍스처 파라미터 없음: M_{key} {texs}")
        MEL.set_material_instance_parent(mi, master)
        for p, t in texs.items():
            MEL.set_material_instance_texture_parameter_value(mi, p, t)
        vals = dict(GLOW_DEFAULTS)
        vals.update({k: v for k, v in params.items() if not isinstance(v, dict)})
        vals.update(params.get(key, {}))
        for p, v in vals.items():
            if p == "GlowColor":
                MEL.set_material_instance_vector_parameter_value(mi, p, unreal.LinearColor(*v[:3], 1.0))
            else:
                MEL.set_material_instance_scalar_parameter_value(mi, p, float(v))
        MEL.update_material_instance(mi)
        EAL.save_loaded_asset(mi)
        out[key] = {"mi": mi.get_path_name().split(".")[0], "parent": GLOW_MASTER,
                    "textures": {p: t.get_path_name().split(".")[0] for p, t in texs.items()}, "params": vals}
    return out


def use_pbr_master(item_key):
    """M_<Item>(머티리얼 인스턴스)의 부모를 M_Equip_PBR로 바꾸고 BaseColor·Normal·ORM을 지정한다.
    ORM 텍스처는 선형(sRGB 끔)·마스크 압축으로 바꾼다. 반환: 머티리얼 경로.
    주의: 매개변수를 모두 지우므로 01등급 색 보정(Desat 0.4, D-279)도 사라진다 — 01을 다시 하면 eq_color {prefix "01_", desat 0.4}."""
    it = load_items()[item_key]
    dest_dir = src_dir(it)
    mi = unreal.load_asset(f"{dest_dir}/M_{item_key}")
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        raise RuntimeError(f"머티리얼 인스턴스가 아님: M_{item_key}")
    MEL = unreal.MaterialEditingLibrary
    orm = unreal.load_asset(f"{dest_dir}/T_{item_key}_ORM")
    if orm is None:
        raise RuntimeError(f"텍스처 없음: T_{item_key}_ORM")
    orm.set_editor_property("srgb", False)
    orm.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    EAL.save_loaded_asset(orm)
    MEL.set_material_instance_parent(mi, unreal.load_asset(ensure_pbr_master()))
    MEL.clear_all_material_instance_parameters(mi)
    for param, suffix in (("BaseColor", "BaseColor"), ("Normal", "Normal"), ("ORM", "ORM")):
        tex = unreal.load_asset(f"{dest_dir}/T_{item_key}_{suffix}")
        if tex is None:
            raise RuntimeError(f"텍스처 없음: T_{item_key}_{suffix}")
        MEL.set_material_instance_texture_parameter_value(mi, param, tex)
    MEL.update_material_instance(mi)
    EAL.save_loaded_asset(mi)
    return mi.get_path_name().split(".")[0]


def measure(item_path, body, float_cm=3.0, step=3):
    """수치 검사: 몸(키트 Body_Combined) 안으로 들어간 정점 %, 몸에서 float_cm 넘게 뜬 정점 %, 거리 p50/p95.
    (2026-11-05 몸 하나 + 마스킹 — 마스크로 남기는 손목·발목 근처도 보이므로 몸 전체를 기준으로 센다)"""
    bp = profiles.body(body)
    full, fbvh = SP.build_bvh_for_mesh(_dm_skel(bp["leader"]))
    ref, bvh = full, fbvh
    dm = _dm_skel(item_path)
    opt = unreal.GeometryScriptSpatialQueryOptions()
    dm, vids, _ = Q.get_all_vertex_i_ds(dm)
    vids = list(L.convert_index_list_to_array(vids))[::step]
    inside = floating = 0
    dists = []
    for v in vids:
        p, _ = Q.get_vertex_position(dm, v)
        _m, ins, _o = SP.is_point_inside_mesh(ref, bvh, p, opt)
        inside += 1 if ins else 0
        _m, fin, _o = SP.is_point_inside_mesh(full, fbvh, p, opt)
        _m, hit, _o = SP.find_nearest_point_on_mesh(full, fbvh, p, opt)
        d = _dist(p, hit.position)
        dists.append(d)
        floating += 1 if (not fin and d > float_cm) else 0
    dists.sort()
    n = len(vids)
    return {"verts_sampled": n, "tris": _tris(dm), "inside_body%": round(100.0 * inside / n, 1),
            f"float>{float_cm:g}cm%": round(100.0 * floating / n, 1),
            "dist_p50": round(dists[n // 2], 2), "dist_p95": round(dists[int(n * 0.95)], 2)}
