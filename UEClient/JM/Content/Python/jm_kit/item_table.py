"""ItemTable.csv 외형 열 + BodyTable.csv 생성(MC4.1, DECISIONS 2026-11-07).

- ItemTable: 서버 열·기존 클라 열은 그대로 두고 외형 열만 다시 쓴다.
  AttachSocket·AttachM·AttachF = 머리·무기의 부착 본과 체형별 상대 변환(garment.static_attachment 계산 결과 — 투구 배율은 체형별 머리 상자 기준이라 런타임에 계산하지 않음),
  Mask = 몸 마스크 파라미터(kit_profiles.json 슬롯 기본값 + items.json 아이템 mask), HideHair = attach.hide_parts에 hair가 있으면 1.
  row_id가 지정된 외형은 슬롯과 행을 검증한 뒤 메시 경로도 갱신한다. 나머지는 기존 메시로 찾는다.
  Slot이 None인 행은 빈 외형 열만 기본값으로 채운다.
- BodyTable: kit_profiles.json bodies → Name 1(M)·2(F), Leader·Eyes·Teeth·Hair·BodyMaterial(MI_Body_<M|F>)·AnimClass,
  kit_profiles.json montages(hit·death, 공용 1벌) → HitMontage·DeathMontage(MC4.2, DECISIONS 2026-11-08). 비면 빈 칸.

예)
  import importlib, jm_kit.item_table as it; importlib.reload(it)
  it.export(write=False)   # 바뀔 값만 확인
  it.export()              # CSV 쓰기 → DataTableReimportTools.reimport_csv("/Game/Data/DT_ItemTable")
"""
import csv
import io
import os

import unreal

from . import body_mask, garment, profiles

CSV_DIR = os.path.normpath(os.path.join(unreal.Paths.project_dir(), "../../Common/DataTable"))
ITEM_COLS = ["AttachSocket", "AttachM", "AttachF", "Mask", "HideHair", "BackSocket", "BackM", "BackF",
             "HelmetHairM", "HelmetHairF", "SleeveTopId", "SleeveKeepCm", "GripOffsets"]
BODY_COLS = ["Name", "Leader", "Eyes", "Teeth", "Hair", "BodyMaterial", "AnimClass", "HitMontage", "DeathMontage"]
BODY_IDS = {"M": 1, "F": 2}   # = Protocol PlayerType MALE/FEMALE
ANIM_CLASS = "/Game/Character/Mannequin/Anims/ABP_PlayerBase.ABP_PlayerBase_C"   # 플레이어 공용 AnimBP(DECISIONS 2026-11-07)


def _obj(path):
    """/Game/A/B → /Game/A/B.B (CSV 소프트 경로 형식). 빈 값은 그대로."""
    if not path:
        return ""
    return path if "." in path.rsplit("/", 1)[-1] else f"{path}.{path.rsplit('/', 1)[-1]}"


def _pkg(path):
    return path.split(".", 1)[0] if path else ""


def _mask_text(params):
    vals = {n: float(params.get(n, 8.0 if n.endswith("KeepCm") else 0.0)) for n in body_mask.PARAMS}
    return "(" + ",".join(f"{n}={v:.6f}" for n, v in vals.items()) + ")"


def _identity_text():
    return unreal.Transform().export_text()


def _read(path):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    bom = text.startswith("﻿")
    rows = list(csv.reader(io.StringIO(text.lstrip("﻿"))))
    eol = "\r\n" if "\r\n" in text else "\n"
    return rows[0], rows[1:], bom, eol


def _write(path, header, rows, bom=False, eol="\n"):
    buf = io.StringIO()
    w = csv.writer(buf, lineterminator=eol)
    w.writerow(header)
    w.writerows(rows)
    with open(path, "w", encoding="utf-8-sig" if bom else "utf-8", newline="") as f:
        f.write(buf.getvalue())


def _item_by_mesh():
    """메시 패키지 경로 → items.json 키."""
    out = {}
    for key, it in garment.load_items().items():
        if "out" in it:
            out[garment.out_path(it, "M")] = key
        else:
            out[it["source"]] = key
    return out


def _hand_transform(delta):
    x, y, z = delta.get("loc", [0, 0, 0])
    roll, pitch, yaw = delta.get("rot", [0, 0, 0])
    return unreal.Transform(location=unreal.Vector(x, y, z),
                            rotation=unreal.Rotator(roll, pitch, yaw)).export_text()


