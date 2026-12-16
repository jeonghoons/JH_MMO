// make_shared.py가 만든 파일 — 손으로 고치지 않습니다.
window.UI_DATA = {
 "player": {
  "name": "Test1",
  "level": 12,
  "hp": 1240,
  "hpMax": 1600,
  "mp": 150,
  "mpMax": 210,
  "expPct": 42.5,
  "gold": 12450
 },
 "skills": [
  {
   "key": "1",
   "icon": "../../Icons/Skill/T_Icon_Skill_2002.png",
   "cd": 0
  },
  {
   "key": "2",
   "icon": "../../Icons/Skill/T_Icon_Skill_2003.png",
   "cd": 3.2,
   "cdPct": 40
  },
  {
   "key": "3",
   "icon": "../../Icons/Item/T_Icon_Item_8001.png",
   "count": 19,
   "cd": 0
  },
  {
   "key": "4",
   "icon": "../../Icons/Item/T_Icon_Item_8002.png",
   "count": 7,
   "cd": 0
  },
  {
   "key": "5",
   "icon": null,
   "cd": 0
  }
 ],
 "menu": [
  [
   "인벤토리",
   "I"
  ],
  [
   "퀘스트",
   "L"
  ],
  [
   "파티",
   "P"
  ],
  [
   "경매",
   "K"
  ],
  [
   "메뉴",
   "Esc"
  ]
 ],
 "questTracker": [
  [
   "초원 정리",
   "완료 가능"
  ],
  [
   "뿔 모으기",
   "6/10"
  ],
  [
   "던전의 군주",
   "0/1"
  ]
 ],
 "interact": "[F] 경매장: 경매 관리인",
 "mail": "수령함 2건",
 "notice": "경험치 +120",
 "equipLabels": [
  "머리",
  "상의",
  "하의",
  "장갑",
  "신발",
  "무기",
  "보조"
 ],
 "equip": [
  {
   "id": 1201,
   "name": "가죽 투구",
   "grade": "Uncommon",
   "slot": "Head",
   "atk": 0,
   "hp": 50,
   "mp": 20,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Head.png",
   "count": 1
  },
  {
   "id": 2201,
   "name": "가죽 상의",
   "grade": "Uncommon",
   "slot": "Top",
   "atk": 0,
   "hp": 50,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Top.png",
   "count": 1
  },
  {
   "id": 3101,
   "name": "천 하의",
   "grade": "Common",
   "slot": "Bottom",
   "atk": 0,
   "hp": 20,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../../Icons/T_Icon_00_Bottom.png",
   "count": 1
  },
  {
   "id": 4301,
   "name": "강철 장갑",
   "grade": "Rare",
   "slot": "Gloves",
   "atk": 10,
   "hp": 100,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_01_Gloves.png",
   "count": 1
  },
  {
   "id": 5201,
   "name": "가죽 장화",
   "grade": "Uncommon",
   "slot": "Boots",
   "atk": 0,
   "hp": 50,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Boots.png",
   "count": 1
  },
  {
   "id": 6301,
   "name": "강철 한손검",
   "grade": "Rare",
   "slot": "Weapon",
   "atk": 60,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_OneHandSword.png",
   "count": 1
  },
  null
 ],
 "bag": [
  {
   "id": 8001,
   "name": "HP 물약",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 5,
   "icon": "../../Icons/Item/T_Icon_Item_8001.png",
   "count": 19
  },
  {
   "id": 8002,
   "name": "MP 물약",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 5,
   "icon": "../../Icons/Item/T_Icon_Item_8002.png",
   "count": 7
  },
  {
   "id": 8051,
   "name": "거친 가죽 조각",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 10,
   "icon": "../../Icons/Item/T_Icon_Item_8051.png",
   "count": 42
  },
  {
   "id": 8052,
   "name": "뒤틀린 뿔",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../Icons/Item/T_Icon_Item_8052.png",
   "count": 6
  },
  {
   "id": 6201,
   "name": "가죽 한손검",
   "grade": "Uncommon",
   "slot": "Weapon",
   "atk": 30,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_OneHandSword.png",
   "count": 1
  },
  {
   "id": 6202,
   "name": "가죽 활",
   "grade": "Uncommon",
   "slot": "Weapon",
   "atk": 30,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Bow.png",
   "count": 1
  },
  {
   "id": 1301,
   "name": "강철 투구",
   "grade": "Rare",
   "slot": "Head",
   "atk": 0,
   "hp": 100,
   "mp": 50,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_Head.png",
   "count": 1
  },
  {
   "id": 2401,
   "name": "근위 상의",
   "grade": "Epic",
   "slot": "Top",
   "atk": 0,
   "hp": 200,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../../Icons/T_Icon_03_Top.png",
   "count": 1
  },
  {
   "id": 7201,
   "name": "가죽 방패",
   "grade": "Uncommon",
   "slot": "Offhand",
   "atk": 0,
   "hp": 100,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Shield.png",
   "count": 1
  },
  {
   "id": 5401,
   "name": "근위 장화",
   "grade": "Epic",
   "slot": "Boots",
   "atk": 0,
   "hp": 200,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../../Icons/T_Icon_03_Boots.png",
   "count": 1
  },
  {
   "id": 6403,
   "name": "근위 양손검",
   "grade": "Epic",
   "slot": "Weapon",
   "atk": 150,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../../Icons/T_Icon_03_TwoHandSword.png",
   "count": 1
  },
  {
   "id": 8003,
   "name": "큰 HP 물약",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 15,
   "icon": "../../Icons/Item/T_Icon_Item_8003.png",
   "count": 3
  },
  {
   "id": 3201,
   "name": "가죽 하의",
   "grade": "Uncommon",
   "slot": "Bottom",
   "atk": 0,
   "hp": 50,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Bottom.png",
   "count": 1
  },
  {
   "id": 4101,
   "name": "천 장갑",
   "grade": "Common",
   "slot": "Gloves",
   "atk": 0,
   "hp": 20,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../../Icons/T_Icon_00_Gloves.png",
   "count": 1
  },
  {
   "id": 8054,
   "name": "이끼 낀 돌조각",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 30,
   "icon": "../../Icons/Item/T_Icon_Item_8054.png",
   "count": 12
  },
  {
   "id": 6102,
   "name": "천 활",
   "grade": "Common",
   "slot": "Weapon",
   "atk": 10,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../../Icons/T_Icon_00_Bow.png",
   "count": 1
  },
  {
   "id": 1101,
   "name": "천 두건",
   "grade": "Common",
   "slot": "Head",
   "atk": 0,
   "hp": 20,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../../Icons/T_Icon_00_Head.png",
   "count": 1
  },
  {
   "id": 7301,
   "name": "강철 방패",
   "grade": "Rare",
   "slot": "Offhand",
   "atk": 0,
   "hp": 200,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_Shield.png",
   "count": 1
  },
  {
   "id": 8053,
   "name": "숲 군주의 송곳니",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../Icons/Item/T_Icon_Item_8053.png",
   "count": 2
  },
  {
   "id": 6303,
   "name": "강철 양손검",
   "grade": "Rare",
   "slot": "Weapon",
   "atk": 90,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_TwoHandSword.png",
   "count": 1
  },
  {
   "id": 2301,
   "name": "강철 상의",
   "grade": "Rare",
   "slot": "Top",
   "atk": 0,
   "hp": 100,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_Top.png",
   "count": 1
  },
  {
   "id": 8055,
   "name": "던전 군주의 문장",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../Icons/Item/T_Icon_Item_8055.png",
   "count": 1
  },
  null,
  null,
  null,
  null,
  null,
  null,
  null,
  null
 ],
 "bagUsed": 22,
 "bagMax": 30,
 "tooltipIndex": 5,
 "auctionTabs": [
  "검색",
  "등록",
  "내 등록",
  "수령함"
 ],
 "auctionFilters": [
  "전체",
  "머리",
  "상의",
  "하의",
  "장갑",
  "신발",
  "무기",
  "보조",
  "기타"
 ],
 "auctionSorts": [
  "단가",
  "총액",
  "남은 시간"
 ],
 "auctionRows": [
  {
   "id": 6301,
   "name": "강철 한손검",
   "grade": "Rare",
   "slot": "Weapon",
   "atk": 60,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_OneHandSword.png",
   "count": 1,
   "unit": 450,
   "total": 450,
   "remain": "23시간 12분"
  },
  {
   "id": 8001,
   "name": "HP 물약",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 5,
   "icon": "../../Icons/Item/T_Icon_Item_8001.png",
   "count": 20,
   "unit": 8,
   "total": 160,
   "remain": "11시간 40분"
  },
  {
   "id": 2401,
   "name": "근위 상의",
   "grade": "Epic",
   "slot": "Top",
   "atk": 0,
   "hp": 200,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../../Icons/T_Icon_03_Top.png",
   "count": 1,
   "unit": 1200,
   "total": 1200,
   "remain": "20시간 05분"
  },
  {
   "id": 6202,
   "name": "가죽 활",
   "grade": "Uncommon",
   "slot": "Weapon",
   "atk": 30,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 50,
   "icon": "../../../Icons/T_Icon_01_Bow.png",
   "count": 1,
   "unit": 160,
   "total": 160,
   "remain": "6시간 31분"
  },
  {
   "id": 8053,
   "name": "숲 군주의 송곳니",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 100,
   "icon": "../../Icons/Item/T_Icon_Item_8053.png",
   "count": 5,
   "unit": 90,
   "total": 450,
   "remain": "17시간 58분"
  },
  {
   "id": 1301,
   "name": "강철 투구",
   "grade": "Rare",
   "slot": "Head",
   "atk": 0,
   "hp": 100,
   "mp": 50,
   "lv": 1,
   "sell": 100,
   "icon": "../../../Icons/T_Icon_02_Head.png",
   "count": 1,
   "unit": 380,
   "total": 380,
   "remain": "2시간 10분"
  },
  {
   "id": 7401,
   "name": "근위 방패",
   "grade": "Epic",
   "slot": "Offhand",
   "atk": 0,
   "hp": 300,
   "mp": 0,
   "lv": 1,
   "sell": 300,
   "icon": "../../../Icons/T_Icon_03_Shield.png",
   "count": 1,
   "unit": 1500,
   "total": 1500,
   "remain": "22시간 47분"
  },
  {
   "id": 8052,
   "name": "뒤틀린 뿔",
   "grade": "Common",
   "slot": "None",
   "atk": 0,
   "hp": 0,
   "mp": 0,
   "lv": 1,
   "sell": 20,
   "icon": "../../Icons/Item/T_Icon_Item_8052.png",
   "count": 10,
   "unit": 25,
   "total": 250,
   "remain": "9시간 03분"
  }
 ],
 "auctionSelected": 1,
 "auctionPage": "1 / 3쪽 · 21건",
 "auctionInfo": "살 등록을 고르세요",
 "grades": {
  "Common": "#9D9D9D",
  "Uncommon": "#1EFF00",
  "Rare": "#0070DD",
  "Epic": "#A335EE"
 }
};
