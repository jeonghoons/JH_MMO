"""게임용 방어구 점검과 임시 전시. 에디터 전용이며 레벨은 저장하지 않는다."""
import csv
import json
from pathlib import Path
import uuid
import time
import traceback

import unreal as u

from . import garment as g, icon, item_table, preview, skeleton_check
from .armor_rules import SLOTS, WEAPONS, catalog, check_export


def require(test, label, expected=True, actual=None):
    if not test:
        raise ValueError(f"{label} 기대={expected} 실제={actual}")


class Set:
    def __init__(self, tier):
        with (Path(item_table.CSV_DIR) / "ItemTable.csv").open(encoding="utf-8-sig", newline="") as f:
            rows = list(csv.DictReader(f))
        self.groups = catalog(rows)
        self.tier = tier
        self.group = self.groups[tier]
        self.ids = tuple(self.group[s] for s in SLOTS)
        self.csv = {int(row["Name"]): row for row in rows}
        self.items = g.load_items()
        mesh_keys = item_table._item_by_mesh()
        self.keys = {}
        for i, row in self.csv.items():
            mesh = row["MeshM"] or row["StaticMesh"]
            if mesh:
                self.keys[i] = mesh_keys[mesh.split(".")[0]]
        # 지금 방식으로 만든 무기와 방패(items.json에 row_id가 있음)도 메시와 아이콘을 함께 검사한다.
        self.checked = self.ids + tuple(self.group[s] for s in (*WEAPONS, "Offhand")
                                        if s in self.group and "row_id" in self.item(self.group[s]))
        self.textures = {i: u.load_asset(self.csv[i]["Icon"]) for i in self.checked}
        self.dt = {int(row["Name"]): row for row in json.loads(
            u.DataTableFunctionLibrary.export_data_table_to_json_string(u.load_asset("/Game/Data/DT_ItemTable")))}
        for i in self.group.values():
            it = self.item(i)
            require(int(it.get("row_id", i)) == i, f"행 연결 {i}")
            for col in ("Icon", "MeshM", "MeshF", "StaticMesh", "HelmetHairM", "HelmetHairF"):
                value = self.csv[i][col]
                if value:
                    require(self.dt[i][col] == value and u.load_asset(value), f"에셋 {i}/{col}", value, self.dt[i][col])

    def item(self, i):
        return self.items[self.keys[i]] if i else {}

    def masks(self, gear):
        clothes = {s.lower(): self.csv[i]["MeshM"].split(".")[0]
                   for s, i in zip(SLOTS[1:], gear[1:]) if i}
        expected = g.profiles.mask_params(clothes)
        sleeve = self.item(gear[3]).get("sleeve")
        if sleeve and gear[1] == sleeve["top"]:
            expected["ArmKeepCm"] = sleeve["keep_cm"]
        return expected

    def audit(self):
        diff = item_table.export(write=False)
        check_export(diff, self.checked, unchanged=True)
        registry = u.AssetRegistryHelpers.get_asset_registry()
        options = u.AssetRegistryDependencyOptions(include_hard_package_references=True,
                                                   include_soft_package_references=True)
        meshes = {}
        for i in self.checked:
            tex = self.textures[i]
            require(tex.blueprint_get_size_x() == tex.blueprint_get_size_y() == 512 and
                    tex.get_editor_property("lod_group") == u.TextureGroup.TEXTUREGROUP_UI, f"아이콘 {i}")
            it = self.item(i)
            for body in ("FM" if "out" in it else ("",)):
                path = g.out_path(it, body) if body else it["source"]
                mesh = u.load_asset(path)
                if body:
                    check = skeleton_check.check(path, body, it["slot"])
                    require(check["ok"], path, "골격 일치", check)
                    count = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem).get_lod_count(mesh)
                    mats = mesh.get_editor_property("materials")
                else:
                    count = mesh.get_num_lods()
                    mats = mesh.static_materials
                require(count == 3, path, 3, count)
                require(len(mats) > 0, path)
                packages = [path]
                for entry in mats:
                    mat = entry.get_editor_property("material_interface")
                    require(mat and not mat.get_path_name().startswith("/Engine/"), f"재질 {path}")
                    actual = mat.get_path_name().split(".")[0]
                    expected = it.get("fit", {}).get("material")
                    if expected:
                        require(actual == expected.format(body=body), path, expected, actual)
                    packages.append(actual)
                for pkg in packages:
                    refs = [str(ref) for ref in registry.get_dependencies(pkg, options) or []]
                    bad = [r for r in [pkg, *refs] if "/_Preview/" in r]
                    require(not bad, pkg, "게임용 참조", bad)
                meshes[path] = packages[1:]
        return meshes

    def display(self, y, mask=True):
        """각 호출의 반환값으로만 해당 전시를 정리한다. 기존 전시를 건드리지 않는다."""
        g._not_playing()
        prefix = "ArmorReview_" + uuid.uuid4().hex + "_"
        poses = {"Sword": ("sword", "OneHandSword/AS_OneHandSword_Attack"),
                 "Bow": ("bow", "Bow/AS_Bow_Attack"),
                 "TwoHandSword": ("two_hand", "TwoHandSword/AS_TwoHandSword_GreatSwordSlash")}
        try:
            for index, weapon in enumerate((None, *WEAPONS)):
                outfit = {s.lower(): self.keys[i] for s, i in zip(SLOTS, self.ids)}
                anim = preview.ANIM["idle"]
                if weapon:
                    slot, seq = poses[weapon]
                    anim = "/Game/Character/Mannequin/Anims/" + seq
                    outfit[slot] = self.keys[self.group[weapon]]
                    if weapon == "Sword":
                        outfit["shield"] = self.keys[self.group["Offhand"]]
                for body in "FM":
                    label = f"{prefix}{index}_{body}"
                    x = index * 485 + (1 if body == "M" else -1) * (120 if weapon else 65)
                    preview.spawn(label, body, (x, y, 2.), outfit, anim=anim,
                                  mask_override=self.masks(self.ids) if mask else {})
                    hair = self.item(self.ids[0]).get("helmet_hair", {}).get(body)
                    if hair:
                        actor = next(a for a in preview.EAS.get_all_level_actors()
                                     if a.get_actor_label() == label + "_hair")
                        actor.skeletal_mesh_component.set_skeletal_mesh_asset(u.load_asset(hair))
                        actor.skeletal_mesh_component.set_visibility(True)
        except Exception:
            preview.clear(prefix)
            raise
        return prefix

    def save_displayed_materials(self, prefix):
        """실제 전시된 메시 8개에 연결된 재질만 명시적으로 저장한다."""
        g._not_playing()
        wanted = {g.out_path(self.item(i), b) for i in self.ids[1:] for b in "FM"}
        visible, mats = set(), {}
        for actor in preview.EAS.get_all_level_actors():
            if not actor.get_actor_label().startswith(prefix) or not isinstance(actor, u.SkeletalMeshActor):
                continue
            comp = actor.skeletal_mesh_component
            mesh = comp.get_skeletal_mesh_asset()
            if mesh and mesh.get_path_name().split(".")[0] in wanted and comp.get_editor_property("visible"):
                visible.add(mesh.get_path_name().split(".")[0])
                mat = comp.get_material(0)
                require(isinstance(mat, u.MaterialInstanceConstant), "스켈레탈 재질 인스턴스")
                mats[mat.get_path_name()] = mat
        require(visible == wanted, "전시 누락", wanted, visible)
        for path, mat in mats.items():
            require(g.EAL.save_loaded_asset(mat, False), f"저장 실패 또는 파일 점유 {path}")
        return sorted(mats)

    def icons(self, output):
        keys = [self.keys[i] for i in self.ids]
        return icon.shoot(keys, import_assets=False, sheet=False, output_dir=str(output))