def _combined_values(it, slots):
    hair = it.get("helmet_hair", {})
    sleeve = it.get("sleeve", {})
    grips = it.get("grip_offsets", {})
    if hair and (it["slot"] != "head" or set(hair) != {"M", "F"}):
        raise ValueError("투구 전용 헤어는 남녀 모두 지정해야 합니다.")
    if (sleeve or grips) and it["slot"] != "gloves":
        raise ValueError("손목과 파지 보정은 장갑에 지정해야 합니다.")
    if sleeve and (slots.get(str(sleeve["top"])) != "Top" or sleeve["keep_cm"] < 0):
        raise ValueError(sleeve)
    offsets = []
    for weapon_id, pair in grips.items():
        if slots.get(weapon_id) != "Weapon" or not set(pair) <= {"M", "F"}:
            raise ValueError(weapon_id)
        offsets.append(f"(WeaponId={weapon_id},OffsetM={_hand_transform(pair.get('M', {}))},"
                       f"OffsetF={_hand_transform(pair.get('F', {}))})")
    values = {"HelmetHairM": _obj(hair.get("M")), "HelmetHairF": _obj(hair.get("F")),
              "SleeveTopId": str(sleeve.get("top", 0)), "SleeveKeepCm": str(sleeve.get("keep_cm", 0)),
              "GripOffsets": "(" + ",".join(offsets) + ")"}
    if "row_id" in it:
        values.update(MeshM=_obj(garment.out_path(it, "M")) if "out" in it else "",
                      MeshF=_obj(garment.out_path(it, "F")) if "out" in it else "",
                      StaticMesh=_obj(it["source"]) if "attach" in it else "")
        for name in ("MeshM", "MeshF", "StaticMesh", "HelmetHairM", "HelmetHairF"):
            asset = _pkg(values[name])
            if asset and ("/_Preview/" in asset or not unreal.EditorAssetLibrary.does_asset_exist(asset)):
                raise ValueError(asset)
    return values


def item_values(key):
    """items.json 아이템 키 → 외형 열 값 dict."""
    it = garment.load_items()[key]
    # 무기를 등에 멜 때(MC4.2d-2): items.json back이 있는 아이템만. 없으면 빈 소켓(항상 손에 듦)
    back = {"BackSocket": "", "BackM": _identity_text(), "BackF": _identity_text()}
    if "back" in it:
        btf = {b: garment.static_attachment(key, b, "back") for b in ("M", "F")}
        back = {"BackSocket": it["back"]["socket"], "BackM": btf["M"]["transform"].export_text(),
                "BackF": btf["F"]["transform"].export_text()}
    if "attach" in it:
        tf = {b: garment.static_attachment(key, b) for b in ("M", "F")}
        return {"AttachSocket": it["attach"]["socket"],
                "AttachM": tf["M"]["transform"].export_text(),
                "AttachF": tf["F"]["transform"].export_text(),
                "Mask": _mask_text({}),
                "HideHair": "1" if "hair" in it["attach"].get("hide_parts", []) else "0", **back}
    p = dict(profiles.load().get("mask", {}).get(it["slot"], {}))
    p.update(it.get("mask", {}))
    return {"AttachSocket": "", "AttachM": _identity_text(), "AttachF": _identity_text(),
            "Mask": _mask_text(p), "HideHair": "0", **back}


