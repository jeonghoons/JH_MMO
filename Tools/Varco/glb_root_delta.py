"""VARCO 동작 GLB에서 `Root` 노드 이동을 뽑아 UE 축·cm의 차이(쉰 자세 기준)로 저장한다(GP1, 2026-12-15).

VARCO 리깅 뼈대는 Root(뼈 아님) → Hips(또는 spine) 구조이고 몸 전체 이동은 Root에만 있다. UE FBX 가져오기는 Root를
뼈로 받지 않아 이 이동을 버린다 → jm_kit.monster `mn_root_fix`가 이 파일을 읽어 UE 뿌리 뼈 위치 키에 더한다.
축 대응: UE (X, Y, Z) = GLB (x, z, y) × 100 (짐승인 손·머리 위치로 확인).

사용: python -I -X utf8 glb_root_delta.py <동작.glb> <출력.json> [배율]   (출력을 - 로 주면 표준 출력)
배율 = mn_import에 준 scale(기본 1). 메시와 동작을 키워 가져왔으면 이동도 같은 만큼 커야 한다.
"""
import json
import struct
import sys


def load(p):
    b = open(p, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + jl])
    o = 20 + jl
    bl = struct.unpack("<I", b[o:o + 4])[0]
    return j, b[o + 8:o + 8 + bl]


def acc(j, bin_, i):
    a = j["accessors"][i]
    v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]
    off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    vals = struct.unpack_from(f"<{a['count'] * n}f", bin_, off)
    return [list(vals[k * n:(k + 1) * n]) for k in range(a["count"])]


def main(src, out, scale=1.0):
    j, b = load(src)
    nodes = j["nodes"]
    root = [i for i, n in enumerate(nodes) if n.get("name", "").lower() == "root"]
    if not root:
        raise SystemExit("Root 노드 없음")
    ri = root[0]
    rest = nodes[ri].get("translation", [0, 0, 0])
    an = j["animations"][0]
    ch = [c for c in an["channels"] if c["target"]["node"] == ri]
    if any(c["target"]["path"] == "rotation" for c in ch):
        print("경고: Root에 회전 키가 있음 — 이동만 옮기므로 결과를 눈으로 확인할 것")
    tr = [c for c in ch if c["target"]["path"] == "translation"]
    if not tr:
        times, deltas = [0.0], [[0.0, 0.0, 0.0]]
    else:
        s = an["samplers"][tr[0]["sampler"]]
        if s.get("interpolation", "LINEAR") != "LINEAR":
            # 적용기(jm_kit.monster.root_fix)는 선형 보간만 한다 — STEP·CUBICSPLINE은 값 배열 모양부터 다름(Astra 검토 2026-12-15)
            raise SystemExit(f"지원하지 않는 보간 {s['interpolation']} — LINEAR만 지원")
        times = [t[0] for t in acc(j, b, s["input"])]
        deltas = [[(v[i] - rest[i]) * 100 * scale for i in (0, 2, 1)] for v in acc(j, b, s["output"])]
    data = {"times": times, "deltas": deltas}
    if out == "-":
        # 표준 출력: JSON만 내보내고 요약은 stderr로(파이프로 받는 쪽이 JSON만 읽게)
        json.dump(data, sys.stdout)
        sys.stdout.write("\n")
        log = sys.stderr
    else:
        with open(out, "w", encoding="utf-8") as f:
            json.dump(data, f)
        log = sys.stdout
    zs = [d[2] for d in deltas]
    print(f"{src}: keys {len(times)}, len {times[-1]:.3f}s, dZ {min(zs):.1f}~{max(zs):.1f}cm, "
          f"end {[round(v, 1) for v in deltas[-1]]}", file=log)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 1.0)
