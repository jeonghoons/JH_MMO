"""동문 수레길 바퀴 자국 데칼 마스크(사냥터 세 갈래 길 GP4, D-353).

세로(V)로 길게 이어지는 바퀴 자국 두 줄을 R 채널(불투명도)에 그린다. 가장자리는 잡음으로 흔들고,
위·아래 끝은 이어 붙여도 이음매가 보이지 않게 V 방향으로 반복되는 잡음을 쓴다. 지형 격자(1m)로는 폭 25cm 두 줄이
뭉개지므로 지면 레이어 대신 데칼로 깐다(D-353).
사용: python -I -X utf8 Tools/Art/wheel_rut_mask.py <출력 png>
"""
import math
import random
import sys

from PIL import Image, ImageFilter

W, H = 256, 1024          # 가로 = 길 폭 방향(데칼 폭 3.2m), 세로 = 길 방향(데칼 길이 8m)
RUTS = (0.32, 0.68)       # 두 줄 중심(가로 비율) — 바퀴 간격 약 1.2m
HALF = 0.055              # 한 줄 반폭(가로 비율) — 약 18cm
EDGE = 0.03               # 가장자리 흐림 폭


def periodic_noise(seed, n_waves=6):
    """V 방향으로 주기적인(이어 붙여도 맞는) 1차원 잡음."""
    rnd = random.Random(seed)
    waves = [(rnd.randint(1, 12), rnd.uniform(0, 2 * math.pi), rnd.uniform(0.3, 1.0)) for _ in range(n_waves)]
    total = sum(a for _, _, a in waves)
    return lambda v: sum(a * math.sin(2 * math.pi * k * v + p) for k, p, a in waves) / total


def main(out):
    img = Image.new("L", (W, H), 0)
    px = img.load()
    shifts = [periodic_noise(11 + i) for i in range(len(RUTS))]
    widths = [periodic_noise(31 + i) for i in range(len(RUTS))]
    depth = periodic_noise(51)
    rnd = random.Random(7)
    for y in range(H):
        v = y / H
        for x in range(W):
            u = x / W
            val = 0.0
            for i, c in enumerate(RUTS):
                cc = c + 0.012 * shifts[i](v)
                hw = HALF * (1.0 + 0.25 * widths[i](v))
                d = abs(u - cc)
                if d < hw + EDGE:
                    t = 1.0 if d <= hw else 1.0 - (d - hw) / EDGE
                    val = max(val, t)
            val *= 0.75 + 0.25 * depth(v)
            val *= 0.85 + 0.15 * rnd.random()          # 흙 알갱이
            px[x, y] = int(max(0.0, min(1.0, val)) * 255)
    img = img.filter(ImageFilter.GaussianBlur(1.2))
    img.save(out)
    print(out, img.size)


if __name__ == "__main__":
    main(sys.argv[1])
