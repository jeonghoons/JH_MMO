"""시험 전용 에디터에서 장비 탈착, 무기 전환과 두 클라이언트 동기화를 검사한다."""
import csv
import json
from pathlib import Path
import time
import traceback
import uuid

import unreal as u

from . import body_mask, garment as g, item_table, pie_probe, preview
from .armor_review import Set, require
from .armor_rules import SLOTS, WEAPONS, combinations

GS = u.GameplayStatics
LEVEL = u.get_editor_subsystem(u.LevelEditorSubsystem)
EDITOR = u.get_editor_subsystem(u.UnrealEditorSubsystem)
ACTORS = u.get_editor_subsystem(u.EditorActorSubsystem)


def _parts(actor):
    return {comp.get_name(): comp for comp in actor.get_components_by_class(u.MeshComponent)}


def _transform(comp, expected):
    actual = comp.get_relative_transform()
    label = comp.get_name()
    for prop in ("translation", "scale3d"):
        a, b = getattr(actual, prop), getattr(expected, prop)
        require((a - b).length() < .008, label + "/" + prop, b, a)
    dot = sum(getattr(actual.rotation, k) * getattr(expected.rotation, k) for k in "xyzw")
    require(abs(dot) > .99998, label + "/회전", expected.rotation, actual.rotation)


def _check(data, actor, body, gear):
    lead, parts = actor.mesh, _parts(actor)
    profile = g.profiles.body(body)
    require(lead.get_skeletal_mesh_asset() == u.load_asset(profile["leader"]), "체형", body, lead)
    mid = lead.get_material(body_mask._body_slot_index(lead.get_skeletal_mesh_asset()))
    mask = data.masks(gear)
    defaults = g.profiles.load()["mask"]
    for name in body_mask.PARAMS:
        default = defaults["top"]["ArmKeepCm"] if name == "ArmKeepCm" else (
            defaults["bottom"]["LegKeepCm"] if name == "LegKeepCm" else 0)
        expected = mask.get(name, default)
        actual = mid.get_scalar_parameter_value(name)
        require(abs(actual - expected) < .001, name, expected, actual)
    head = data.item(gear[0])
    alternative = head.get("helmet_hair", {}).get(body)
    show = bool(alternative) or "hair" not in head.get("attach", {}).get("hide_parts", [])
    hair = parts["Body_Hair"]
    expected = alternative or profile["parts"]["hair"]
    require(hair.get_editor_property("visible") == show, "헤어 표시", show, not show)
    require(hair.get_skeletal_mesh_asset() == u.load_asset(expected), "헤어", expected, hair.get_skeletal_mesh_asset())
    for slot, i in zip(SLOTS, gear):
        static = slot == "Head"
        key = "Equip_" + slot + ("_Static" if static else "")
        # 처음부터 비어 있던 슬롯은 컴포넌트를 생성하지 않는다.
        if not i and key not in parts:
            continue
        c = parts[key]
        require(c.get_collision_enabled() == u.CollisionEnabled.NO_COLLISION, slot + "/충돌")
        asset = c.get_editor_property("static_mesh") if static else c.get_skeletal_mesh_asset()
        require(c.get_editor_property("visible") == bool(i), slot + "/표시", bool(i), not bool(i))
        if not i:
            require(not asset, slot + "/해제", None, asset)
            continue
        it = data.item(i)
        path = it["source"] if static else g.out_path(it, body)
        require(asset and asset.get_path_name().split(".")[0] == path, slot, path, asset)
        if static:
            require(c.get_attach_parent() == lead and str(c.get_attach_socket_name()) == it["attach"]["socket"],
                    "머리 부착", it["attach"]["socket"], c.get_attach_socket_name())
            _transform(c, g.static_attachment(data.keys[i], body)["transform"])
        else:
            require(c.get_editor_property("leader_pose_component") == lead, slot + "/리더")
            require(c.get_editor_property("use_bounds_from_leader_pose_component"), slot + "/경계")
        mat = c.get_material(0)
        require(mat and not mat.get_path_name().startswith("/Engine/"), slot + "/재질", path, mat)


def _weapon(data, actor, body, gear, wid, shield, which):
    parts = _parts(actor)
    comp = parts["Equip_Weapon_Static"]
    target = g.static_attachment(data.keys[wid], body, which)
    require(str(comp.get_attach_socket_name()) == target["socket"], which, target["socket"], comp.get_attach_socket_name())
    require(comp.get_editor_property("visible") and comp.get_editor_property("static_mesh") == u.load_asset(target["mesh"]),
            "무기", target["mesh"], comp.get_editor_property("static_mesh"))
    tf = target["transform"]
    grip = data.item(gear[3]).get("grip_offsets", {}).get(str(wid), {}).get(body)
    if which == "attach" and grip:
        offset = u.Transform(location=u.Vector(*grip["loc"]), rotation=u.Rotator(*grip["rot"]))
        tf = u.MathLibrary.compose_transforms(offset, tf)
    _transform(comp, tf)
    off = parts.get("Equip_Offhand_Static")
    require(bool(off and off.get_editor_property("visible")) == bool(shield), "방패 표시", bool(shield), off)
    if shield:
        target = g.static_attachment(data.keys[shield], body)
        require(str(off.get_attach_socket_name()) == target["socket"] and
                off.get_editor_property("static_mesh") == u.load_asset(target["mesh"]), "방패", target, off)
        _transform(off, target["transform"])


