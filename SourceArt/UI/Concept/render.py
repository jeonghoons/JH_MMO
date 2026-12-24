# UI10 목업 렌더: 안 폴더의 hud/inventory/auction.html을 로컬 Chrome 헤드리스로 1920x1080 PNG로 찍습니다.
# 세 안을 모두 이 스크립트 하나로 찍어 조건을 같게 둡니다. 글꼴 검사도 합니다(shared/check.js가 제목에 결과를 씀).
# 실행(저장소 루트): python -I -X utf8 SourceArt/UI/Concept/render.py [안 폴더 ...]   (없으면 모든 안)
# 결과: SourceArt/UI/Concept/out/<안>_<화면>.png (저장소에 커밋된 시안 그림)
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
SCREENS = ("hud", "inventory", "auction")
FLAGS = ["--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
         "--allow-file-access-from-files", "--virtual-time-budget=4000", "--window-size=1920,1080"]


def concepts(args):
    if args:
        return args
    return sorted(d for d in os.listdir(HERE) if os.path.isfile(os.path.join(HERE, d, "hud.html")))


def url(path):
    return "file:///" + path.replace("\\", "/")


def main():
    os.makedirs(OUT, exist_ok=True)
    failed = 0
    for c in concepts(sys.argv[1:]):
        for s in SCREENS:
            html = os.path.join(HERE, c, s + ".html")
            if not os.path.exists(html):
                print(f"[없음] {c}/{s}.html")
                failed += 1
                continue
            png = os.path.join(OUT, f"{c}_{s}.png")
            with tempfile.TemporaryDirectory() as prof:
                prof_flag = "--user-data-dir=" + prof
                subprocess.run([CHROME, *FLAGS, prof_flag, "--screenshot=" + png, url(html)],
                               capture_output=True, timeout=120)
                dom = subprocess.run([CHROME, *FLAGS, prof_flag, "--dump-dom", url(html)],
                                     capture_output=True, timeout=120).stdout.decode("utf-8", "replace")
            m = re.search(r"<title>(.*?)</title>", dom, re.S)
            title = m.group(1).strip() if m else "(제목 없음 — check.js를 읽지 않음)"
            ok = os.path.exists(png) and "fonts:ok" in title
            failed += 0 if ok else 1
            print(f"[{'통과' if ok else '확인'}] {c}/{s} → {os.path.relpath(png, HERE)} · {title}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
