"""TestLevel 전시 캐릭터가 달리기 → 공격을 되풀이하게 한다.

world_step(name="", step="mn_gallery_action", args) 으로 부른다. TestLevel을 연 상태여야 하고 레벨 저장은 부르는 쪽이 한다.
  {} → 전시의 플레이어·몬스터마다 "달리기 약 2초 + 기본 공격 한 번" 시퀀스를 만들어 반복 재생으로 건다
  {"idle": true} → 모두 Idle로 되돌린다
달리기는 이동 블렌드스페이스의 가장 빠른 앞방향 샘플을 게임 재생 배율로, 공격은 SkillTable의 Slot 0 몽타주를 그대로 쓴다.
둘 가운데 하나라도 없는 캐릭터(마을 NPC)는 Idle로 둔다.
만든 시퀀스는 LOOPS(git 제외)에 둔다. 외부 팩에서 온 동작을 다시 담으므로 커밋하지 않고, 없으면 이 단계로 다시 만든다.
"""
import csv
import os

import unreal

from jm_kit import item_table, monster

EAL = unreal.EditorAssetLibrary
LIB = unreal.AnimationLibrary
LOOPS = "/Game/Dev/Gallery/Loops"
FPS = 30
RUN_SEC = 2.0
BLEND_SEC = 0.2
PLAYER_ANIMS = "/Game/Character/Mannequin/Anims"
LEADER_SUFFIX = "_Leader"     # 장비 전시에서 몸 노릇을 하는 배우(옷·머리·무기는 이 배우를 따라 움직인다)
WEAPON_ALIAS = {"Greatsword": "TwoHandSword"}   # 이름표에 다르게 적힌 무기
PLAYER_FOLDERS = {"Sword": "OneHandSword", "Bow": "Bow", "TwoHandSword": "TwoHandSword"}   # SkillTable.WeaponType → 동작 폴더


