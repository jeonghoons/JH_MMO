"""에디터 화면을 PNG 파일로 저장한다(base64 이미지가 대화에 들어오지 않게). Pillow가 필요하다.

사용: python Tools/Editor/shot.py <out.png> <x_cm> <y_cm> <z_cm> <pitch> <yaw> [최대 너비=1280] [대기초=0]
      python Tools/Editor/shot.py <out.png> editor      (에디터 창 전체)
"""
import base64
import io
import json
import sys
import time

from PIL import Image

from mcp_client import McpClient

APP_TOOLSET = "EditorToolset.EditorAppToolset"
EDITOR_MAX_WIDTH = 1400


def _find_image(obj):
    """결과 어디에 있든 base64 이미지 글자를 찾는다."""
    if isinstance(obj, str) and obj.startswith("{"):
        try:
            obj = json.loads(obj)
        except ValueError:
            return None
    if isinstance(obj, dict):
        if isinstance(obj.get("data"), str) and (obj.get("type") == "image" or "mimeType" in obj):
            return obj["data"]
        image = obj.get("image")
        if isinstance(image, dict) and image.get("data"):
            return image["data"]
        obj = list(obj.values())
    if isinstance(obj, list):
        for value in obj:
            found = _find_image(value)
            if found:
                return found
    return None


def _save(result, out, max_width):
    data = _find_image(result)
    if not data:
        raise RuntimeError("이미지 없음: " + json.dumps(result, ensure_ascii=False)[:600])
    image = Image.open(io.BytesIO(base64.b64decode(data))).convert("RGB")
    full_size = image.size
    if image.width > max_width:
        image = image.resize((max_width, int(image.height * max_width / image.width)), Image.LANCZOS)
    image.save(out)
    print("OK", out, "원본", full_size, "저장", image.size)


def main():
    out = sys.argv[1]
    client = McpClient("shot")
    if sys.argv[2] == "editor":
        _save(client.call_tool(APP_TOOLSET, "CaptureEditorImage", {}), out, EDITOR_MAX_WIDTH)
        return
    x, y, z, pitch, yaw = (float(v) for v in sys.argv[2:7])
    max_width = int(sys.argv[7]) if len(sys.argv) > 7 else 1280
    wait = float(sys.argv[8]) if len(sys.argv) > 8 else 0.0
    transform = {"location": {"x": x, "y": y, "z": z}, "rotation": {"pitch": pitch, "yaw": yaw, "roll": 0.0}, "scale": {"x": 1.0, "y": 1.0, "z": 1.0}}
    if wait > 0:
        # 풀(Landscape Grass)은 실제 뷰포트 카메라 주변에 여러 프레임에 걸쳐 생기므로 카메라를 먼저 옮기고 기다린다
        client.call_tool(APP_TOOLSET, "SetCameraTransform", {"transform": transform})
        time.sleep(wait)
    annotations = {"gridSpacing": 0.0, "gridExtent": 0.0, "gridHeight": 0.0, "maxLabelDistance": 0.0, "classFilter": {"refPath": "/Script/Engine.Actor"}, "maxLabels": 0}
    _save(client.call_tool(APP_TOOLSET, "CaptureViewport", {"captureTransform": transform, "annotations": annotations, "bShowUI": False}), out, max_width)


if __name__ == "__main__":
    main()
