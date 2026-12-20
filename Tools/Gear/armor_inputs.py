"""저장소 루트 기준으로 제작 원본, 게임용 경로와 누락된 외부 입력을 읽기 전용으로 확인한다."""
import argparse
import csv
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONTENT = ROOT / "UEClient/JM/Content"
KIT = CONTENT / "Python/jm_kit"
sys.path.insert(0, str(KIT.parent))
from jm_kit.armor_rules import SLOTS, catalog, material_warnings


def inspect_set(prefix, source=None):
    with (ROOT / "Common/DataTable/ItemTable.csv").open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    groups = catalog(rows)
    items = json.loads((KIT / "items.json").read_text(encoding="utf8"))
    tracked = set(subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0"))
    changed = set(subprocess.check_output(["git", "diff", "--name-only", "-z", "HEAD", "--", "SourceArt",
                                           "UEClient/JM/Content", "Common/DataTable"], cwd=ROOT,
                                          stderr=subprocess.DEVNULL).decode().split("\0"))
    files = {}
    mismatches = []

    def check(role, path):
        if not path:
            return
        if str(path).startswith("/Game/"):
            path = CONTENT / (path[6:].split(".")[0] + ".uasset")
        else:
            path = ROOT / path
        name = path.relative_to(ROOT).as_posix()
        state = "missing" if not path.is_file() else "tracked" if name in tracked else "local"
        if state == "tracked" and name in changed:
            state = "modified"
        files[name] = dict(role=role, state=state)

    check("제작 설정", KIT / "items.json")
    check("체형 설정", KIT / "kit_profiles.json")
    check("공유 표", "Common/DataTable/ItemTable.csv")
    check("게임 표", "/Game/Data/DT_ItemTable")
    profiles = json.loads((KIT / "kit_profiles.json").read_text(encoding="utf8"))
    for profile in profiles["bodies"].values():
        check("외부 체형", profile["leader"])
    # 일부 등급은 다른 등급의 하의와 장화 등을 공유한다. 표의 실제 메시로 찾는다.
    by_mesh = {it["out"].format(body="M", body_dir="Male"): name for name, it in items.items()
               if isinstance(it, dict) and "out" in it and not it.get("archived")}
    tier = None
    for slot in SLOTS:
        key = prefix + "_" + slot
        if key not in items and tier:
            row = next(r for r in rows if int(r["Name"]) == groups[tier][slot])
            key = by_mesh.get(row["MeshM"].split(".")[0], key)
        if key not in items:
            raise ValueError(f"제작 설정에 없는 장비입니다. {key}")
        it = items[key]
        match = [r for r in rows if r["Slot"] == slot and (not tier or r["Tier"] == tier) and
                 (int(r["Name"]) == it["row_id"] if "row_id" in it else
                  r["StaticMesh" if slot == "Head" else "MeshM"].split(".")[0] ==
                  it.get("out", it.get("source", "")).format(body="M", body_dir="Male"))]
        if len(match) != 1:
            raise ValueError(f"장비 표의 연결을 확인하세요. {key}")
        row = match[0]
        tier = tier or row["Tier"]
        if groups[tier][slot] != int(row["Name"]):
            raise ValueError(key)
        check("아이콘", row["Icon"])
        check("원본", it.get("source"))
        check("외부 FBX", it.get("varco", {}).get("fbx"))
        fit = it.get("fit", {})
        for body, folder in (("M", "Male"), ("F", "Female")):
            out = it.get("out", it.get("source", "")).format(body=body, body_dir=folder)
            check("게임 메시", out)
            if out != row["StaticMesh" if slot == "Head" else "Mesh" + body].split(".")[0]:
                mismatches.append(key + "/" + body)
            for prop in ("fitted", "pose_weights", "material"):
                check(prop, fit.get(prop, "").format(body=body))
            check("전용 헤어", it.get("helmet_hair", {}).get(body))
    if source:
        folder = ROOT / "SourceArt" / source
        recipe = folder / "Fitting.json"
        check("보정 입력", recipe)
        if recipe.is_file():
            config = json.loads(recipe.read_text(encoding="utf8"))
            for spec in config.values():
                check("가져온 원본", items[spec["source"]]["source"])
            options = config.get("gloves", {}).get("style_options", {})
            for part in ("band", "panel", "leather_src", "stripe"):
                if part in options:
                    check("장갑 무늬", ROOT / "SourceArt/Patterns" / options[part])
        manifest = folder / (source + ".json")
        if manifest.exists():
            check("생성 설정", manifest)
            for part in json.loads(manifest.read_text(encoding="utf8"))["parts"].values():
                check("원화", part.get("concept"))
                if part.get("source", "").startswith("/Game/"):
                    check("가져온 원본", part["source"])
                    for texture in ("base_color", "normal", "orm"):
                        check("원본 텍스처", part["source"].rsplit("/", 1)[0] + "/" + texture)
    return dict(tier=tier, ids=groups[tier], files=files, mismatch=mismatches)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix")
    parser.add_argument("--source")
    parser.add_argument("--log", type=Path, help="새 UE 세션의 종료된 게임 착용 시험 로그")
    args = parser.parse_args()
    report = inspect_set(args.prefix, args.source)
    if args.log:
        packages = ["/Game/" + name.split("/Content/")[1].removesuffix(".uasset")
                    for name, info in report["files"].items() if info["role"] in ("게임 메시", "material")]
        with args.log.open(encoding="utf-8-sig", errors="replace") as f:
            report["warnings"] = material_warnings(f, packages)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    sys.exit(int(bool(report["mismatch"] or report.get("warnings")) or any(v["state"] == "missing" and v["role"] != "외부 FBX"
                                                  for v in report["files"].values())))