def _wait(fn, label, timeout=12):
    end = time.monotonic() + timeout
    while True:
        try:
            return fn()
        except (KeyError, ValueError, AttributeError, StopIteration, IndexError) as err:
            if time.monotonic() >= end:
                raise TimeoutError(f"{label} 준비 시간 초과 {err}") from err
        yield .08


def _spawn(prefix, data):
    cls = u.load_class(None, "/Script/JM.TestPlayer")
    tests = {}
    for body in "FM":
        for j, weapon in enumerate((None, *WEAPONS)):
            for glove in ((True, False) if weapon else (True,)):
                name = f"{prefix}{body}_{j}_{int(glove)}"
                gear = list(data.ids)
                if not glove:
                    gear[3] = 0
                wid = data.group[weapon or "Sword"]
                shield = data.group["Offhand"] if weapon in (None, "Sword") else 0
                x = j * 550 + (125 if body == "M" else -125)
                a = ACTORS.spawn_actor_from_class(cls, u.Vector(x, -4900 - int(glove) * 420, 100), u.Rotator())
                a.set_actor_label(name)
                a.set_editor_property("TestPlayerType", 1 if body == "M" else 2)
                script = "0.1:face 0" + (";2.1:attack;4.8:attack;7.1:attack" if weapon else "")
                a.set_editor_property("AutoScript", script)
                a.set_editor_property("TestItems", gear + [wid, shield])
                tests[name] = (body, weapon, gear, wid, shield)
    return cls, tests


def _capture(pawns, folder):
    """무기 시험 캐릭터가 앞을 가리지 않도록 탈착 대상만 발 위치 기준으로 찍는다."""
    world = EDITOR.get_game_world()
    cap = next(a for a in GS.get_all_actors_of_class(world, u.SceneCapture2D) if a.get_actor_label() == "T_CapG")
    positions = [a.get_actor_location() for a in pawns]
    center = positions[0] if len(positions) == 1 else (positions[0] + positions[1]) * .5
    loc = u.Vector(center.x, center.y + 520, center.z + 95)
    cap.set_actor_location_and_rotation(loc, u.Rotator(0, 0, -90), False, True)
    comp = cap.capture_component2d
    rt = u.RenderingLibrary.create_render_target2d(world, 1440, 810, u.TextureRenderTargetFormat.RTF_RGBA8)
    comp.texture_target = rt
    comp.projection_type = u.CameraProjectionMode.ORTHOGRAPHIC
    comp.ortho_width = 440
    comp.capture_source = u.SceneCaptureSource.SCS_FINAL_COLOR_LDR
    comp.primitive_render_mode = u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST
    comp.capture_every_frame = False
    for pawn in pawns:
        comp.show_only_actor_components(pawn, True)
    comp.capture_scene()
    u.RenderingLibrary.export_render_target(world, rt, str(folder), "wear.png")
    return str(folder / "wear.png")


