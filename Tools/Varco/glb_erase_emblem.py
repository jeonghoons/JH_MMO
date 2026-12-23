"""GLB 모델의 한 상자 안에서 금색 문양만 둘레 천 색으로 덮은 BaseColor를 만든다(옷·소품에 잘못 들어간 문양 지우기).
사용: python -X utf8 glb_erase_emblem.py <glb> <basecolor.png> <출력.png> x0,y0,z0 x1,y1,z1 [<orm.png> <orm 출력.png>]
ORM을 함께 주면 같은 자리의 금속성·거칠기도 둘레 천 값으로 덮는다(색만 지우면 은색으로 반짝인다).
상자는 GLB 좌표(Y가 위)다. 상자를 주지 않으면 모델의 크기만 알려 준다."""
import json
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

TYPES = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def _read(path):
    data = open(path, "rb").read()
    size = struct.unpack_from("<I", data, 12)[0]
    doc, blob = json.loads(data[20:20 + size]), data[20 + size + 8:]

    def accessor(i):
        a = doc["accessors"][i]
        view = doc["bufferViews"][a["bufferView"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        n = WIDTH[a["type"]]
        return np.frombuffer(blob, TYPES[a["componentType"]], a["count"] * n, start).reshape(-1, n)

    prim = doc["meshes"][0]["primitives"][0]
    at = prim["attributes"]
    return accessor(at["POSITION"]), accessor(at["TEXCOORD_0"]), accessor(prim["indices"]).reshape(-1, 3)


def _erase(image, uv, tris):
    mask = Image.new("L", image.size, 0)
    draw = ImageDraw.Draw(mask)
    size = np.array(image.size)
    for t in tris:
        draw.polygon([tuple(p) for p in uv[t] % 1.0 * size], fill=255)
    inside = np.array(mask) > 0
    px = np.array(image.convert("RGB")).astype(int)
    gold = inside & (px[..., 0] > px[..., 2] + 8)          # 금색은 붉은 값이 푸른 값보다 크다
    cloth = inside & (px[..., 2] > px[..., 0] + 20)
    color = np.median(px[cloth], axis=0)
    # 문양 둘레의 섞인 색까지 덮는다
    wide = np.array(Image.fromarray((gold * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(9))) > 0
    px[wide & inside] = color
    return Image.fromarray(px.astype(np.uint8)), wide & inside, cloth


def _cover(path, out, erased, cloth):
    image = Image.open(path).convert("RGB")
    size = image.size
    fit = lambda m: np.array(Image.fromarray((m * 255).astype(np.uint8)).resize(size, Image.NEAREST)) > 0
    px = np.array(image)
    px[fit(erased)] = np.median(px[fit(cloth & ~erased)], axis=0)
    Image.fromarray(px).save(out)


def main():
    pos, uv, tris = _read(sys.argv[1])
    if len(sys.argv) < 5:
        print("min", pos.min(0), "max", pos.max(0))
        return
    lo, hi = (np.array([float(v) for v in a.split(",")]) for a in sys.argv[4:6])
    center = pos[tris].mean(1)
    chosen = tris[((center >= lo) & (center <= hi)).all(1)]
    out, erased, cloth = _erase(Image.open(sys.argv[2]), uv, chosen)
    out.save(sys.argv[3])
    if len(sys.argv) > 7:
        _cover(sys.argv[6], sys.argv[7], erased, cloth)
    print(f"삼각형 {len(chosen)}, 덮은 픽셀 {int(erased.sum())}")


main()
