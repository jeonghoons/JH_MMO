"""캐릭터 한 명의 부착물 GLB 여러 개의 텍스처를 한 장으로 묶는다(부착물 공용 재질 1개).
사용: python -I -X utf8 attach_atlas.py <출력 접두 경로> <크기> <a.glb> [b.glb ...]
결과: <접두>_BaseColor.png·_Normal.png·_ORM.png, 부착물별 칸 [u0, v0, 크기]를 JSON으로 출력(npc_attach at_merge의 cell).
칸은 정사각형 격자(1개 1×1, 2~4개 2×2, 5~9개 3×3)이고, 노멀 방향은 원본 그대로 두며 UE 쪽 가져오기가 맞춘다."""
import io
import json
import math
import struct
import sys

from PIL import Image

EMPTY = {"BaseColor": (128, 128, 128), "Normal": (128, 128, 255), "ORM": (255, 200, 0)}


def _read_glb(path):
    data = open(path, "rb").read()
    if data[:4] != b"glTF":
        raise ValueError(f"GLB가 아님: {path}")
    size = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + size])
    return doc, data[20 + size + 8:]


def _texture(doc, blob, ref):
    if ref is None:
        return None
    image = doc["images"][doc["textures"][ref["index"]]["source"]]
    view = doc["bufferViews"][image["bufferView"]]
    start = view.get("byteOffset", 0)
    return Image.open(io.BytesIO(blob[start:start + view["byteLength"]])).convert("RGB")


def _maps(path):
    doc, blob = _read_glb(path)
    material = doc["materials"][0]
    pbr = material.get("pbrMetallicRoughness", {})
    return {"BaseColor": _texture(doc, blob, pbr.get("baseColorTexture")),
            "Normal": _texture(doc, blob, material.get("normalTexture")),
            "ORM": _texture(doc, blob, pbr.get("metallicRoughnessTexture"))}


def main():
    prefix, size, paths = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
    grid = math.ceil(math.sqrt(len(paths)))
    cell = size // grid
    sheets = {k: Image.new("RGB", (size, size), c) for k, c in EMPTY.items()}
    cells = {}
    for i, path in enumerate(paths):
        x, y = (i % grid) * cell, (i // grid) * cell
        cells[path] = [x / size, y / size, cell / size]
        for key, image in _maps(path).items():
            if image is None:
                print(f"경고: {path}에 {key}가 없어 기본값을 씀", file=sys.stderr)
                continue
            sheets[key].paste(image.resize((cell, cell), Image.LANCZOS), (x, y))
    for key, sheet in sheets.items():
        sheet.save(f"{prefix}_{key}.png")
    print(json.dumps(cells, ensure_ascii=False, indent=1))


main()