def _local(data, prefix, result, folder):
    cls, tests = _spawn(prefix, data)
    LEVEL.editor_request_begin_play()
    def players():
        world = EDITOR.get_game_world()
        require(world, "시험 월드")
        actors = {a.get_actor_label(): a for a in GS.get_all_actors_of_class(world, cls)}
        return {key: actors[key] for key in tests}

    actors = yield from _wait(players, "TestPlayer 생성", 75)
    pawns = {}
    for name, a in actors.items():
        a.mesh.set_editor_property("visibility_based_anim_tick_option",
                                   u.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        if not tests[name][1]:
            pawns[tests[name][0]] = a
    for which in ("attach", "back"):
        done = result[which] = []
        end = time.monotonic() + 45
        failures = {}
        while len(done) != len(WEAPONS) * 4:
            t = GS.get_time_seconds(EDITOR.get_game_world())
            if t > 10 and which == "attach":
                raise TimeoutError(f"공격 중 손 부착 {failures}")
            if t < (2.1 if which == "attach" else 12):
                if time.monotonic() > end:
                    raise TimeoutError("공격 동작 시간 초과")
                yield .08
                continue
            for name, (body, weapon, gear, wid, shield) in tests.items():
                if not weapon or name in done:
                    continue
                try:
                    _weapon(data, actors[name], body, gear, wid, shield, which)
                    _check(data, actors[name], body, gear)
                    done.append(name)
                    failures.pop(name, None)
                except (KeyError, ValueError, AttributeError) as e:
                    failures[name] = str(e)
            if time.monotonic() > end:
                raise TimeoutError(f"{which} {failures}")
            yield .08

    current = list(data.ids)
    result["checks"] = {}
    for tier, other in [(data.tier, None), *((t, s) for t, s in data.groups.items() if t != data.tier)]:
        result["checks"][tier] = 0
        cases = combinations(data.group, other)
        for gear in [*cases, data.ids]:
            for j, item in enumerate(gear):
                if current[j] != item:
                    for a in pawns.values():
                        a.call_method("TestEquip", args=(j + 1, item))
            current[:] = gear
            yield 0.
            for body, pawn in pawns.items():
                result["case"] = [tier, body, gear]
                yield from _wait(lambda: _check(data, pawn, body, gear), str(result["case"]))
                result["checks"][tier] += 1
        result["checks"][tier] -= len(pawns)  # 마지막 복귀는 별도로 검사한다.
    del result["case"]
    # 복귀 화면을 남긴다. 캡처 액터가 없는 사용자 맵은 검사 결과와 구분한다.
    try:
        result["capture"] = _capture(list(pawns.values()), folder)
    except Exception:
        result["capture_error"] = traceback.format_exc()


def _command(world, command):
    u.SystemLibrary.execute_console_command(world, command, GS.get_player_controller(world, 0))


def _pair(world, other):
    me = GS.get_player_character(world, 0)
    peer = GS.get_player_character(other, 0)
    require(me and peer and me.get_class().get_name() == "BP_MyPlayer_C", "로그인")
    targets = [a for a in GS.get_all_actors_of_class(world, u.Character)
               if a.get_class().get_name() == "BP_Player_C"
               and (a.get_actor_location() - peer.get_actor_location()).length() < 80]
    require(len(targets) == 1, "두 캐릭터를 서로 보이는 위치에 배치하세요", 1, len(targets))
    return me, targets[0]


def _icons(world, expected):
    slots = u.WidgetLibrary.get_all_widgets_of_class(world, u.load_class(None, "/Script/JM.ItemSlotWidget"), False)
    icons = pie_probe._named_children(u.Image, {"ImgIcon"})
    seen = set()
    for slot in slots:
        img = icons.get((slot.get_path_name(), "ImgIcon"))
        if img and img.is_visible():
            tex = img.get_editor_property("brush").get_editor_property("resource_object")
            if tex:
                seen.add(tex.get_path_name())
    require(expected <= seen, "인벤토리 아이콘", expected, seen)
    return sorted(seen)


def _approach():
    """두 시험 캐릭터가 서로 보이지 않으면 같은 대륙 안에서 중간 지점까지 걷는다."""
    from . import world

    def positions():
        ws = u.EditorLevelLibrary.get_pie_worlds(False)
        require(len(ws) == 2, "접속 대기")
        pawns = [GS.get_player_character(w, 0) for w in ws]
        require(all(a and a.get_class().get_name() == "BP_MyPlayer_C" for a in pawns), "캐릭터 로딩")
        return ws, [a.get_actor_location() for a in pawns]

    ws, pos = yield from _wait(positions, "두 캐릭터 생성", 90)
    try:
        _pair(ws[0], ws[1])
        _pair(ws[1], ws[0])
        return
    except ValueError:
        pass
    require(ws[0].get_name().split("_", 2)[-1] == ws[1].get_name().split("_", 2)[-1], "서로 다른 맵")
    target = (pos[0] + pos[1]) * .5
    u.log(f"장비 시험 캐릭터 위치 {pos[0]} / {pos[1]}")
    try:
        for i in range(2):
            world.pie_walk({"world": i, "x": target.x / 100, "y": target.y / 100, "tol": 1.5})
        for _ in range(150):
            yield .2
            try:
                _pair(ws[0], ws[1])
                _pair(ws[1], ws[0])
                break
            except ValueError:
                continue
    finally:
        for i in range(2):
            world.pie_walk({"world": i, "stop": True})


def _online(data, result, reconnect):
    def worlds():
        ws = sorted(u.EditorLevelLibrary.get_pie_worlds(False), key=lambda w: w.get_path_name())
        require(len(ws) == 2, "PIE", 2, len(ws))
        return ws, [_pair(ws[i], ws[1-i]) for i in (0, 1)]

    def check(a, gear):
        body = next(b for b in "FM" if a.mesh.get_skeletal_mesh_asset() == u.load_asset(g.profiles.body(b)["leader"]))
        _check(data, a, body, gear)

    with (Path(item_table.CSV_DIR) / "MovementTable.csv").open(encoding="utf-8-sig", newline="") as f:
        interval = max(int(r["ServerEquipMinIntervalMs"]) for r in csv.DictReader(f)) / 1000.
    LEVEL.editor_request_begin_play()
    yield from _approach()
    ws, pairs = yield from _wait(worlds, "두 클라이언트 접속", 20)
    for pair in pairs:
        for a in pair:
            yield from _wait(lambda: check(a, data.ids), "초기 착용")
    result["icons"] = []
    for w in ws:
        _command(w, "UIToggle Inventory")
        try:
            expected = {data.csv[i]["Icon"] for i in data.ids}
            seen = yield from _wait(lambda: _icons(w, expected), "아이콘")
            result["icons"].append(seen)
        finally:
            _command(w, "UIToggle Inventory")
    if reconnect:
        return
    result["roundtrips"] = []
    for j, item in enumerate(data.ids):
        i = j % 2
        targets = (pairs[i][0], pairs[1-i][1])
        gear = list(data.ids)
        gear[j] = 0
        result["case"] = [i, gear]
        try:
            _command(ws[i], f"Equip {j+1} 0")
            for a in targets:
                yield from _wait(lambda: check(a, gear), "본인과 상대 해제")
        finally:
            # 화면 반영이 서버의 다음 장착 허용 시각보다 빠를 수 있다.
            yield interval
            _command(ws[i], f"Equip {j+1} {item}")
            for a in targets:
                yield from _wait(lambda: check(a, data.ids), "본인과 상대 복원")
            yield interval
        result["roundtrips"].append(item)
    del result["case"]


def start(tier, mode="local", *, on_finish=None):
    """열려 있는 PIE에는 참여하지 않는다. 온라인 검사는 두 시험 계정의 세트 착용을 전제로 한다."""
    g._not_playing()
    if mode not in ("local", "online", "reconnect"):
        raise ValueError(mode)
    world = EDITOR.get_editor_world()
    if mode == "local":
        require(world.get_path_name().startswith("/Game/Maps/TestLevel."), "TestLevel")
    else:
        require(world.get_path_name().startswith("/Game/Maps/DevMap."), "DevMap")
        login = Path(u.Paths.project_saved_dir(), "TestLogin.txt")
        require(login.is_file(), "시험 로그인 설정")
        lines = login.read_text(encoding="utf-8-sig").splitlines()[:2]
        accounts = {line.split()[0] for line in lines if len(line.split()) == 2}
        require(len(accounts) == 2 and accounts <= {"Test1", "Test2", "Test3", "Test4"}, "서로 다른 시험 계정 두 개")
    data = Set(tier)
    name = "ArmorPIE_" + uuid.uuid4().hex
    folder = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "ArmorReview" / name
    folder.mkdir(parents=True)
    result = dict(tier=tier, mode=mode, done=False)
    prefs = u.load_object(None, "/Script/UnrealEd.Default__LevelEditorPlaySettings")
    old = {k: prefs.get_editor_property(k) for k in ("NewWindowWidth", "NewWindowHeight", "PlayNumberOfClients")}

    def run():
        g._not_playing()
        try:
            for k, v in zip(old, (1280, 718, 1 if mode == "local" else 2)):
                prefs.set_editor_property(k, v)
            if mode == "local":
                yield from _local(data, name, result, folder)
            else:
                yield from _online(data, result, mode == "reconnect")
            result["done"] = True
        except Exception:
            result["error"] = traceback.format_exc()
            u.log_error(result["error"])
            if mode == "local" and result.get("case"):
                try:
                    case = result["case"]
                    pawn = next(a for a in GS.get_all_actors_of_class(EDITOR.get_game_world(), u.Character)
                                if a.get_actor_label() == name + case[1] + "_0_1")
                    result["capture"] = _capture([pawn], folder)
                except Exception:
                    result["capture_error"] = traceback.format_exc()
        finally:
            for k, v in old.items():
                prefs.set_editor_property(k, v)
            if LEVEL.is_in_play_in_editor():
                LEVEL.editor_request_end_play()
        end = time.monotonic() + 20
        while LEVEL.is_in_play_in_editor():
            if time.monotonic() > end:
                raise TimeoutError("PIE 종료를 확인하고 시험 전시를 정리하세요.")
            yield .2
        preview.clear(name)

    task = run()
    deadline = time.monotonic() + 1

    def tick(dt):
        nonlocal deadline
        if task.gi_running or time.monotonic() < deadline:
            return
        deadline = float("inf")
        try:
            deadline = time.monotonic() + next(task)
            return
        except StopIteration:
            pass
        except Exception:
            result.update(done=False, error=traceback.format_exc())
        u.unregister_slate_post_tick_callback(token)
        (folder / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf8")
        if on_finish:
            on_finish(result)

    token = u.register_slate_post_tick_callback(tick)
    return str(folder)
