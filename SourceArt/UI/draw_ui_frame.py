# UI3 창 틀·칸 텍스처 초안(D-270): 어두운 가죽/철 바탕 + 금 테두리(커서와 같은 금색).
# UI10(2026-12-16) A안 다듬기: 금 채도·밝기 한 단계 낮춤, 모서리 장식은 왼쪽 위·오른쪽 아래만, 제목줄 높이 36(토큰 TitleBarHeight와 같게).
#   사양: SourceArt/UI/Concept/A_refined/tokens.md
# 결과(이 폴더 out/): T_UI_Window(9-slice, 128px·여백 24), T_UI_TitleBar, T_UI_Button, T_UI_Slot(테두리는 흰색 — UI가 등급 색을 곱함),
# mock.png(아이콘을 넣은 모의 창 — 승인용). 실행: python -I SourceArt/UI/draw_ui_frame.py (저장소 루트에서)
import os
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
ICONS = os.path.normpath(os.path.join(HERE, "..", "Icons"))
os.makedirs(OUT, exist_ok=True)
GOLD = (201, 163, 95, 255)
GOLD_DK = (110, 84, 48, 255)
GOLD_HI = (234, 215, 164, 255)
BG = (29, 25, 22, 240)
BG2 = (44, 38, 34, 240)
GRADE = {"Common": (0x9D, 0x9D, 0x9D), "Uncommon": (0x1E, 0xFF, 0x00), "Rare": (0x00, 0x70, 0xDD), "Epic": (0xA3, 0x35, 0xEE)}


def noise_fill(img, box, c1, c2, seed=1):
    # 가죽 느낌의 아주 약한 얼룩(세로 그라데이션 + 잡음)
    import random
    rnd = random.Random(seed)
    x0, y0, x1, y1 = box
    px = img.load()
    for y in range(y0, y1):
        t = (y - y0) / max(1, (y1 - y0 - 1))
        base = [int(c1[i] * (1 - t) + c2[i] * t) for i in range(4)]
        for x in range(x0, x1):
            n = rnd.randint(-5, 5)
            px[x, y] = (max(0, base[0] + n), max(0, base[1] + n), max(0, base[2] + n), base[3])


def window(size=128, m=24):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    noise_fill(img, (3, 3, size - 3, size - 3), BG2, BG)
    d = ImageDraw.Draw(img)
    d.rectangle([1, 1, size - 2, size - 2], outline=GOLD_DK, width=2)
    d.rectangle([3, 3, size - 4, size - 4], outline=GOLD, width=1)
    d.line([(4, 4), (size - 5, 4)], fill=GOLD_HI[:3] + (64,), width=1)
    # 왼쪽 위·오른쪽 아래 모서리 금 장식(여백 m 안에만 — 늘어나지 않음, UI10 A안에서 네 모서리 → 두 모서리)
    for cx, cy, sx, sy in ((0, 0, 1, 1), (size - 1, size - 1, -1, -1)):
        pts = [(cx + sx * 2, cy + sy * 2), (cx + sx * 16, cy + sy * 2), (cx + sx * 2, cy + sy * 16)]
        d.polygon(pts, fill=GOLD)
        d.polygon([(cx + sx * 4, cy + sy * 4), (cx + sx * 11, cy + sy * 4), (cx + sx * 4, cy + sy * 11)], fill=GOLD_HI)
    return img


def title_bar(w=256, h=36):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    noise_fill(img, (0, 0, w, h), (70, 56, 42, 245), (44, 36, 29, 245), seed=3)
    d = ImageDraw.Draw(img)
    d.line([(0, h - 2), (w, h - 2)], fill=GOLD, width=2)
    d.line([(0, h - 4), (w, h - 4)], fill=GOLD_DK, width=1)
    return img


# 버튼 상태별 바탕(UI11 U0): 보통·호버·누름·비활성 + 주 버튼(구매·확인 — 밝은 금) 보통·호버
BUTTON_FILL = {
    "normal": ((77, 64, 49, 255), (47, 40, 34, 255)),
    "hover": ((138, 109, 58, 255), (93, 74, 42, 255)),
    "pressed": ((40, 34, 28, 255), (66, 54, 40, 255)),      # 위가 어두움 = 눌려 들어감
    "disabled": ((52, 48, 44, 255), (40, 37, 34, 255)),
    "primary": ((214, 176, 102, 255), (150, 112, 52, 255)),
    "primary_hover": ((240, 206, 132, 255), (176, 134, 64, 255)),
}