def export_items(write=True, *, allowed_rows=None):
    path = os.path.join(CSV_DIR, "ItemTable.csv")
    header, rows, bom, eol = _read(path)
    for c in ITEM_COLS:
        if c not in header:
            header.append(c)
    col = {c: i for i, c in enumerate(header)}
    by_mesh = _item_by_mesh()
    items = garment.load_items()
    slots = {r[col["Name"]]: r[col["Slot"]] for r in rows}
    by_id = {}
    for key, it in items.items():
        if "row_id" not in it:
            continue
        rid = str(it["row_id"])
        if rid in by_id or slots.get(rid, "").lower() != it["slot"]:
            raise ValueError(f"중복되거나 슬롯이 다른 외형 행 {rid}")
        by_id[rid] = key
    changed, missing, skipped = [], [], []
    for r in rows:
        r += [""] * (len(header) - len(r))
        if r[col["Slot"]] == "None":
            # 소비 아이템·전리품: 메시가 없어도 구조체 열은 빈 칸이면 DT 임포트가 실패하므로 기본값을 채운다(IT3, 2026-11-22)
            empty = {"AttachSocket": "", "AttachM": _identity_text(), "AttachF": _identity_text(), "Mask": _mask_text({}),
                     "HideHair": "0", "BackSocket": "", "BackM": _identity_text(), "BackF": _identity_text()}
            empty.update(_combined_values({}, slots))
            for c, v in empty.items():
                if c in col and r[col[c]] == "" and v != "":
                    changed.append({"id": r[col["Name"]], "item": None, "col": c, "old": "", "new": v})
                    r[col[c]] = v
            skipped.append(r[col["Name"]])
            continue
        mesh = _pkg(r[col["MeshM"]]) or _pkg(r[col["StaticMesh"]])
        key = by_id.get(r[col["Name"]], by_mesh.get(mesh))
        if key is None:
            missing.append(r[col["Name"]])
            continue
        values = item_values(key)
        values.update(_combined_values(items[key], slots))
        for c, v in values.items():
            if r[col[c]] != v:
                changed.append({"id": r[col["Name"]], "item": key, "col": c, "old": r[col[c]], "new": v})
                r[col[c]] = v
    if missing:
        raise RuntimeError(f"items.json에 맞는 아이템이 없는 행: {missing}")
    if allowed_rows is not None:
        from .armor_rules import check_export
        if not allowed_rows or not set(allowed_rows) <= {int(v) for v in slots}:
            raise ValueError("내보낼 장비 행을 확인하세요.")
        check_export({"items": {"changed": changed}, "bodies": export_bodies(False)}, allowed_rows)
    if write and changed:
        _write(path, header, rows, bom, eol)
    return {"csv": path, "rows": len(rows), "skipped": skipped, "changed": changed, "written": bool(write and changed)}


def export_bodies(write=True):
    path = os.path.join(CSV_DIR, "BodyTable.csv")
    montages = profiles.load().get("montages", {})
    reaction = [montages.get("hit", ""), montages.get("death", "")]   # 공용 1벌 — 체형과 무관
    for v in reaction:
        if v and not unreal.EditorAssetLibrary.does_asset_exist(v):
            raise RuntimeError(f"몽타주 없음: {v}")
    rows = []
    for b, bid in BODY_IDS.items():
        bp = profiles.body(b)
        vals = [bp["leader"], bp["parts"]["eyes"], bp["parts"]["teeth"], bp["parts"]["hair"],
                f"{body_mask.MAT_DIR}/MI_Body_{b}"]
        for v in vals:
            if not unreal.EditorAssetLibrary.does_asset_exist(v):
                raise RuntimeError(f"에셋 없음({b}): {v}")
        rows.append([str(bid)] + [_obj(v) for v in vals] + [ANIM_CLASS] + [_obj(v) for v in reaction])
    old = None
    if os.path.exists(path):
        h, r, _bom, _eol = _read(path)
        old = [h] + r
    changed = old != [BODY_COLS] + rows
    if write and changed:
        _write(path, BODY_COLS, rows)
    return {"csv": path, "rows": rows, "changed": changed, "written": bool(write and changed)}


def export(write=True):
    """ItemTable 외형 열 + BodyTable을 생성한다. write=False면 바뀔 값만 돌려준다."""
    # Simulate/PIE 중에는 EditorAssetLibrary가 조용히 실패한다(does_asset_exist가 False — 2026-11-09 실제 발생)
    if unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None:
        raise RuntimeError("Simulate/PIE 중에는 내보낼 수 없음 — 종료(StopPIE) 후 다시 호출")
    return {"items": export_items(write), "bodies": export_bodies(write)}


def export_gear(row_ids, *, write=False):
    """명시한 방어구·무기·방패 행의 외형만 허용한다. 체형 표는 읽기만 한다."""
    from .armor_rules import SLOTS
    garment._not_playing()
    path = os.path.join(CSV_DIR, "ItemTable.csv")
    header, rows, _, _ = _read(path)
    allowed = {int(r[header.index("Name")]) for r in rows if r[header.index("Slot")] in (*SLOTS, "Weapon", "Offhand")}
    ids = set(row_ids)
    if not ids or not ids <= allowed:
        raise ValueError(f"장비 행이 아닙니다. {ids - allowed}")
    return export_items(write=write, allowed_rows=ids)
