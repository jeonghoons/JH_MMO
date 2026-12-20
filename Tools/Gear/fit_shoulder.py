"""복수 자세에서 삼각형 변 길이의 변화를 줄인다. 입력은 jm_kit.armor가 내보낸 본별 변환이다."""
import argparse
import json
from pathlib import Path

import numpy as np


def solve(data):
    points = np.array(data["points"], dtype=float)
    weights = data["weights"]
    # 같은 좌표의 UV 경계는 합쳐서 움직인다.
    xyz, first, ids = np.unique(points.round(4), axis=0, return_index=True, return_inverse=True)
    tri = ids.reshape(-1)[np.array(data["tri"])]
    pairs = np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]])
    x, y, z = xyz.T
    active = (abs(x) > 6) & (abs(x) < 36) & (z > 113)
    i, j = np.unique(np.sort(pairs[active[pairs].any(axis=1)], axis=1), axis=0).T
    length = np.linalg.norm(xyz[i] - xyz[j], axis=1)
    valid = length > .12
    i, j, length = i[valid], j[valid], length[valid]
    names = sorted(next(iter(data["poses"].values())))
    base = np.array([[weights[n].get(k, 0.) for k in names] for n in first])
    base /= base.sum(axis=1, keepdims=True)
    # 각 정점의 기존 본만 남겨 반대쪽 팔이나 몸판에 붙는 것을 막는다.
    support = np.argsort(-base, axis=1)[:, :6]
    original = np.take_along_axis(base, support, axis=1)
    original /= original.sum(axis=1, keepdims=True)
    allowed = original > .00001
    transforms = np.array([[pose[k] for k in names] for pose in data["poses"].values()])
    rot = transforms[:, :, 1:] - transforms[:, :, :1]
    targets = np.einsum("bvajc,vj->bvac", rot[:, support], xyz) + transforms[:, support, 0]
    rest = np.einsum("bvac,va->bvc", targets, original)
    delta = targets - rest[:, :, None, :]
    w = original.copy()
    m = np.zeros_like(w)
    second = np.zeros_like(w)
    for step in range(1, 121):
        displacement = np.einsum("bvac,va->bvc", delta, w)
        posed = rest + displacement
        edge = posed[:, i] - posed[:, j]
        dist = np.maximum(np.linalg.norm(edge, axis=2), .01)
        strain = (dist - length) / np.maximum(length, .7) ** 1.5
        force = (strain / dist)[:, :, None] * edge
        grad = displacement * .35
        for f, g in zip(force, grad):
            for dim in range(3):
                g[:, dim] += (np.bincount(i, f[:, dim], len(xyz)) - np.bincount(j, f[:, dim], len(xyz)))
        dw = np.einsum("bvac,bvc->va", delta, grad) + 7. * (w - original)
        dw -= (dw * w).sum(axis=1, keepdims=True)
        m = .9 * m + .1 * dw
        second = .99 * second + .01 * dw ** 2
        w = np.where(allowed, np.maximum(w - (.016 * (1.02 - step / 122)) * m / (np.sqrt(second) + 1e-7), 0), 0)
        w /= np.maximum(w.sum(axis=1, keepdims=True), 1e-9)
        w[~active] = original[~active]
    if not np.isfinite(w).all() or not np.allclose(w.sum(axis=1), 1.0):
        raise ValueError("정규화 실패")
    return [{"p": xyz[v].tolist(), "w": {names[n]: float(q) for n, q in zip(support[v], w[v]) if q > 1e-6}}
            for v in np.flatnonzero(active)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error("출력 경로가 입력과 같습니다.")
    source = json.loads(args.source.read_text(encoding="utf-8"))
    result = solve(source)
    if "geometry" in source:
        result = {"body": source["body"], "geometry": source["geometry"], "rows": result}
    with args.output.open("x", encoding="utf-8") as f:
        json.dump(result, f, allow_nan=False)
