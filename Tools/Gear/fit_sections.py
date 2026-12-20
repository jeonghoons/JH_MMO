"""UE에서 내보낸 원본 정점으로 장화와 의상의 단면 배치 후보를 만든다."""
import argparse
import json
from pathlib import Path

import numpy as np


def sections(points, spec, body):
    x, y, z = points.T
    if np.ptp(z) <= 0 or np.any(np.diff(spec["z"]) <= 0) or np.any(np.diff(spec["height"][0]) <= 0):
        raise ValueError("단면의 높이 순서를 확인하세요.")
    height = np.interp((z - z.min()) / np.ptp(z), *spec["height"])

    def at(values):
        if len(values) != len(spec["z"]):
            raise ValueError("단면 높이와 보정값 개수가 다릅니다.")
        return np.interp(height, spec["z"], values)

    side = x * at(spec["width"]) + np.sign(x) * at(spec["spread"])
    front = (y - at(spec["center"])) * at(spec["depth"]) + at(spec["shift"])
    adjustment = spec.get("adjust", {}).get(body)
    if adjustment:
        side += np.sign(x) * at(adjustment["spread"])
        front += at(adjustment["shift"]) + y * adjustment["depth"]
    return np.column_stack((side, front, height))


def boots(points, triangles, spec, body):
    # 좌우 경계를 가로지르는 면은 연결된 장화이므로 정점을 강제로 나누지 않는다.
    side = np.sign(points[:, 0] - spec["split"])
    if 0 in side or np.any(np.ptp(side[triangles], axis=1)) or set(side) != {-1, 1}:
        raise ValueError("장화 좌우가 붙었거나 분리 기준이 잘못됐습니다.")
    out = np.empty_like(points, dtype=float)
    fit = spec[body]
    if min(fit["x"], fit["width_scale"], fit["height"], fit["length_scale"]) <= 0:
        raise ValueError("장화 좌우 또는 축이 뒤집혔습니다.")
    for sign in (-1, 1):
        pts = points[side == sign]
        ankle = pts[pts[:, 2] > spec["ankle_above"], :2]
        sole = pts[pts[:, 2] < spec["sole_below"], :2]
        if min(len(ankle), len(sole)) < 3 or not np.ptp(pts[:, 2]):
            raise ValueError("밑창과 발목의 높이 범위를 다시 지정하세요.")
        center = ankle.mean(0)
        axis = spec.get("toe", {}).get(str(sign))
        if axis is None:
            values, vectors = np.linalg.eigh(np.cov(sole.T))
            axis = vectors[:, -1]
            reach = (sole - center) @ axis
            if values[-1] <= 1.15 * values[0] or abs(reach.max() + reach.min()) < .1 * np.ptp(reach):
                raise ValueError(f"앞코가 모호합니다. toe에 {sign} 방향 벡터를 지정하세요.")
            axis = axis * np.sign(reach.max() + reach.min())
        else:
            axis = np.array(axis, dtype=float)
            if axis.shape != (2,) or not np.linalg.norm(axis):
                raise ValueError("앞코 방향 오류")
            axis /= np.linalg.norm(axis)
        x, y = ((pts[:, :2] - center) @ np.array([[axis[1], -axis[0]], axis]).T).T
        z = pts[:, 2]
        zz = (z - z.min()) / np.ptp(z) * fit["height"] + spec["ground"]
        yy = y * fit["length_scale"] + fit["y"]
        xx = x * fit["width_scale"] + sign * (fit["x"] + spec["splay"] * np.maximum(yy, 0))
        if np.any(xx * sign <= 0):
            raise ValueError("장화가 반대 발 영역으로 넘어갑니다.")
        out[side == sign] = np.column_stack((xx, yy, zz))
    return out


def prepare(raw, recipe):
    result = {}
    for slot, data in raw.items():
        spec = recipe[slot]
        points = np.asarray(data["points"], dtype=float)
        triangles = np.asarray(data["tri"], dtype=int)
        if not len(triangles) or triangles.min() < 0 or triangles.max() >= len(points):
            raise ValueError("면 인덱스 오류")
        row = result[slot] = {"geometry": data["geometry"]}
        for body in "FM":
            if "feet" in spec:
                placed = boots(points, triangles, spec["feet"], body)
            else:
                placed = sections(points, spec["sections"], body)
            if not np.isfinite(placed).all():
                raise ValueError(f"배치 오류 {slot} {body}")
            row[body] = placed.tolist()
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("raw", "recipe", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    result = prepare(*(json.loads(p.read_text(encoding="utf-8-sig")) for p in (args.raw, args.recipe)))
    with args.output.open("x", encoding="utf-8") as f:
        json.dump(result, f, allow_nan=False)
