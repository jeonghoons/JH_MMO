"""UE를 띄우지 않고 조합과 잘못된 보정 입력을 검사한다."""
import csv
import sys
import unittest
from itertools import product
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "UEClient/JM/Content/Python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from jm_kit.armor_rules import (SLOTS, catalog, check_export, combinations,
                                 geometry_key, material_warnings, validate_weights)
from fit_sections import boots, sections


class ArmorTests(unittest.TestCase):
    def test_combinations(self):
        with (ROOT / "Common/DataTable/ItemTable.csv").open(encoding="utf-8-sig", newline="") as f:
            sets = catalog(csv.DictReader(f))
        for name, group in sets.items():
            for other in [None, *(v for k, v in sets.items() if k != name)]:
                rows = combinations(group, other)
                first = tuple(group[s] for s in SLOTS)
                second = tuple(other[s] for s in SLOTS) if other else (0,) * len(SLOTS)
                expected = set(product(*zip(first, second)))
                if other:
                    expected -= {first, second}
                self.assertEqual(set(rows), expected)
                self.assertEqual(len(rows), len(expected))
                if not other:
                    self.assertTrue(all(sum(x != y for x, y in zip(a, b)) == 1
                                        for a, b in zip(rows, rows[1:] + rows[:1])))

    def test_scope(self):
        diff = {"items": {"changed": [{"id": "19", "col": "MeshF"}]}, "bodies": {"changed": False}}
        self.assertEqual(len(check_export(diff, {19})), 1)
        with self.assertRaises(ValueError):
            check_export(diff, {18})
        with self.assertRaises(ValueError):
            check_export(diff, {19}, unchanged=True)
        diff["items"]["changed"][0]["col"] = "BonusMaxHp"
        with self.assertRaises(ValueError):
            check_export(diff, {19})
        diff["items"]["changed"].clear()
        diff["bodies"]["changed"] = True
        with self.assertRaises(ValueError):
            check_export(diff, {19})

    def test_weights(self):
        pts = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
        tri = [(0, 1, 2)]
        self.assertNotEqual(geometry_key(pts, tri), geometry_key(pts[::-1], tri))
        self.assertNotEqual(geometry_key(pts, tri), geometry_key(pts, [(2, 1, 0)]))
        for pt, values in [((0, 1, 5), {"arm": 1}), (pts[1], {"other": 1}),
                           (pts[0], {"arm": .6}), (pts[0], {"arm": -1, "spine": 2})]:
            with self.assertRaises(ValueError):
                validate_weights(pts, [{"p": pt, "w": values}], ["arm", "spine"])

    def test_boots(self):
        half = np.array([[2., -1, 0], [2, 3, 0], [3, 3, 0], [2, 0, 3], [3, 0, 3], [2, .1, 3]])
        points = np.vstack((half, half * [-1, 1, 1]))
        spec = dict(split=0, sole_below=1, ankle_above=2, ground=0, splay=0,
                    F=dict(height=10, x=4, y=0, length_scale=1, width_scale=1))
        faces = np.array([[0, 1, 2], [6, 7, 8]])
        placed = boots(points, faces, spec, "F")
        self.assertTrue(np.all(placed[:, 0] * points[:, 0] > 0))
        with self.assertRaises(ValueError):
            boots(points, np.array([[0, 6, 7]]), spec, "F")
        spec["F"]["x"] = -4
        with self.assertRaises(ValueError):
            boots(points, faces, spec, "F")
        spec["F"]["x"] = 4
        points[[0, 6], 1] = -3
        with self.assertRaises(ValueError):
            boots(points, faces, spec, "F")
        spec["toe"] = {"1": [0, 1], "-1": [0, 1]}
        self.assertTrue(np.isfinite(boots(points, faces, spec, "F")).all())

    def test_sections(self):
        with self.assertRaises(ValueError):
            sections(np.array([[0., 1, 0], [0, 2, 1]]),
                     dict(z=[1, 2], height=[[0, 1], [1, 2]], width=[1]), "F")

    def test_material(self):
        msg = "LogMaterial: Warning: /Game/MI_Hand missing usage flag SkeletalMesh!"
        self.assertEqual(material_warnings([msg, "/Game/MI_Hand saved"], ["/Game/MI_Hand"]), [msg])
        self.assertFalse(material_warnings([msg], ["/Game/MI_Boot"]))


if __name__ == "__main__":
    unittest.main()