def capture(prefix, folder, name, y, *, center=(0, 96), width=300, yaw=0):
    """같은 구도에서 전시를 비교한다. 선택한 전시만 캡처하고 레벨은 저장하지 않는다."""
    import math
    world = preview.UES.get_editor_world()
    angle = math.radians(yaw)
    loc = u.Vector(center[0] - 480 * math.sin(angle), y + 480 * math.cos(angle), center[1])
    actor = preview.EAS.spawn_actor_from_class(u.SceneCapture2D, loc, u.Rotator(0, 0, yaw - 90))
    try:
        comp = actor.capture_component2d
        rt = u.RenderingLibrary.create_render_target2d(world, 1080, 800, u.TextureRenderTargetFormat.RTF_RGBA8)
        comp.texture_target = rt
        comp.projection_type = u.CameraProjectionMode.ORTHOGRAPHIC
        comp.ortho_width = width
        comp.capture_source = u.SceneCaptureSource.SCS_FINAL_COLOR_LDR
        comp.primitive_render_mode = u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST
        for a in preview.EAS.get_all_level_actors():
            if a.get_actor_label().startswith(prefix):
                comp.show_only_actor_components(a, True)
        pp = comp.post_process_settings
        for key, value in (("auto_exposure_method", u.AutoExposureMethod.AEM_MANUAL),
                           ("auto_exposure_bias", .12), ("bloom_intensity", 0.), ("vignette_intensity", 0.)):
            pp.set_editor_property("override_" + key, True)
            pp.set_editor_property(key, value)
        comp.post_process_settings = pp
        comp.capture_every_frame = False
        comp.capture_scene()
        u.RenderingLibrary.export_render_target(world, rt, str(folder), name + ".png")
    finally:
        preview.EAS.destroy_actor(actor)


