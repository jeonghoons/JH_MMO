"""남녀별 착용 기준본을 게임용 밀도로 줄이고 같은 동작에서 어깨 가중치를 검사한다."""
import json
import math
from pathlib import Path
import unreal as u
from .armor_rules import geometry_key, validate_weights
from . import garment as g, posed as p, skeleton_check as sk


def _ramp(a, b, x):
    t = min(1., max(0., (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


def _shoulder(dm, radius, amount):
    # 같은 판의 UV 경계 양쪽에 같은 가중치를 주되, 몸판과 소매 사이를 가로질러 평균하지 않는다.
    positions = p._verts(dm)
    cells, weights = {}, {}
    for v, pt in positions.items():
        x, _, z = pt
        if abs(x) > 43 or z < 100:
            continue
        cells.setdefault(tuple(math.floor(q / radius) for q in pt), []).append(v)
        _, ws, _ = g.BW.get_vertex_bone_weights(dm, v)
        weights[v] = {w.bone_index: w.weight for w in ws if w.weight > 0}
    for v, old in weights.items():
        x, y, z = positions[v]
        strength = amount * _ramp(5, 13, abs(x)) * _ramp(40, 30, abs(x)) * _ramp(110, 130, z)
        if strength <= 0:
            continue
        i, j, k = (math.floor(q / radius) for q in positions[v])
        avg, total = {}, 0.
        for a in range(i - 1, i + 2):
            for b in range(j - 1, j + 2):
                for c in range(k - 1, k + 2):
                    for n in cells.get((a, b, c), ()):
                        xx, yy, zz = positions[n]
                        d = math.dist(positions[n], (xx, yy, zz))
                        if d >= radius or x * xx < 0:
                            continue
                        if min(z, zz) < 130 and (abs(x) - 18) * (abs(xx) - 18) < 0:
                            continue
                        w = (1 - (d / radius) ** 2) ** 2
                        total += w
                        for bone, value in weights[n].items():
                            avg[bone] = avg.get(bone, 0.) + value * w
        mixed = {bone: (1 - strength) * old.get(bone, 0.) + strength * value / total
                 for bone, value in avg.items()}
        keep = sorted(mixed.items(), key=lambda pair: -pair[1])[:6]
        norm = sum(w for _, w in keep)
        ws = []
        for bone, w in keep:
            entry = u.GeometryScriptBoneWeight()
            entry.bone_index = bone
            entry.weight = w / norm
            ws.append(entry)
        g._set_weights(dm, v, ws)


def reduce_fitted(source, body, slot, budget, shoulder=None):
    """이미 체형에 맞춘 기준본에서 감축한다. 손가락 사이의 가중치는 원본에서 가져온다."""
    if budget <= 0 or not sk.check(source, body, slot)['ok']:
        raise ValueError(source)
    opt = u.GeometryScriptSimplifyMeshOptions()
    opt.method = type(opt.method).ATTRIBUTE_AWARE_V2
    opt.allow_seam_smoothing = False
    opt.tex_coord_attribute_weight = 3.
    dm = g.SIM.apply_simplify_to_triangle_count(g._dm_skel(source), budget, opt)
    dm = u.GeometryScript_MeshRepair.compact_mesh(dm)
    if slot != 'gloves':
        skin = g._dm_skel(g.profiles.body(body)['leader'])
        skin, tree = g.SP.build_bvh_for_mesh(skin)
        dm, _ = g._push_out(dm, skin, tree, 8., .18, .15)
    dm = g._transfer(g._dm_skel(source), dm)
    if slot == 'top' and shoulder:
        _shoulder(dm, **shoulder)
    u.GeometryScript_Normals.recompute_normals(dm, u.GeometryScriptCalculateNormalsOptions())
    u.GeometryScript_Normals.compute_tangents(dm, u.GeometryScriptTangentsOptions())
    return dm


def measure_shoulder(path, body, poses):
    """측정 전용 액터만 만들고 호출이 끝나면 정리한다."""
    import uuid
    prefix = 'ArmorProbe_' + uuid.uuid4().hex
    try:
        rec = p.rig(prefix, body, {'top': path})
        results = {}
        for pose in poses:
            p.pose(prefix, pose)
            results[pose] = p.measure_top(rec)
        return results
    finally:
        p.clear(prefix)


def build_fitted(item, body, overwrite=False):
    """승인한 기준본과 게임용 재질에서 해당 체형의 표시 메시와 LOD를 다시 만든다."""
    fit = item['fit']
    src = fit['fitted'].format(body=body)
    target = g.out_path(item, body)
    material = u.load_asset(fit['material'].format(body=body))
    if src == target or not material or '/_Preview/' in material.get_path_name():
        raise ValueError(target)
    exists = g.EAL.does_asset_exist(target)
    if exists and not overwrite:
        raise FileExistsError(target)
    dm = reduce_fitted(src, body, item['slot'], fit['target_tris'], fit.get('shoulder'))
    opt = u.GeometryScriptCopyMeshToAssetOptions()
    opt.set_editor_property('replace_materials', True)
    opt.set_editor_property('new_materials', [material])
    opt.set_editor_property('new_material_slot_names', ['Armor'])
    if fit.get('pose_weights'):
        import uuid
        folder = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).parents[1]
        path = folder / fit['pose_weights'].format(body=body)
        weights = json.loads(path.read_text(encoding='utf-8'))
        if isinstance(weights, dict) and weights['body'] != body:
            raise ValueError('어깨 가중치의 체형이 다릅니다.')
        # 스켈레탈 메시로 변환할 때 정점 순서와 정밀도가 달라진다. 출력 전에 같은 변환을 거친 후보를 검사한다.
        scratch = '/Game/Equipment/_Preview/SK_Weights_' + uuid.uuid4().hex
        probe = g.EAL.duplicate_asset(src, scratch)
        if not probe:
            raise RuntimeError(scratch)
        try:
            _, result = g.A.copy_mesh_to_skeletal_mesh(dm, probe, opt, u.GeometryScriptMeshWriteLOD())
            if result != u.GeometryScriptOutcomePins.SUCCESS:
                raise RuntimeError(f'가중치 기준본 생성 실패 {src}')
            dm = apply_weights(g._dm_skel(scratch), weights)
        finally:
            if not g.EAL.delete_asset(scratch):
                raise RuntimeError(f'임시 가중치 후보 정리 실패 {scratch}')
    if not exists:
        g.EAL.make_directory(target.rsplit('/', 1)[0])
    mesh = u.load_asset(target) if exists else g.EAL.duplicate_asset(src, target)
    if not mesh:
        raise RuntimeError(target)
    _, result = g.A.copy_mesh_to_skeletal_mesh(dm, mesh, opt, u.GeometryScriptMeshWriteLOD())
    if result != u.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(f'형상 교체 실패 {target}')
    mesh.set_editor_property('physics_asset', None)
    check = sk.check(target, body, item['slot'])
    if not check['ok']:
        raise RuntimeError(str(check))
    ss = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
    if not ss.regenerate_lod(mesh, 3, True, False) or ss.get_lod_count(mesh) != 3:
        raise RuntimeError(f'LOD 생성 실패 {target}')
    if not g.EAL.save_loaded_asset(mesh, False):
        raise RuntimeError(f'저장 실패 {target}')
    return {'path': target, 'tri': g._tris(g._dm_skel(target)), 'skeleton_ok': True,
            'lod_count': ss.get_lod_count(mesh)}

def export_poses(path, body, poses, output):
    """정점 순서와 참조 본을 유지한 메시에서 외부 수치 계산에 필요한 변환만 내보낸다."""
    import uuid
    prefix = 'ArmorProbe_' + uuid.uuid4().hex
    dm = g._dm_skel(path)
    names, _ = g._bone_names(dm)
    points = p._verts(dm)
    if list(points) != list(range(len(points))):
        raise ValueError('정점 번호를 먼저 정리해야 합니다.')
    weights = []
    for v in points:
        _, ws, _ = g.BW.get_vertex_bone_weights(dm, v)
        weights.append({names[q.bone_index]: q.weight for q in ws if q.weight > 0})
    data = {'points': list(points.values()), 'weights': weights, 'tri': list(p._tris(dm).values()), 'poses': {}}
    data.update(body=body, geometry=geometry_key(data['points'], data['tri']))
    basis = [(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)]
    try:
        rec = p.rig(prefix, body, {'top': path})
        component = rec['skel']['top']

        def bone(name):
            return component.get_socket_transform(name, p.RTS_COMPONENT)

        used = {name for row in weights for name in row}
        inverse = {n: u.MathLibrary.invert_transform(bone(n)) for n in used}
        for pose in poses:
            p.pose(prefix, pose)
            transforms = {n: u.MathLibrary.compose_transforms(inverse[n], bone(n)) for n in used}
            data['poses'][pose] = {n: [p._xf(t, pt) for pt in basis] for n, t in transforms.items()}
        Path(output).write_text(json.dumps(data), encoding='utf-8')
    finally:
        p.clear(prefix)


def apply_weights(dm, rows):
    names, _ = g._bone_names(dm)
    points = p._verts(dm)
    if isinstance(rows, dict):
        if rows['geometry'] != geometry_key(points.values(), p._tris(dm).values()):
            raise ValueError('기준 메시의 정점 순서 또는 면이 달라졌습니다.')
        rows = rows['rows']
    data = validate_weights(points.values(), rows, names)
    for v, pos in points.items():
        key = tuple(round(a, 4) for a in pos)
        if key not in data:
            continue
        ws = []
        for name, value in data[key].items():
            w = u.GeometryScriptBoneWeight()
            w.bone_index = names.index(name)
            w.weight = value
            ws.append(w)
        g._set_weights(dm, v, ws)
    return dm