def button(w=96, h=32, hover=False, state=None):
    state = state or ("hover" if hover else "normal")
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    top, bottom = BUTTON_FILL[state]
    noise_fill(img, (2, 2, w - 2, h - 2), top, bottom, seed=5)
    d = ImageDraw.Draw(img)
    rim = {"disabled": (96, 84, 66, 255), "primary": GOLD_HI, "primary_hover": (255, 236, 190, 255)}.get(state, GOLD)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=4, outline=rim, width=2)
    if state == "pressed":
        d.line([(4, h - 4), (w - 5, h - 4)], fill=GOLD_DK, width=1)
    elif state != "disabled":
        d.line([(4, 3), (w - 5, 3)], fill=(255, 245, 215, 255) if state.startswith("primary") else GOLD_HI, width=1)
    return img


def tab(w=96, h=32, selected=True):
    # 밑줄 탭(UI11 U0, B안): 바탕 투명, 고른 탭 = 아래 금 밑줄 3px + 아주 옅은 금빛, 호버 = 옅은 밑줄 1px. 9-slice 여백 8
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    if selected:
        for y in range(h - 14, h - 3):
            a = int(40 * (y - (h - 14)) / 11)
            d.line([(2, y), (w - 3, y)], fill=(201, 163, 95, a))
        d.rectangle([2, h - 3, w - 3, h - 1], fill=GOLD)
    else:
        d.line([(2, h - 1), (w - 3, h - 1)], fill=(201, 163, 95, 150))
    return img


def row_selected(w=64, h=32):
    # 고른 목록 줄(UI11 U0, C안 왼쪽 강조선): 흰 선 3px + 회색 바탕 — 위젯이 Row_Selected 색을 곱해 선 = 그 색, 바탕 = 그 색의 45%
    img = Image.new("RGBA", (w, h), (115, 115, 115, 255))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 2, h - 1], fill=(255, 255, 255, 255))
    return img


def slot_hover(size=64):
    # 칸 호버(UI11 U0): 칸과 같은 모양에 안쪽 빛 — 흰색이라 등급 색을 곱해도 됨
    img = slot(size)
    glow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.rectangle([4, 4, size - 5, size - 5], outline=(255, 255, 255, 200), width=4)
    glow = glow.filter(ImageFilter.GaussianBlur(3))
    img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    d.rectangle([1, 1, size - 2, size - 2], outline=(255, 255, 255, 255), width=2)
    return img


def slot(size=64):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, size - 1, size - 1], fill=(18, 16, 15, 230))
    # 테두리는 흰색 계열 — 위젯이 등급 색을 곱한다
    d.rectangle([1, 1, size - 2, size - 2], outline=(255, 255, 255, 255), width=2)
    d.rectangle([4, 4, size - 5, size - 5], outline=(255, 255, 255, 70), width=1)
    return img


def tint(img, rgb):
    r, g, b, a = img.split()
    px = img.load()
    out = Image.new("RGBA", img.size)
    po = out.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            pr, pg, pb, pa = px[x, y]
            if pr > 200 and pg > 200 and pb > 200:   # 흰 테두리만 등급 색
                po[x, y] = (rgb[0], rgb[1], rgb[2], pa)
            else:
                po[x, y] = (pr, pg, pb, pa)
    return out


def nine(img, w, h, m=24):
    # 9-slice 늘이기(미리보기용)
    W, H = img.size
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    xs = [(0, m, 0, m), (m, W - m, m, w - m), (W - m, W, w - m, w)]
    ys = [(0, m, 0, m), (m, H - m, m, h - m), (H - m, H, h - m, h)]
    for sx0, sx1, dx0, dx1 in xs:
        for sy0, sy1, dy0, dy1 in ys:
            part = img.crop((sx0, sy0, sx1, sy1)).resize((max(1, dx1 - dx0), max(1, dy1 - dy0)), Image.NEAREST)
            out.alpha_composite(part, (dx0, dy0))
    return out


