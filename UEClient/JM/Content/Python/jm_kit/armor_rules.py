"""에디터와 외부 검사에서 공유하는 장비 조합, 출력 범위, 가중치 검사."""
import hashlib
import math
import struct

SLOTS = ('Head', 'Top', 'Bottom', 'Gloves', 'Boots')
WEAPONS = ('Sword', 'Bow', 'TwoHandSword')
APPEARANCE = frozenset((
    'Icon', 'MeshM', 'MeshF', 'StaticMesh', 'AttachSocket', 'AttachM', 'AttachF',
    'Mask', 'HideHair', 'BackSocket', 'BackM', 'BackF', 'HelmetHairM', 'HelmetHairF',
    'SleeveTopId', 'SleeveKeepCm', 'GripOffsets',
))


def catalog(rows):
    """실제 표로 등급별 슬롯을 묶는다. ID 간격이나 등급 순서를 가정하지 않는다."""
    sets = {}
    for row in rows:
        slot = row['Slot']
        if slot == 'Weapon':
            slot = row['WeaponType']
        if slot not in (*SLOTS, *WEAPONS, 'Offhand'):
            continue
        group = sets.setdefault(row['Tier'], {})
        if slot in group:
            raise ValueError(f"슬롯 중복 {row['Tier']} {slot}")
        group[slot] = int(row['Name'])
    return sets


def combinations(group, other=None):
    """한 번에 한 슬롯씩 바꾼다. 두 세트를 섞을 때 양쪽 완전 착용은 제외한다."""
    a = tuple(group[s] for s in SLOTS)
    b = tuple(other[s] for s in SLOTS) if other else (0,) * len(a)
    if any(x == y for x, y in zip(a, b)):
        raise ValueError('두 세트의 슬롯이 겹칩니다.')
    full = (1 << len(a)) - 1
    rows = []
    for n in range(full + 1):
        mask = n ^ (n >> 1)
        if other and mask in (0, full):
            continue
        rows.append(tuple(y if mask & (1 << i) else x for i, (x, y) in enumerate(zip(a, b))))
    if len(set(rows)) != (full - 1 if other else full + 1):
        raise ValueError('착용 조합 중복 또는 누락')
    return rows


def check_export(diff, allowed, unchanged=False):
    changes = diff['items']['changed']
    rejected = [c for c in changes if int(c['id']) not in allowed or c['col'] not in APPEARANCE]
    if diff['bodies']['changed'] or rejected or (unchanged and changes):
        raise ValueError(f"허용 밖 표 변경 body={diff['bodies']['changed']} {(rejected or changes)[:3]}")
    return changes


def geometry_key(points, triangles):
    """동일 좌표라도 정점 순서나 연결이 달라지면 가중치를 다시 구한다."""
    digest = hashlib.sha256()
    for pt in points:
        digest.update(struct.pack('<3q', *(round(v * 10000) for v in pt)))
    digest.update(b'/')
    for tri in triangles:
        digest.update(struct.pack('<3I', *tri))
    return digest.hexdigest()


def validate_weights(points, rows, names):
    available = {tuple(round(x, 4) for x in pt) for pt in points}
    data = {}
    for row in rows:
        pt, ws = tuple(row['p']), row['w']
        if pt not in available or not 1 <= len(ws) <= 6 or not set(ws).issubset(names):
            raise ValueError(f'가중치 기준 메시 또는 본 불일치 {pt}')
        if not all(math.isfinite(x) and x >= 0 for x in ws.values()) or not math.isclose(
                sum(ws.values()), 1., abs_tol=1e-4):
            raise ValueError(f'가중치 범위 오류 {pt}')
        if pt in data and data[pt] != ws:
            raise ValueError(f'같은 좌표에 다른 가중치 {pt}')
        data[pt] = ws
    if not data:
        raise ValueError('빈 어깨 가중치')
    return data


def material_warnings(lines, packages):
    """새 세션 로그에서 대상 메시와 재질에 한정해 저장 누락을 찾는다."""
    paths = tuple(p.lower() for p in packages)
    issues = ("missing usage flag", "default material will be used", "was automatically set",
              "automatically set usage", "failed to save", "could not be saved",
              "failed to compile material", "busedwithskeletalmesh")
    return [line.strip() for line in lines if any(key in line.lower() for key in issues)
            and any(path in line.lower() for path in paths)]
