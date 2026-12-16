# UI10 목업 공통 재료 만들기: data.js(실제 ItemTable 이름·등급·아이콘으로 만든 가짜 화면 데이터) + character.png(인벤토리 캐릭터 그림 자리).
# 실행(저장소 루트): python -I -X utf8 SourceArt/UI/Concept/shared/make_shared.py
# bg.png(UI 없는 마을 화면 1920x1080)는 에디터에서 따로 찍어 이 폴더에 둡니다. PNG는 커밋하지 않습니다.
import csv
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", "..", ".."))


def icon_rel(path):
    # /Game/Equipment/_Icons/T_Icon_00_Head.T_Icon_00_Head -> ../../../Icons/T_Icon_00_Head.png (목업 html 기준)
    name = path.rsplit("/", 1)[-1].split(".")[0]
    if "/UI/Icons/Item/" in path:
        return "../../Icons/Item/" + name + ".png"
    return "../../../Icons/" + name + ".png"


items = {}
with open(os.path.join(ROOT, "Common/DataTable/ItemTable.csv"), encoding="utf-8-sig") as f:
    for r in csv.DictReader(f):
        items[int(r["Name"])] = {
            "id": int(r["Name"]), "name": r["DisplayName"], "grade": r["Grade"], "slot": r["Slot"],
            "atk": int(r["BonusAttackDamage"] or 0), "hp": int(r["BonusMaxHp"] or 0), "mp": int(r["BonusMaxMp"] or 0),
            "lv": int(r["RequiredLevel"] or 0), "sell": int(r["SellPrice"] or 0), "icon": icon_rel(r["Icon"]),
        }


def it(i, count=1):
    d = dict(items[i])
    d["count"] = count
    return d


# 장착 7칸(머리·상의·하의·장갑·신발·무기·보조) — 보조는 비어 있음(양손검이 아닌 한손검 장착)
equip = [it(1201), it(2201), it(3101), it(4301), it(5201), it(6301), None]
# 가방 30칸 중 22칸 사용
bag_ids = [(8001, 19), (8002, 7), (8051, 42), (8052, 6), (6201, 1), (6202, 1), (1301, 1), (2401, 1), (7201, 1),
           (5401, 1), (6403, 1), (8003, 3), (3201, 1), (4101, 1), (8054, 12), (6102, 1), (1101, 1), (7301, 1),
           (8053, 2), (6303, 1), (2301, 1), (8055, 1)]
bag = [it(i, c) for i, c in bag_ids] + [None] * (30 - len(bag_ids))

# 경매 검색 결과(단가·총액·남은 시간) — 한 쪽 8줄
auction = [
    (6301, 1, 450, "23시간 12분"), (8001, 20, 8, "11시간 40분"), (2401, 1, 1200, "20시간 05분"), (6202, 1, 160, "6시간 31분"),
    (8053, 5, 90, "17시간 58분"), (1301, 1, 380, "2시간 10분"), (7401, 1, 1500, "22시간 47분"), (8052, 10, 25, "9시간 03분"),
]
auction_rows = []
for i, c, unit, remain in auction:
    d = it(i, c)
    d.update({"unit": unit, "total": unit * c, "remain": remain})
    auction_rows.append(d)

data = {
    "player": {"name": "Test1", "level": 12, "hp": 1240, "hpMax": 1600, "mp": 150, "mpMax": 210, "expPct": 42.5,
               "gold": 12450},
    "skills": [  # 액티브 칸 1~5: 스킬 아이콘 / 소비 아이템 / 빈 칸
        {"key": "1", "icon": "../../Icons/Skill/T_Icon_Skill_2002.png", "cd": 0},
        {"key": "2", "icon": "../../Icons/Skill/T_Icon_Skill_2003.png", "cd": 3.2, "cdPct": 40},
        {"key": "3", "icon": items[8001]["icon"], "count": 19, "cd": 0},
        {"key": "4", "icon": items[8002]["icon"], "count": 7, "cd": 0},
        {"key": "5", "icon": None, "cd": 0},
    ],
    "menu": [["인벤토리", "I"], ["퀘스트", "L"], ["파티", "P"], ["경매", "K"], ["메뉴", "Esc"]],
    "questTracker": [["초원 정리", "완료 가능"], ["뿔 모으기", "6/10"], ["던전의 군주", "0/1"]],
    "interact": "[F] 경매장: 경매 관리인",
    "mail": "수령함 2건",
    "notice": "경험치 +120",
    "equipLabels": ["머리", "상의", "하의", "장갑", "신발", "무기", "보조"],
    "equip": equip,
    "bag": bag,
    "bagUsed": len(bag_ids),
    "bagMax": 30,
    "tooltipIndex": 5,  # 가방 6번째 칸(가죽 활)에 마우스를 올린 상태
    "auctionTabs": ["검색", "등록", "내 등록", "수령함"],
    "auctionFilters": ["전체", "머리", "상의", "하의", "장갑", "신발", "무기", "보조", "기타"],
    "auctionSorts": ["단가", "총액", "남은 시간"],
    "auctionRows": auction_rows,
    "auctionSelected": 1,
    "auctionPage": "1 / 3쪽 · 21건",
    "auctionInfo": "살 등록을 고르세요",
    "grades": {"Common": "#9D9D9D", "Uncommon": "#1EFF00", "Rare": "#0070DD", "Epic": "#A335EE"},
}
with open(os.path.join(HERE, "data.js"), "w", encoding="utf-8") as f:
    f.write("// make_shared.py가 만든 파일 — 손으로 고치지 않습니다.\nwindow.UI_DATA = ")
    json.dump(data, f, ensure_ascii=False, indent=1)
    f.write(";\n")

# 인벤토리 캐릭터 그림 자리: UI5 캡처에서 잘라 씀(로컬 캡처가 없으면 건너뜀)
src = os.path.join(ROOT, "UEClient/JM/Saved/MCShots/UI5/inv_female_equip_crop.png")
if os.path.exists(src):
    from PIL import Image
    Image.open(src).crop((102, 57, 279, 326)).save(os.path.join(HERE, "character.png"))
else:
    print("character.png 원본 없음:", src, file=sys.stderr)
print("ok")