def bar_frame(w=64, h=24):
    # 상태 바 틀(UI11 U1): 어두운 홈 + 금 테두리 1px + 위 그늘. 9-slice 여백 6
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=3, fill=(14, 12, 10, 230), outline=(110, 84, 48, 255), width=1)
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=2, outline=(201, 163, 95, 200), width=1)
    d.line([(3, 2), (w - 4, 2)], fill=(0, 0, 0, 160))
    return img


def bar_fill(w=64, h=24):
    # 상태 바 채움(UI11 U1): 흰색 세로 2단(위 밝음 → 아래 72%) + 위 하이라이트 — 위젯이 바 색을 곱한다. 9-slice 여백 4
    # 가장자리 2px는 투명 — 바가 가득 차도 아래 틀(BarFrame)의 금테가 보이게
    e = 2
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y in range(e, h - e):
        t = (y - e) / (h - 2 * e - 1)
        v = int(255 * (1.0 - 0.28 * t)) if t > 0.45 else 255
        for x in range(e, w - e):
            px[x, y] = (v, v, v, 255)
    d = ImageDraw.Draw(img)
    d.line([(e, e), (w - e - 1, e)], fill=(255, 255, 255, 255))
    d.line([(e, h - e - 1), (w - e - 1, h - e - 1)], fill=(150, 150, 150, 255))
    return img


def keycap(size=28):
    # 키 상자(UI11 U1 — [F] 상호작용·메뉴 단축키): 어두운 판 + 금 테두리 + 아래 두꺼운 그늘. 9-slice 여백 7
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 2, size - 1, size - 1], radius=5, fill=(10, 8, 6, 220))
    d.rounded_rectangle([0, 0, size - 1, size - 3], radius=5, fill=(48, 40, 32, 240), outline=GOLD, width=1)
    d.line([(4, 2), (size - 5, 2)], fill=(234, 215, 164, 120))
    return img


def fade_panel(w=128, h=32, side="left"):
    # 게임 화면 위 글자 받침(UI11 U1 — 퀘스트 추적기·알림 띠): 가운데 어둡고 한쪽(side)으로 투명해짐. 9-slice 없이 늘임
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for x in range(w):
        t = x / (w - 1)
        a = t if side == "left" else 1 - t          # left = 왼쪽이 투명
        a = int(170 * min(1.0, a * 1.6))
        for y in range(h):
            px[x, y] = (8, 6, 4, a)
    return img


COOLDOWN_GRID = 8          # 8×8 = 64장(SkillSlotWidget의 CooldownFrames와 같게)


