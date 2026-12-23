"""VARCO 동작은 손가락을 쫙 편 채라, 동작마다 손가락을 굽혀 편하게 늘어뜨리거나 물건을 쥐게 한다.

world_step(name="", step="nh_curl", args) 으로 부른다(에디터 재시작 불필요).
  nh_curl {"name", "seq", "relax": true} → 양손을 편하게 늘어뜨린 손으로
  nh_curl {"name", "seq", "left": [밑동, 가운데, 끝], "right": [...], "left_thumb": [...], "right_thumb": [...]} (도, 준 것만 굽힘)
굽힘은 동작에 더해진다. 다시 정하려면 동작 FBX를 다시 가져온 뒤 부른다.
"""
RELAX = [12, 22, 16]
RELAX_THUMB = [0, 8, 8]


def curl(name, seq, sides):
    from jm_kit import monster
    count = 0
    for side, (fingers, thumb) in sides.items():
        sign = 1 if side == "L" else -1
        for finger in range(5):
            angles = thumb if finger == 0 else fingers
            axis = [0, 0, 1] if finger == 0 else [0, 1, 0]   # 엄지는 손바닥 앞으로, 나머지는 손바닥 쪽으로
            # 새끼 쪽으로 갈수록 조금 더 굽어야 자연스럽다
            more = 1.0 if finger == 0 else 1.0 + 0.12 * (finger - 1)
            for joint, deg in enumerate(angles or []):
                if deg:
                    bone = f"HandLoRA_Bip01_{side}_Finger{finger}{joint or ''}"
                    monster.rot_fix(name, seq, bone, axis, sign * deg * more)
                    count += 1
    return {"seq": seq, "bones": count}


def run(step, args):
    if step == "nh_curl":
        if args.get("relax"):
            return curl(args["name"], args["seq"], {s: (RELAX, RELAX_THUMB) for s in "LR"})
        return curl(args["name"], args["seq"], {"L": (args.get("left"), args.get("left_thumb")), "R": (args.get("right"), args.get("right_thumb"))})
    raise ValueError(f"모르는 단계: {step}")
