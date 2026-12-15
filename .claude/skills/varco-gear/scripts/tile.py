"""mn_sheet 프레임 PNG(<base>_0.png, _1.png ...)를 한 줄로 이어 붙이고 시간 라벨을 단다(GP1).
사용: python -I -X utf8 tile.py <출력.png> <base 경로(확장자·번호 없이)> <t0> <t1> ...
여러 줄: 인자 사이에 ROW를 넣으면 다음 줄(Git Bash는 // 를 / 로 바꿈)."""
import sys
from PIL import Image, ImageDraw

out = sys.argv[1]
rows, cur = [], []
for a in sys.argv[2:]:
    if a in ("//", "/", "ROW"):
        rows.append(cur); cur = []
    else:
        cur.append(a)
rows.append(cur)
imgs = []
for r in rows:
    base, ts = r[0], r[1:]
    ims = []
    for i, t in enumerate(ts):
        im = Image.open(f"{base}_{i}.png").convert("RGB")
        ImageDraw.Draw(im).text((8, 8), f"{base.rsplit('/', 1)[-1].rsplit(chr(92), 1)[-1]}  t={t}", fill=(255, 255, 0))
        ims.append(im)
    w, h = ims[0].size
    row = Image.new("RGB", (w * len(ims), h))
    for i, im in enumerate(ims):
        row.paste(im, (w * i, 0))
    imgs.append(row)
W = max(r.size[0] for r in imgs)
sheet = Image.new("RGB", (W, sum(r.size[1] for r in imgs)))
y = 0
for r in imgs:
    sheet.paste(r, (0, y)); y += r.size[1]
sheet.save(out)
print(out, sheet.size)