def _rows(table):
    with open(os.path.join(item_table.CSV_DIR, table + ".csv"), encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def _asset(path):
    return unreal.load_asset(path.split(".")[0]) if path else None


def _samples(blendspace):
    return [(s.get_editor_property("sample_value"), s.get_editor_property("animation"), s.get_editor_property("rate_scale"))
            for s in blendspace.get_editor_property("sample_data")]


def _run_and_idle(blendspace):
    """(달리기 동작, 샘플 속도, 샘플 배율, Idle 동작). 2D(방향, 속도)면 앞방향만 본다."""
    samples = _samples(blendspace)
    two_axes = any(abs(v.y) > 1e-3 for v, _a, _r in samples)
    if two_axes:
        samples = [s for s in samples if abs(s[0].x) < 1e-3]
    speed = (lambda s: s[0].y) if two_axes else (lambda s: s[0].x)
    top, rest = max(samples, key=speed), min(samples, key=speed)
    return top[1], speed(top), top[2], rest[1]


def _attack_parts(montage):
    """몽타주의 구간 [(시퀀스, 시작, 끝, 배율)]."""
    track = montage.get_editor_property("slot_anim_tracks")[0].get_editor_property("anim_track")
    return [(s.get_editor_property("anim_reference"), s.get_editor_property("anim_start_time"),
             s.get_editor_property("anim_end_time"), s.get_editor_property("anim_play_rate"))
            for s in track.get_editor_property("anim_segments")]


def _poses(seq, bones, t):
    return LIB.get_bone_poses_for_time(seq, bones, float(t), False)


def _attack_pose(parts, bones, t):
    for seq, start, end, rate in parts:
        length = (end - start) / rate
        if t <= length + 1e-4 or seq is parts[-1][0]:
            return _poses(seq, bones, min(start + max(t, 0.0) * rate, end))
        t -= length


def _build(key, run, rate, parts):
    """달리기 여러 바퀴 뒤에 공격 한 번을 잇고, 두 이음새를 섞은 시퀀스를 만든다. 첫 자세와 끝 자세가 같아 그대로 반복된다."""
    path = f"{LOOPS}/AS_Loop_{key}"
    cycle = run.get_play_length() / rate
    run_sec = max(round(RUN_SEC / cycle), 1) * cycle
    attack_sec = sum((e - s) / r for _q, s, e, r in parts)
    frames = round((run_sec + attack_sec) * FPS)
    total = frames / FPS
    bones = [str(b) for b in LIB.get_animation_track_names(run)]
    if EAL.does_asset_exist(path):
        old = unreal.load_asset(path)
        if old.get_editor_property("skeleton") != run.get_editor_property("skeleton") or {str(b) for b in LIB.get_animation_track_names(old)} != set(bones):
            EAL.delete_asset(path)
    seq = unreal.load_asset(path) if EAL.does_asset_exist(path) else EAL.duplicate_asset(run.get_path_name().split(".")[0], path)

    # 달리기 한 바퀴의 뿌리 이동(전진)은 빼서 제자리에 둔다
    root = bones[0]
    first, last = (_poses(run, [root], t)[0].translation for t in (0.0, run.get_play_length()))
    drift = unreal.Vector(last.x - first.x, last.y - first.y, 0.0)
    attack_root = _attack_pose(parts, [root], 0.0)[0].translation

    def run_pose(t):
        phase = (t % cycle) / cycle
        out = list(_poses(run, bones, phase * run.get_play_length()))
        out[0].translation = out[0].translation - drift * phase
        return out

    def attack_pose(t):
        out = list(_attack_pose(parts, bones, t))
        if parts[0][0].get_editor_property("enable_root_motion"):
            p = out[0].translation
            out[0].translation = unreal.Vector(attack_root.x, attack_root.y, p.z)
        return out

    keys = [([], [], []) for _b in bones]
    for f in range(frames + 1):
        t = f / FPS
        since, left = t - run_sec, total - t
        if since <= 0.0:
            pose = run_pose(t)
        else:
            pose = attack_pose(since)
            share = max(1.0 - since / BLEND_SEC, 1.0 - left / BLEND_SEC, 0.0)
            if share > 0.0:
                share = share * share * (3.0 - 2.0 * share)
                other = run_pose(t if since < BLEND_SEC else -left)
                pose = [unreal.MathLibrary.t_lerp(a, b, share) for a, b in zip(pose, other)]
        for (pos, rot, scl), x in zip(keys, pose):
            pos.append(x.translation)
            rot.append(x.rotation)
            scl.append(x.scale3d)

    LIB.remove_all_animation_notify_tracks(seq)
    c = seq.get_editor_property("controller")
    c.open_bracket(unreal.Text("JM gallery loop"), True)
    c.set_frame_rate(unreal.FrameRate(FPS, 1), True)
    c.set_number_of_frames(unreal.FrameNumber(frames), True)
    for b, k in zip(bones, keys):
        c.set_bone_track_keys(b, *k, True)
    c.close_bracket(True)
    seq.set_editor_property("rate_scale", 1.0)
    if not EAL.save_loaded_asset(seq, False):
        raise RuntimeError(f"저장 실패: {path}")
    return seq, {"run": run.get_name(), "rate": round(rate, 2), "run_sec": round(run_sec, 2), "attack": [p[0].get_name() for p in parts],
                 "attack_sec": round(attack_sec, 2), "run_drift_cm": round(drift.length(), 1),
                 "root_motion": bool(parts[0][0].get_editor_property("enable_root_motion"))}


def _sources():
    """{전시 키: (이동 블렌드스페이스, 달리기 배율을 정하는 함수, 공격 몽타주)}. 키는 플레이어 무기 종류 또는 몬스터 ID."""
    skills = _rows("SkillTable")
    out = {}
    for weapon, folder in PLAYER_FOLDERS.items():
        montage = next(s["Montage"] for s in skills if s["WeaponType"] == weapon and s["Slot"] == "0")
        out[weapon] = (_asset(f"{PLAYER_ANIMS}/{folder}/BS_{folder}_Locomotion"), None, _asset(montage))
    for m in _rows("MonsterTable"):
        montage = next((s["Montage"] for s in skills if s["Name"] == m["SkillId"]), "")
        # 몬스터 전용 AnimBP는 실제 속도 ÷ 크기 ÷ 가장 빠른 샘플로 재생한다(UMonsterAnimInstance)
        speed = float(m["MoveSpeed"]) / float(m["Scale"]) if m["Locomotion"] else None
        out[m["Name"]] = (_asset(m["Locomotion"] or monster.RAMPAGE_LOCOMOTION), speed, _asset(montage))
    return out


def _key_of(label):
    """전시 배우 이름 → 전시 키. 옷·머리처럼 몸을 따라 움직이는 배우, NPC, 무기 없는 비교용 몸은 None."""
    if label.startswith(monster.GALLERY_CAST):
        kind, name = label[len(monster.GALLERY_CAST):].split("_")[:2]
        return name if kind == "Monster" else None
    if not label.endswith(LEADER_SUFFIX):
        return None
    words = [WEAPON_ALIAS.get(w, w) for w in label.split("_")]
    return next((w for w in words if w in PLAYER_FOLDERS), None)


def apply(idle=False):
    from jm_kit import preview
    if not preview.UES.get_editor_world().get_path_name().startswith("/Game/Maps/TestLevel."):
        raise RuntimeError("TestLevel을 먼저 연다")
    actors = {}
    for a in monster.EAS().get_all_level_actors():
        if isinstance(a, unreal.SkeletalMeshActor):
            key = _key_of(a.get_actor_label())
            if key:
                actors.setdefault(key, []).append(a)
    report = {}
    for key, (blendspace, speed, montage) in _sources().items():
        if key not in actors:
            continue
        run, top, sample_rate, rest = _run_and_idle(blendspace)
        anim, note = rest, "Idle"
        if not idle and montage and top > 0.0:
            anim, note = _build(key, run, max(speed / top, 1.0) if speed else sample_rate, _attack_parts(montage))
        for a in actors[key]:
            data = unreal.SingleAnimationPlayData()
            data.set_editor_property("anim_to_play", anim)
            data.set_editor_property("saved_looping", True)
            data.set_editor_property("saved_playing", True)
            a.skeletal_mesh_component.set_editor_property("animation_data", data)
        report[key] = {"actors": len(actors[key]), "anim": note}
    return {"loops": report, "play": monster.gallery_play()}


def run(step, args):
    return apply(bool(args.get("idle")))