def cooldown_atlas(cell=64):
    # 쿨타임 원형 쓸기(UI11 U1): 칸 i = 남은 비율 1 - i/63. 위(12시)에서 시계 방향으로 남은 만큼 어둡게 + 경계 금선.
    # 위젯이 UV 영역으로 한 칸만 보여 준다(머티리얼 없이)
    import math
    n = COOLDOWN_GRID * COOLDOWN_GRID
    big = 4                                   # 4배로 그린 뒤 줄여 경계를 부드럽게
    atlas = Image.new("RGBA", (cell * COOLDOWN_GRID, cell * COOLDOWN_GRID), (0, 0, 0, 0))
    for i in range(n):
        remain = 1.0 - i / (n - 1)
        c = cell * big
        img = Image.new("RGBA", (c, c), (0, 0, 0, 0))
        d = ImageDraw.Draw(img)
        if remain > 0:
            # PIL 각도: 0 = 3시, 시계 방향. 12시(-90)부터 남은 만큼 — 지나간 부분은 밝게, 남은 부분이 어둡게
            start = -90 + 360 * (1 - remain)
            d.pieslice([-c, -c, 2 * c, 2 * c], start=start, end=270, fill=(0, 0, 0, 170))
            if remain < 1.0:
                ang = math.radians(start)
                d.line([(c / 2, c / 2), (c / 2 + math.cos(ang) * c, c / 2 + math.sin(ang) * c)], fill=(234, 215, 164, 200), width=big * 2)
        img = img.resize((cell, cell), Image.LANCZOS)
        atlas.alpha_composite(img, ((i % COOLDOWN_GRID) * cell, (i // COOLDOWN_GRID) * cell))
    return atlas


def sheet_u0():
    # U0 확인용 시트(out/sheet_u0.png): 버튼 6상태·탭·고른 줄·칸 호버를 창 바탕 위에
    bg = nine(window(), 760, 300)
    d = ImageDraw.Draw(bg)
    for i, st in enumerate(BUTTON_FILL):
        bg.alpha_composite(nine(button(state=st), 110, 34, 8), (24 + i * 120, 24))
        d.text((30 + i * 120, 62), st, fill=(230, 220, 200, 255))
    for i, sel in enumerate((True, False, False)):
        t = nine(tab(selected=sel), 96, 32, 8) if i < 2 else Image.new("RGBA", (96, 32))
        bg.alpha_composite(t, (24 + i * 100, 96))
        d.text((44 + i * 100, 104), ["selected", "hover", "normal"][i], fill=(236, 220, 176, 255))
    tint_sel = Image.new("RGBA", (300, 32), (201, 163, 95, 255))
    rs = row_selected().resize((300, 32))
    from PIL import ImageChops
    bg.alpha_composite(ImageChops.multiply(rs, tint_sel), (24, 150))
    d.text((40, 158), "row selected (x Row_Selected)", fill=(243, 220, 152, 255))
    bg.alpha_composite(Image.new("RGBA", (300, 32), (58, 52, 46, 255)), (24, 186))
    d.text((40, 194), "row", fill=(241, 236, 226, 255))
    for i, (img, gr) in enumerate(((slot(), "Rare"), (slot_hover(), "Rare"), (slot(), "Epic"), (slot_hover(), "Epic"))):
        bg.alpha_composite(tint(img, GRADE[gr]), (360 + i * 76, 150))
    bg.save(os.path.join(OUT, "sheet_u0.png"))


def sheet_u1():
    # U1 확인용 시트(out/sheet_u1.png): HP·MP·EXP 바(틀 + 채움 × 색 + 지연 바), 키 상자, 받침
    from PIL import ImageChops
    bg = Image.new("RGBA", (760, 240), (150, 140, 110, 255))
    d = ImageDraw.Draw(bg)
    for i, (col, ratio, trail) in enumerate((((200, 40, 40), 0.62, 0.8), ((50, 110, 220), 0.7, 0.7), ((220, 180, 70), 0.425, 0.425))):
        y = 20 + i * 36
        bg.alpha_composite(nine(bar_frame(), 380, 24, 6), (20, y))
        if trail > ratio:
            bg.alpha_composite(nine(bar_fill(), int(372 * trail), 18, 4), (24, y + 3))
        fill = ImageChops.multiply(nine(bar_fill(), int(372 * ratio), 18, 4), Image.new("RGBA", (int(372 * ratio), 18), col + (255,)))
        bg.alpha_composite(fill, (24, y + 3))
    bg.alpha_composite(fade_panel().resize((300, 90)), (440, 20))
    for i, t in enumerate(["Quest", "Wolf 3/10", "Boss 0/1"]):
        d.text((560, 26 + i * 26), t, fill=(240, 235, 225, 255))
    bg.alpha_composite(nine(keycap(), 30, 30, 7), (20, 150))
    d.text((31, 158), "F", fill=(243, 220, 152, 255))
    d.text((60, 158), "Auction: keeper", fill=(240, 235, 225, 255))
    bg.save(os.path.join(OUT, "sheet_u1.png"))


def main():
    win, tb, bt, sl = window(), title_bar(), button(), slot()
    win.save(os.path.join(OUT, "T_UI_Window.png"))
    tb.save(os.path.join(OUT, "T_UI_TitleBar.png"))
    bt.save(os.path.join(OUT, "T_UI_Button.png"))
    button(hover=True).save(os.path.join(OUT, "T_UI_Button_Hover.png"))
    sl.save(os.path.join(OUT, "T_UI_Slot.png"))
    # UI11 U0
    for st, name in (("pressed", "Pressed"), ("disabled", "Disabled"), ("primary", "Primary"), ("primary_hover", "Primary_Hover")):
        button(state=st).save(os.path.join(OUT, f"T_UI_Button_{name}.png"))
    tab(selected=True).save(os.path.join(OUT, "T_UI_Tab_Selected.png"))
    tab(selected=False).save(os.path.join(OUT, "T_UI_Tab_Hover.png"))
    row_selected().save(os.path.join(OUT, "T_UI_Row_Selected.png"))
    slot_hover().save(os.path.join(OUT, "T_UI_Slot_Hover.png"))
    sheet_u0()
    # UI11 U1
    bar_frame().save(os.path.join(OUT, "T_UI_BarFrame.png"))
    bar_fill().save(os.path.join(OUT, "T_UI_BarFill.png"))
    keycap().save(os.path.join(OUT, "T_UI_KeyCap.png"))
    fade_panel(side="left").save(os.path.join(OUT, "T_UI_FadePanel.png"))
    cooldown_atlas().save(os.path.join(OUT, "T_UI_CooldownAtlas.png"))
    sheet_u1()
    # 모의 창
    mock = Image.new("RGBA", (900, 560), (96, 110, 84, 255))
    panel = nine(win, 520, 500)
    mock.alpha_composite(panel, (30, 30))
    mock.alpha_composite(tb.resize((500, 40)), (40, 40))
    d = ImageDraw.Draw(mock)
    d.text((58, 52), "Inventory (title = Noto Serif KR)", fill=(240, 220, 170, 255))
    xb = button(28, 26)
    mock.alpha_composite(xb, (510, 46))
    d.text((520, 51), "X", fill=(240, 220, 170, 255))
    icons = ["T_Icon_00_Top.png", "T_Icon_01_OneHandSword.png", "T_Icon_02_Head.png", "T_Icon_03_Bow.png",
             "T_Icon_00_Boots.png", "T_Icon_01_Shield.png", "T_Icon_02_TwoHandSword.png", "T_Icon_03_Top.png"]
    grades = ["Common", "Uncommon", "Rare", "Epic"] * 2
    for i, (ic, gr) in enumerate(zip(icons, grades)):
        x, y = 60 + (i % 4) * 76, 110 + (i // 4) * 76
        mock.alpha_composite(tint(sl, GRADE[gr]), (x, y))
        p = os.path.join(ICONS, ic)
        if os.path.isfile(p):
            mock.alpha_composite(Image.open(p).convert("RGBA").resize((54, 54), Image.LANCZOS), (x + 5, y + 5))
    for i, gr in enumerate(["Common", "Uncommon", "Rare", "Epic"]):
        d.text((60 + i * 76, 270), gr, fill=GRADE[gr] + (255,))
    mock.alpha_composite(bt, (60, 470))
    d.text((90, 478), "Button", fill=(240, 220, 170, 255))
    mock.alpha_composite(button(hover=True), (170, 470))
    d.text((195, 478), "Hover", fill=(240, 220, 170, 255))
    # 경매 줄 예시: 아이콘 + 등급 테두리 + 글자
    for i, (ic, gr) in enumerate([("T_Icon_02_OneHandSword.png", "Rare"), ("T_Icon_03_Head.png", "Epic")]):
        y = 310 + i * 60
        d.rectangle([60, y, 520, y + 52], fill=(40, 35, 31, 255), outline=GOLD_DK)
        mock.alpha_composite(tint(sl, GRADE[gr]).resize((48, 48)), (64, y + 2))
        p = os.path.join(ICONS, ic)
        if os.path.isfile(p):
            mock.alpha_composite(Image.open(p).convert("RGBA").resize((40, 40), Image.LANCZOS), (68, y + 6))
        d.text((124, y + 18), f"auction row  ({gr})   x1   12,000 G", fill=(230, 225, 210, 255))
    # 오른쪽: 원본 텍스처 확대
    mock.alpha_composite(win.resize((256, 256), Image.NEAREST), (600, 30))
    d.text((600, 292), "T_UI_Window 128px (9-slice margin 24)", fill=(0, 0, 0, 255))
    mock.alpha_composite(sl.resize((128, 128), Image.NEAREST), (600, 320))
    d.text((600, 452), "T_UI_Slot 64px (white = grade tint)", fill=(0, 0, 0, 255))
    mock.save(os.path.join(HERE, "mock.png"))
    print("ok", OUT)


if __name__ == "__main__":
    main()