def review(tier, *, save_materials=False, shoot_icons=False, on_finish=None):
    """전시와 아이콘을 준비하고 컴파일된 텍스처를 기다린다. 결과는 Saved에만 출력한다."""
    g._not_playing()
    require(preview.UES.get_editor_world().get_path_name().startswith("/Game/Maps/TestLevel."), "TestLevel")
    data = Set(tier)
    if shoot_icons:
        require(not g.EAL.does_asset_exist(icon.TMP_MESH), "기존 임시 아이콘 메시")
        require(not any(a.get_actor_label().startswith((icon.LABEL, icon.WARM_LABEL))
                        for a in preview.EAS.get_all_level_actors()), "아이콘 작업 중")
    folder = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "ArmorReview" / uuid.uuid4().hex
    folder.mkdir(parents=True)
    result = dict(tier=tier, folder=str(folder))
    displays = {}
    deadline = time.monotonic() + 90

    def work():
        try:
            for name, y in (("masked", -6100), ("skin", -6800)):
                displays[name] = (data.display(y, name == "masked"), y)
            if shoot_icons:
                icon.warm([data.keys[i] for i in data.ids])
            # 아이콘 크기는 고해상도 밉이 올라오기 전에도 정상일 수 있다. 여러 렌더 프레임을 확보한다.
            ready_after = time.monotonic() + 5.
            frames = 0
            while frames < 12 or time.monotonic() < ready_after:
                frames += 1
                yield
            while any(tex.blueprint_get_size_x() != 512 or tex.blueprint_get_size_y() != 512
                      for tex in data.textures.values()):
                require(time.monotonic() < deadline, "아이콘 해상도 또는 로딩 시간")
                yield
            result["meshes"] = data.audit()
            for name, (prefix, y) in displays.items():
                capture(prefix, folder, name, y)
                capture(prefix, folder, name + "_rear", y, yaw=180)
                capture(prefix, folder, name + "_boot", y, center=(-65, 14), width=60, yaw=45)
            if save_materials:
                result["saved"] = data.save_displayed_materials(displays["masked"][0])
            if shoot_icons:
                result["icons"] = data.icons(folder / "icons")
            result["done"] = True
        finally:
            if shoot_icons:
                icon.warm_clear()
            for prefix, y in displays.values():
                preview.clear(prefix)

    task = work()
    def tick(dt):
        # 셰이더 컴파일과 저장 중에는 에디터가 중첩 틱을 보낼 수 있다.
        if task.gi_running:
            return
        try:
            next(task)
            return
        except StopIteration:
            pass
        except Exception:
            result.update(done=False, error=traceback.format_exc())
            u.log_error(result["error"])
        u.unregister_slate_post_tick_callback(token)
        (folder / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf8")
        if on_finish:
            on_finish(result)

    token = u.register_slate_post_tick_callback(tick)
    return str(folder)
