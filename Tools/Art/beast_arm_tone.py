# 짐승인(1002) 팔·주먹과 어깨 털의 명암 분리 (GP9)
# 숲 바닥 그림자에서 팔·주먹이 몸과 함께 검게 뭉쳐 보여 공격 손이 읽히지 않았다(2026-12-16 밀린 PIE 묶음).
# 방법: VARCO 리그 GLB의 정점별 뼈 가중치로 UV 마스크를 그리고(아래팔·손 = 밝게, 어깨·위팔 바깥 털 = 조금 어둡게),
#       경계를 흐린 뒤 선형 공간에서 밝기를 곱한다. 원본 텍스처는 따로 보관하고 이 스크립트를 다시 돌려 값만 바꾼다.
# 사용: python -I -X utf8 Tools/Art/beast_arm_tone.py <리그 동작 GLB> <원본 base_color.png> <출력 png> [마스크 확인 png]
import json
import struct
import sys

import numpy as np
from PIL import Image, ImageFilter

# ── 조절 값 ──
ARM_GAIN = 5.0        # 아래팔·손 밝기 배율(선형) — 원본 평균 sRGB 0.23(선형 약 0.04)이라 2배 아래로는 화면에서 차이가 거의 없었음(v1 1.9)
SHOULDER_GAIN = 0.75  # 어깨·위팔 털 밝기 배율(선형)
ARM_CAP_LIN = 0.32    # 팔을 올린 뒤 밝기 상한(선형 휘도, sRGB 약 0.54) — 원래 밝은 황갈색 털이 흰색으로 뜨지 않게(v2에서 표백처럼 보였음)
HAND_GAIN = 8.0       # 손(주먹)만 더 올리는 배율(선형) — 팔 ×5로는 6m 게임 시점의 공격 주먹이 그늘 바닥(화면 휘도 중앙 0.165)과 겹쳤음(gp9-r1, 두 계열 판정)
HAND_CAP_LIN = 0.45   # 손을 올린 뒤 밝기 상한(선형 휘도, sRGB 약 0.70)
HAND_BONES = ("LeftHand", "RightHand")
ARM_BONES = ("LeftForeArm", "LeftHand", "RightForeArm", "RightHand")
SHOULDER_BONES = ("LeftShoulder", "RightShoulder", "LeftArm", "RightArm")
MASK_RES = 1024       # 마스크를 그리는 해상도(텍스처 크기로 늘림)
BLUR_PX = 6           # 마스크 경계 흐림(MASK_RES 기준 픽셀)
GROW_PX = 3           # UV 섬 가장자리 틈을 덮도록 넓히기

_CT = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
_N = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def load_glb(path):
    b = open(path, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + jl])
    o = 20 + jl
    bl = struct.unpack("<I", b[o:o + 4])[0]
    return j, b[o + 8:o + 8 + bl]


def accessor(j, bin_, i):
    a = j["accessors"][i]
    v = j["bufferViews"][a["bufferView"]]
    n = _N[a["type"]]
    fmt = _CT[a["componentType"]]
    size = struct.calcsize(fmt)
    stride = v.get("byteStride", n * size)
    off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    out = np.empty((a["count"], n), dtype=np.float64)
    if stride == n * size:
        out[:] = np.frombuffer(bin_, dtype=np.dtype(fmt).newbyteorder("<"), count=a["count"] * n, offset=off).reshape(-1, n)
    else:
        for k in range(a["count"]):
            out[k] = struct.unpack_from(f"<{n}{fmt}", bin_, off + k * stride)
    if a.get("normalized") and fmt in "BH":
        out /= 255.0 if fmt == "B" else 65535.0
    return out


def bone_weights(j, bin_, prim, names):
    joints = [j["nodes"][k]["name"] for k in j["skins"][0]["joints"]]
    want = [i for i, nm in enumerate(joints) if nm in names]
    J = accessor(j, bin_, prim["attributes"]["JOINTS_0"]).astype(int)
    W = accessor(j, bin_, prim["attributes"]["WEIGHTS_0"])
    return (np.isin(J, want) * W).sum(1)


def raster(uv, tri, val, res):
    """정점 값(val)을 삼각형 안에서 보간해 UV 이미지(res×res, glTF UV는 위가 0)에 그린다."""
    img = np.zeros((res, res), np.float32)
    cov = np.zeros((res, res), bool)
    P = uv * res - 0.5
    for t in tri:
        p = P[t]; v = val[t]
        x0, y0 = np.floor(p.min(0)).astype(int); x1, y1 = np.ceil(p.max(0)).astype(int)
        x0, y0 = max(x0, 0), max(y0, 0); x1, y1 = min(x1, res - 1), min(y1, res - 1)
        if x1 < x0 or y1 < y0:
            continue
        xs, ys = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        (ax, ay), (bx, by), (cx, cy) = p
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-12:
            continue
        l0 = ((by - cy) * (xs - cx) + (cx - bx) * (ys - cy)) / den
        l1 = ((cy - ay) * (xs - cx) + (ax - cx) * (ys - cy)) / den
        l2 = 1 - l0 - l1
        inside = (l0 >= -0.02) & (l1 >= -0.02) & (l2 >= -0.02)
        if not inside.any():
            continue
        f = l0 * v[0] + l1 * v[1] + l2 * v[2]
        sub = img[y0:y1 + 1, x0:x1 + 1]
        sub[inside] = np.maximum(sub[inside], f[inside])
        cov[y0:y1 + 1, x0:x1 + 1] |= inside
    return img, cov


