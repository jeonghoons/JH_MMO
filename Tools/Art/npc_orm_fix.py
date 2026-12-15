# VARCO 통짜 NPC의 ORM 금속성(B 채널) 정리 (GP5, D-352)
# VARCO가 사진에서 추정한 금속성은 피부·천·가죽에도 0.2~0.3이 들어가 UE에서 번들거린다.
# 규칙: 금속성 0.4 미만은 0, 0.4~0.6은 0→원값으로 서서히, 0.6 이상(판금 등)은 그대로.
#       피부색은 강제로 0, 금빛 장식은 원값 유지.
# 사용: python -I -X utf8 Tools/Art/npc_orm_fix.py <base_color.png> <orm.png> <out_orm.png>
import sys
import numpy as np
from PIL import Image


def hsv(rgb):
    mx = rgb.max(2); mn = rgb.min(2); d = mx - mn
    h = np.zeros_like(mx)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    m = d > 1e-6
    rr = m & (mx == r); gg = m & (mx == g) & ~rr; bb = m & ~rr & ~gg
    h[rr] = ((g - b)[rr] / d[rr]) % 6
    h[gg] = (b - r)[gg] / d[gg] + 2
    h[bb] = (r - g)[bb] / d[bb] + 4
    return h * 60, np.where(mx > 0, d / np.maximum(mx, 1e-6), 0), mx


def main(bc_path, orm_path, out_path):
    orm = np.asarray(Image.open(orm_path).convert("RGB")).astype(np.float32) / 255
    bc = np.asarray(Image.open(bc_path).convert("RGB").resize(orm.shape[1::-1], Image.BILINEAR)).astype(np.float32) / 255
    h, s, v = hsv(bc)
    m = orm[..., 2]
    ramp = np.clip((m - 0.4) / 0.2, 0, 1)
    skin = (h >= 5) & (h <= 35) & (s >= 0.15) & (s <= 0.6) & (v >= 0.45)
    gold = (h >= 30) & (h <= 60) & (s >= 0.4) & (v >= 0.4)
    new = np.where(gold, m, m * ramp)
    new = np.where(skin & ~gold, 0, new)
    out = orm.copy(); out[..., 2] = new
    Image.fromarray((out * 255 + 0.5).astype(np.uint8)).save(out_path)
    used = bc.sum(2) > 0.02
    print(f"금속성 평균 {m[used].mean():.3f} → {new[used].mean():.3f}, 피부 {skin[used].mean():.1%}, 금빛 {gold[used].mean():.1%}, 0.6 이상 유지 {(m[used] >= 0.6).mean():.1%}")


if __name__ == "__main__":
    main(*sys.argv[1:4])