def soften(m, size):
    im = Image.fromarray((np.clip(m, 0, 1) * 255).astype(np.uint8))
    if GROW_PX:
        im = im.filter(ImageFilter.MaxFilter(GROW_PX * 2 + 1))
    im = im.filter(ImageFilter.GaussianBlur(BLUR_PX)).resize((size, size), Image.BILINEAR)
    return np.asarray(im).astype(np.float32) / 255


def to_lin(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def sat(rgb):
    mx = rgb.max(2); mn = rgb.min(2)
    return np.where(mx > 0, (mx - mn) / np.maximum(mx, 1e-6), 0)


def main(glb, src, out, mask_png=None):
    j, bin_ = load_glb(glb)
    prim = j["meshes"][0]["primitives"][0]
    uv = accessor(j, bin_, prim["attributes"]["TEXCOORD_0"])
    tri = accessor(j, bin_, prim["indices"]).astype(int).reshape(-1, 3)
    w_arm = bone_weights(j, bin_, prim, ARM_BONES)
    w_sh = bone_weights(j, bin_, prim, SHOULDER_BONES)
    w_hand = bone_weights(j, bin_, prim, HAND_BONES)
    m_arm, cov = raster(uv, tri, w_arm, MASK_RES)
    m_sh, _ = raster(uv, tri, w_sh, MASK_RES)
    m_hand, _ = raster(uv, tri, w_hand, MASK_RES)

    rgb = np.asarray(Image.open(src).convert("RGB")).astype(np.float32) / 255
    size = rgb.shape[0]
    a = soften(m_arm, size)[..., None]
    s = soften(m_sh, size)[..., None] * (1 - a)       # 겹치면 팔이 우선
    h = soften(m_hand, size)[..., None] * a           # 손은 팔 마스크 안에서만
    lin = to_lin(rgb)
    y = (lin[..., 0] * 0.2126 + lin[..., 1] * 0.7152 + lin[..., 2] * 0.0722)[..., None]
    arm_gain = np.minimum(ARM_GAIN, np.maximum(ARM_CAP_LIN / np.maximum(y, 1e-4), 1.0))   # 이미 밝은 곳은 덜 올림
    hand_gain = np.minimum(HAND_GAIN, np.maximum(HAND_CAP_LIN / np.maximum(y, 1e-4), 1.0))
    arm_part = 1 + (arm_gain - 1) * a
    arm_part = arm_part + (np.maximum(hand_gain, arm_part) - arm_part) * h   # 손 쪽으로 갈수록 손 배율
    gain = arm_part * (1 + (SHOULDER_GAIN - 1) * s)
    res = to_srgb(lin * gain)
    Image.fromarray((res * 255 + 0.5).astype(np.uint8)).save(out)

    # 보고: 영역별 평균 밝기(sRGB 휘도)와 채도 전후
    def lum(c):
        return c[..., 0] * 0.2126 + c[..., 1] * 0.7152 + c[..., 2] * 0.0722
    am = a[..., 0] > 0.5; sm = s[..., 0] > 0.5; hm = h[..., 0] > 0.5
    covs = np.asarray(Image.fromarray(cov.astype(np.uint8) * 255).resize((size, size))) > 0
    rest = covs & ~am & ~sm
    rep = {"vertices": int(len(uv)), "arm_px": int(am.sum()), "shoulder_px": int(sm.sum()),
           "hand_px": int(hm.sum()),
           "lum_before": {"hand": float(lum(rgb)[hm].mean()), "arm": float(lum(rgb)[am].mean()), "shoulder": float(lum(rgb)[sm].mean()), "rest": float(lum(rgb)[rest].mean())},
           "lum_after": {"hand": float(lum(res)[hm].mean()), "arm": float(lum(res)[am].mean()), "shoulder": float(lum(res)[sm].mean()), "rest": float(lum(res)[rest].mean())},
           "sat_before": float(sat(rgb)[covs].mean()), "sat_after": float(sat(res)[covs].mean()),
           "params": {"HAND_GAIN": HAND_GAIN, "HAND_CAP_LIN": HAND_CAP_LIN, "ARM_GAIN": ARM_GAIN, "SHOULDER_GAIN": SHOULDER_GAIN, "ARM_CAP_LIN": ARM_CAP_LIN}}
    print(json.dumps(rep, ensure_ascii=False, indent=1))
    if mask_png:
        vis = np.zeros((MASK_RES, MASK_RES, 3), np.uint8)
        vis[..., 0] = (np.clip(m_arm, 0, 1) * 255).astype(np.uint8)
        vis[..., 1] = (np.clip(m_sh, 0, 1) * 255).astype(np.uint8)
        vis[..., 2] = cov * 60
        Image.fromarray(vis).save(mask_png)


if __name__ == "__main__":
    main(*sys.argv[1:5])
