"""IT1 기획 설계안 수치 검사기 (Docs/Design/Balance.md).

원칙(2026-11-22 사용자): 포트폴리오용이라 수치는 쉬운 숫자로 먼저 정하고, 목표 플레이 시간은 두지 않는다.
이 스크립트는 맨 위의 쉬운 숫자를 그대로 쓰고, 전투 감각(처치 시간·맞아 죽는 시간·무기 비교)만 계산·검사한다.
몬스터 HP·공격력만 전투 감각 기준에서 계산하고 HP는 50, 공격력은 10 단위로 반올림한다.

결과:
  Tools/Balance/preview/*.csv      — 뒤 항목(A2.3b·IT3·WT1·Q1)이 Common/DataTable에 옮길 값의 미리보기
  Tools/Balance/preview/report.md  — 검사표
  Tools/Balance/preview/dash_*.json — 그래프 페이지(claude.ai Data 아티팩트)가 읽는 데이터

표준 라이브러리만 씁니다. 실행: python -I Tools/Balance/balance.py
  --write  : 위 미리보기를 만든 뒤 Common/DataTable의 해당 CSV에 이 스크립트가 맡은 수치 열만 덮어쓰고 바뀐 줄을 보여 준다(A2.3b).
             외형·경로 열(Mesh, Fx, Montage, Icon …)과 맡지 않은 열은 그대로 둔다. 새 열은 정해진 자리에 끼워 넣는다.
             예외: SKILL_ASSET_FILL의 외형 값은 그 칸이 비어 있을 때만 채운다(이미 있는 값은 덮지 않음).
             같은 CSV에 다시 돌려도 결과가 같다 — 다른 줄에서 CSV를 고친 뒤 합칠 때는 그쪽 CSV에 다시 돌리면 된다.
  --diff   : --write가 바꿀 줄만 보여 주고 CSV는 쓰지 않는다(preview/ 파일은 다시 쓴다).
  지금 --write가 맡는 테이블: PlayerStatTable·MonsterTable·SkillTable·MonsterSkillTable·MonsterPhaseTable·ItemTable·ShopTable·DropTable·QuestTable.
"""
import csv
import difflib
import io
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "preview")
DATA = os.path.normpath(os.path.join(HERE, "..", "..", "Common", "DataTable"))

# ============================================================ 쉬운 숫자 (여기만 고침)
LEVEL_MAX = 30


def exp_to_next(lv):          # 다음 레벨까지 경험치 = 500 × 레벨
    return 500 * lv if lv < LEVEL_MAX else 0


def base_stat(lv):            # (HP, 공격력, MP) = 500 + 100/레벨, 0 + 2/레벨, 100 + 10/레벨
    return (500 + 100 * (lv - 1), 2 * (lv - 1), 100 + 10 * (lv - 1))


# 회복. 전투 = 마지막으로 때리거나 맞은 뒤 5초
COMBAT_HOLD_SEC = 5
MP_REGEN_COMBAT, MP_REGEN_IDLE = 0.01, 0.05          # MP: 초당 최대치 대비
HP_REGEN_TICK_SEC, HP_REGEN_TICK_RATE = 5, 0.20      # HP: 전투 밖에서만 5초마다 최대치의 20% (D-253 사용자 결정)

# 장비 등급 00~03과 교체 레벨(D-251)
GRADES = [0, 1, 2, 3]
GRADE_SWITCH_LV = {0: 1, 1: 10, 2: 20, 3: 30}
GRADE_ENUM = {0: "Common", 1: "Uncommon", 2: "Rare", 3: "Epic"}       # Epic = 새 값(IT3)
TIER_ENUM = {0: "Cloth", 1: "Leather", 2: "Plate", 3: "Ornate"}       # Ornate = 새 값(IT3)
GRADE_WORD = {0: "천", 1: "가죽", 2: "강철", 3: "근위"}

ARMOR_HP = [20, 50, 100, 200]            # 투구·상의·하의·장갑·신발 각각 최대 HP
SHIELD_HP = [50, 100, 200, 300]          # 방패 최대 HP
WEAPON_ATK = {                           # 무기 공격력
    "Sword": [10, 30, 60, 100],
    "Bow": [10, 30, 60, 100],
    "TwoHandSword": [10, 40, 90, 150],
}
HEAD_MP = [0, 20, 50, 100]               # 투구 추가 능력치: 최대 MP
GLOVES_ATK = [0, 5, 10, 20]              # 장갑 추가 능력치: 공격력
SELL_PRICE = [20, 50, 100, 300]          # 장비 판매가
SHOP_GEAR_BUY = 100                      # 상점은 00등급만 판다

# 스킬. 피해 = BaseDamage + 공격력 × AttackScale / 100 (AttackScale = 새 열 제안, 100이면 지금 공식과 같음 — D-112)
SKILLS = {
    # id: (무기, 슬롯, BaseDamage, AnimMs, CooldownMs, MpCost, 맞는 횟수, AttackScale%)
    # SK2(D-278): 무기마다 기본 공격(슬롯 0) + 스킬1(1) + 스킬2(2). AnimMs는 새 행을 만들 때만 쓰는 값이고, 행이 있으면 apply_exported_timing이 CSV 값으로 바꾼다
    2001: ("Sword", 0, 50, 1500, 0, 0, 1, 100),
    2002: ("Sword", 1, 80, 1733, 5000, 15, 1, 100),     # 스킬1 앞 부채꼴(AM_OneHandSword_Skill1 = Attack3, 1.733초)
    2003: ("Sword", 2, 150, 2333, 8000, 30, 1, 100),    # 스킬2 도약 내려찍기(옛 2002 동작)
    3001: ("Bow", 0, 40, 1733, 0, 0, 1, 80),
    3002: ("Bow", 1, 30, 700, 5000, 20, 3, 30),   # 장판 3초 × 1초 틱(틱마다 공격력 30% → 3틱 90%)
    3003: ("Bow", 2, 100, 700, 12000, 30, 1, 60),     # 스킬2 빛의 화살(Pierce) — 허수아비 1마리 기준 1회
    4001: ("TwoHandSword", 0, 60, 1267, 0, 0, 1, 100),   # AnimMs = AM_TwoHandSword_Attack 몽타주 길이 1.267초 (WT1)
    4002: ("TwoHandSword", 1, 100, 1867, 6000, 30, 1, 100),  # AnimMs = AM_TwoHandSword_Skill1 1.867초 (WT1)
    4003: ("TwoHandSword", 2, 200, 2167, 10000, 40, 1, 100),  # 스킬2 점프 내려찍기(AM_TwoHandSword_Skill2 = JumpAttack, 2.167초)
}
WEAPON_SKILLS = {"Sword": (2001, [2002, 2003]), "Bow": (3001, [3002, 3003]), "TwoHandSword": (4001, [4002, 4003])}

_ANIM = "/Game/Character/Mannequin/Anims/"
# SK2: 이 스크립트가 맡는 스킬 구조 칸(기존 행도 덮음). HitDelayMs·MoveLockMs·AnimMs는 ExportSkillTiming이 몽타주에서 쓰므로 여기 없음.
SKILL_SHAPE = {
    1001: dict(TargetingType="Targeted", HitShape="Sector", CastRange=200, Radius=150, Angle=180),   # 근접 단일 타겟팅 + 헛스윙
    2001: dict(TargetingType="Targeted", HitShape="Sector", CastRange=250, Radius=190, Angle=180),
    2002: dict(TargetingType="NonTargeted", HitShape="Sector", CastRange=0, Radius=250, Angle=180, AimMaxMs=0,
               Montage=_ANIM + "OneHandSword/AM_OneHandSword_Skill1.AM_OneHandSword_Skill1", Icon="/Game/UI/Icons/Skill/T_Icon_Skill_2002.T_Icon_Skill_2002",
               Fx="/Game/FX/AoE/NS_AoE_Slash_Sword.NS_AoE_Slash_Sword", FxBaseRadius=250),   # 베기 끝이 250cm(판정 반지름)·앞 180도에서 멈추게 만든 이펙트
    2003: dict(TargetingType="NonTargeted", HitShape="Sector", CastRange=0, Radius=300, Angle=360, AimMaxMs=0,
               Montage=_ANIM + "OneHandSword/AM_OneHandSword_Skill2.AM_OneHandSword_Skill2",
               # 옛 2002(도약 내려찍기)의 외형을 그대로 가져옴
               Fx="/Game/FX/AoE/NS_AoE_Slam_Sword.NS_AoE_Slam_Sword", FxBaseRadius=300,   # 고리 끝이 300cm(판정 반지름)에서 멈추게 만든 이펙트
               HitFx="/Game/FX/Hit/P_Hit_Slash_Heavy.P_Hit_Slash_Heavy",
               Icon="/Game/UI/Icons/Skill/T_Icon_Skill_2003.T_Icon_Skill_2003"),
    3002: dict(AimMaxMs=10000, Icon="/Game/UI/Icons/Skill/T_Icon_Skill_3002.T_Icon_Skill_3002"),
    3003: dict(TargetingType="NonTargeted", HitShape="Pierce", CastRange=0, Radius=0, Angle=0, Range=2500, Width=150,
               ProjSpeed=1000, AimMaxMs=10000, AimMoveSpeedMul="0.4", HitFx="/Game/FX/Hit/P_Hit_Arrow.P_Hit_Arrow",
               # 빛의 화살: 모양 전체가 나이아가라 안에 있어 ProjMesh를 쓰지 않는다. 폭은 판정(Width 150)에 맞춰 만들었다. 출발 = 시전자 중심 + 앞 40cm(서버·클라 공용)
               ProjMesh="", ProjMeshScale="1.0", ProjStartScale="1.0", ProjGrowMs=0, ProjStartFwdCm=40,
               Fx="/Game/FX/Proj/NS_Proj_LightArrow.NS_Proj_LightArrow",
               Montage=_ANIM + "Bow/AM_Bow_Skill1.AM_Bow_Skill1", Icon="/Game/UI/Icons/Skill/T_Icon_Skill_3003.T_Icon_Skill_3003"),
    4001: dict(TargetingType="Targeted", HitShape="Sector", CastRange=350, Radius=230, Angle=180),
    4002: dict(TargetingType="NonTargeted", HitShape="Sector", CastRange=0, Radius=350, Angle=270, AimMaxMs=0,
               Fx="/Game/FX/AoE/NS_AoE_Slash_GreatSword.NS_AoE_Slash_GreatSword", FxBaseRadius=350, Icon="/Game/UI/Icons/Skill/T_Icon_Skill_4002.T_Icon_Skill_4002"),   # 베기 끝이 350cm(판정 반지름)·270도에서 멈추게 만든 이펙트
    4003: dict(TargetingType="NonTargeted", HitShape="Sector", CastRange=0, Radius=450, Angle=360, AimMaxMs=0,
               Montage=_ANIM + "TwoHandSword/AM_TwoHandSword_Skill2.AM_TwoHandSword_Skill2",
               Fx="/Game/FX/AoE/NS_AoE_Slam_Earth.NS_AoE_Slam_Earth", FxBaseRadius=450,   # 고리·균열 끝이 450cm(판정 반지름)에서 멈추게 만든 이펙트
               HitFx="/Game/FX/Hit/P_Hit_Slash_Heavy.P_Hit_Slash_Heavy", Icon="/Game/UI/Icons/Skill/T_Icon_Skill_4003.T_Icon_Skill_4003"),
}
# 새 행·동작이 바뀐 행의 판정 시각 임시값(HitDelayMs, MoveLockMs) — 몽타주를 만든 뒤 ExportSkillTiming이 덮는다(그때 이 값을 지움)
SKILL_TIMING_INIT = {}   # SK2 몽타주를 만들고 ExportSkillTiming(2026-11-23)으로 확정해 비움

# 몬스터: 경험치는 쉬운 숫자로 고정. HP·공격력은 전투 감각 기준(기준 플레이어 = 그 대역 레벨 + 그 등급 전신, 한손검 + 방패)
MONSTER_BASE_DAMAGE = 10                 # 9001~9005 BaseDamage 모두 10 (한 대 피해 = 공격력 + 10)
ELITE_MONSTERS = (1008,)                 # 정예: 보스가 아니지만 경직이 없고, 처치 시간 기준이 길다
ELITE_ATTACK_SPEED = 0.7                 # 정예는 시전을 천천히 해 보고 피할 틈을 준다
MONSTER_ATTACK_SPEED = {False: 1.0, True: 0.5}   # MonsterTable.AttackSpeed — 우두머리는 2초에 한 번, 대신 한 대가 셈
MONSTER_ANIM_SEC = 1.0                   # 몬스터 공격 AnimMs 1000 (공격 간격 = AnimMs ÷ AttackSpeed, 경직은 빼고 계산)
MONSTER_HIT_STUN_MS = {False: 800, True: 0}      # MonsterTable.HitStunMs — 일반 800 그대로, 우두머리 0(묶어 두지 못하게)
MONSTER_SKILL_IDS = (9001, 9002, 9003, 9004, 9005)   # 동작이 1초인 근접 몬스터의 기본 공격 스킬(모두 BaseDamage = MONSTER_BASE_DAMAGE)
# --write가 SkillTable의 클라이언트 전용 외형 칸을 채우는 값(D-254). 칸이 비어 있을 때만 쓴다 — 이미 다른 값이 있으면 그대로 둔다.
_MON = "/Game/Character/Monster/"
SKILL_ASSET_FILL = {
    1001: {"HitFx": "/Game/FX/Hit/P_Hit_Blunt.P_Hit_Blunt"},     # 맨손: 피격자 위치 1회
    2001: {"HitFx": "/Game/FX/Hit/P_Hit_Slash.P_Hit_Slash"},     # 검 기본 공격
    3001: {"HitFx": "/Game/FX/Hit/P_Hit_Arrow.P_Hit_Arrow",      # 활 기본 공격: 맞은 자리
           "Fx": "/Game/FX/Proj/P_Proj_Arrow.P_Proj_Arrow",      # 화살의 빛과 꼬리
           "ProjMesh": "/Game/Equipment/_Shared/SM_Arrow.SM_Arrow"},     # 화살 몸체
    # D-268(2026-11-22 무기별 사전 점검): 스킬1 피격·광역 이펙트 — FX_CATALOG 채택분 중 뜻·구분·재생 길이 기준으로 고름
    2002: {"HitFx": "/Game/FX/Hit/P_Hit_Slash_Heavy.P_Hit_Slash_Heavy"},   # 검 강타격 — 스킬 피격(FX_REVIEW 12)
    3002: {"HitFx": "/Game/FX/Hit/P_Hit_Arrow_Light.P_Hit_Arrow_Light"},   # 화살 명중 경량 — 장판 틱
    4002: {"Fx": "/Game/FX/AoE/P_AoE_Slam_Fire.P_AoE_Slam_Fire",          # 양손 무기 강타(1~2초) — Spin_Loop는 5.8초라 회전 뒤에 남아 탈락
           # FxBaseRadius 400(원본 범위 800 / 2)은 칸이 0이라 빈 칸 채우기가 안 되므로 CSV에 직접 씀
           "HitFx": "/Game/FX/Hit/P_Hit_Slash_Heavy.P_Hit_Slash_Heavy"},
    # 몬스터 AI 유형(D-334, 임시 — PIE에서 교체 요청 받음): 1006 돌 던지기 = 연기 꼬리 + 바위 메시, 유도 마법 = 빛나는 돌 파편
    9006: {"Montage": "/Game/Character/Rampage/AM_Rampage_RockToss.AM_Rampage_RockToss",
           "Fx": "/Game/FX/Proj/P_Proj_Rock.P_Proj_Rock",
           "ProjMesh": "/Game/ParagonRampage/Characters/Heroes/Rampage/Meshes/Rocks/SM_Rock_To_Hold.SM_Rock_To_Hold",
           "HitFx": "/Game/FX/Hit/P_Hit_Blunt.P_Hit_Blunt"},
    # 사냥터 세 갈래 길(D-353, 제안 §4): 비어 있던 몬스터 기본 공격·보스 패턴의 명중 효과 — 피해가 확정된 SC_DAMAGE에서만 재생
    9001: {"HitFx": "/Game/FX/Hit/P_Hit_Slash.P_Hit_Slash"},              # 늑대 물기
    9002: {"HitFx": "/Game/FX/Hit/P_Hit_Blunt.P_Hit_Blunt"},              # 짐승인 주먹
    9003: {"HitFx": "/Game/FX/Hit/P_Hit_Blunt_Crit.P_Hit_Blunt_Crit"},    # 숲 군주 기본 공격
    9004: {"HitFx": "/Game/FX/Hit/P_Hit_Slash_Heavy.P_Hit_Slash_Heavy"},  # 수비병 양손검
    9005: {"HitFx": "/Game/FX/Hit/P_Hit_Blunt_Crit.P_Hit_Blunt_Crit"},    # 던전 군주 기본 공격
    # 원형 패턴의 FxBaseRadius(= 이펙트를 만든 반지름)는 칸이 0이라 빈 칸 채우기가 안 되므로 CSV에 직접 씀
    9103: {"Fx": "/Game/FX/AoE/NS_AoE_Boss_Slam.NS_AoE_Boss_Slam", "HitFx": "/Game/FX/Hit/NS_Hit_Rock.NS_Hit_Rock"},   # 보스 장판
    9104: {"Fx": "/Game/FX/AoE/NS_AoE_Boss_Dash.NS_AoE_Boss_Dash", "HitFx": "/Game/FX/Hit/P_Hit_Blunt.P_Hit_Blunt"},   # 보스 돌진
    9107: {"Fx": "/Game/FX/AoE/NS_AoE_Boss_BigSlam.NS_AoE_Boss_BigSlam", "HitFx": "/Game/FX/Hit/NS_Hit_Rock.NS_Hit_Rock"},   # 던전 군주 큰 원
    9106: {"Montage": "/Game/Character/Rampage/AM_Rampage_Cast.AM_Rampage_Cast",
           "Fx": "/Game/FX/Proj/NS_Proj_Beast_Seeker.NS_Proj_Beast_Seeker",
           "HitFx": "/Game/FX/Hit/P_Hit_Arrow_Light.P_Hit_Arrow_Light"},
    9007: {"Montage": _MON + "Goblin/Anims/AM_Goblin_Attack.AM_Goblin_Attack", "HitFx": "/Game/FX/Hit/P_Hit_Blunt.P_Hit_Blunt"},   # 고블린 몽둥이
    # 사제: 지팡이 수정에 맞춘 청록 계열
    9008: {"Montage": _MON + "Priest/Anims/AM_Priest_Attack.AM_Priest_Attack", "Fx": "/Game/FX/Proj/NS_Proj_Priest_Bolt.NS_Proj_Priest_Bolt",
           "HitFx": "/Game/FX/Hit/P_Hit_Ice.P_Hit_Ice"},
    9108: {"Montage": _MON + "Priest/Anims/AM_Priest_Seeker.AM_Priest_Seeker", "Fx": "/Game/FX/Proj/NS_Proj_Priest_Seeker.NS_Proj_Priest_Seeker",
           "HitFx": "/Game/FX/Hit/P_Hit_Ice.P_Hit_Ice"},
    9109: {"Montage": _MON + "Priest/Anims/AM_Priest_Ritual.AM_Priest_Ritual", "Fx": "/Game/FX/AoE/NS_AoE_Priest_Frost.NS_AoE_Priest_Frost", "HitFx": "/Game/FX/Hit/P_Hit_Ice.P_Hit_Ice"},
}
MONSTERS = {
    # id: (이름, 표시 레벨, 경험치, 기준 레벨, 기준 등급, 처치 시간 기준(초), 맞아 죽는 시간 기준(초), 우두머리)
    1001: ("초원 하급", 5, 100, 5, 0, 4.5, 25.0, False),
    1002: ("숲 중급", 15, 300, 15, 1, 5.0, 20.0, False),
    1003: ("숲 우두머리", 20, 3000, 20, 1, 40.0, 30.0, True),
    1004: ("던전 일반", 25, 1000, 25, 2, 5.5, 20.0, False),
    1005: ("던전 우두머리", 30, 5000, 28, 2, 75.0, 30.0, True),
    1006: ("숲 원거리", 15, 300, 15, 1, 5.0, 20.0, False),   # 몬스터 AI 유형(D-334): 숲 중급과 같은 급·경험치·드랍
    1007: ("초원 선공", 8, 150, 8, 0, 4.5, 25.0, False),     # 고블린: 늑대와 같은 급이지만 선공
    1008: ("던전 정예", 28, 2000, 28, 2, 12.0, 25.0, False), # 사제: 수호자 두 마리 몫
}
# 몬스터 AI 유형(D-334): MonsterTable의 AI 성향 열(없는 몬스터는 0 = 무리 호출 없음·근접형)
MONSTER_AI = {
    1001: {"CallRadiusCm": 1000},    # 초원 하급: 맞으면 반경 10m 안 동료를 부름(스폰 반경 1200 — 6m에서는 무리 수 차이가 합류 수로 이어지지 않아 D-355), 서 3·동 6·북 5(D-354)
    1004: {"CallRadiusCm": 800},     # 던전 일반: 같은 지점 2마리를 함께(스폰 반경 250)
    1006: {"KeepRangeCm": 500},      # 원거리: 대상이 5m 안이면 물러남(기본 공격 사거리 10m)
    1007: {"CallRadiusCm": 1000},    # 고블린: 늑대처럼 같은 지점 동료를 부름
    1008: {"KeepRangeCm": 500},      # 사제: 돌 던지는 짐승인과 같은 거리 유지
}
# 원거리 몬스터(D-334): 기본 공격 = 돌 던지기(직선, 피할 수 있음), 쿨타임 스킬 = 유도 마법(못 피함).
# 공격력은 "돌 + 마법을 합친 초당 피해"가 같은 급 근접(1002)과 같아지게 거꾸로 계산한다(맞아 죽는 시간 기준을 같게).
RANGED = {1006: dict(basic=9006, magic=9106, magicCdMs=6000),
          1008: dict(basic=9008, magic=9108, magicCdMs=7000)}   # 사제의 장판(9109)은 경고를 보고 피할 수 있어 초당 피해에 넣지 않음
# 몬스터 스킬 동작 길이(초) — 새 행을 만들 때만 쓰는 값. 행이 있으면 apply_exported_timing이 CSV 값으로 바꾼다. 기본 공격은 MonsterTable.AttackSpeed로 나뉜다
MONSTER_SKILL_ANIM_SEC = {9007: 1.4, 9008: 1.3, 9108: 1.6, 9006: 2.0, 9106: 0.967}   # 9006 = RipNToss_Rip 1.133 + Toss 0.867, 9106 = Cast 0.967
# 새 몬스터 스킬 행(SkillTable). 동작 시각(HitDelayMs·MoveLockMs·AnimMs)은 몽타주를 만든 뒤 ExportSkillTiming이 덮는다
MELEE_NEW_SKILL = {1007: 9007}   # 동작 길이가 1초가 아닌 근접 몬스터의 기본 공격
MONSTER_NEW_SKILLS = {
    9006: dict(WeaponType="Monster", Slot=0, TargetingType="NonTargeted", HitShape="Pierce", CastRange=0, Radius=0, Angle=0,
               Range=1000, Width=60, ProjSpeed=1500, ProjStartFwdCm=50, MaxTargets=1, ProjMeshScale="0.15", BaseDamage=10, AttackScale=100, CooldownMs=0),
    9106: dict(WeaponType="Monster", Slot=1, TargetingType="Targeted", HitShape="Projectile", CastRange=1000, Radius=0, Angle=0,
               Range=1000, Width=0, ProjSpeed=1200, ProjStartFwdCm=0, MaxTargets=0, BaseDamage=10, AttackScale=100, CooldownMs=0),
    9007: dict(WeaponType="Monster", Slot=0, TargetingType="NonTargeted", HitShape="Sector", CastRange=0, Radius=130, Angle=150,
               Range=0, Width=0, ProjSpeed=0, ProjStartFwdCm=0, MaxTargets=0, BaseDamage=10, AttackScale=100, CooldownMs=0),
    9008: dict(WeaponType="Monster", Slot=0, TargetingType="NonTargeted", HitShape="Pierce", CastRange=0, Radius=0, Angle=0,
               Range=1000, Width=60, ProjSpeed=1200, ProjStartFwdCm=80, MaxTargets=1, BaseDamage=10, AttackScale=100, CooldownMs=0),
    9108: dict(WeaponType="Monster", Slot=1, TargetingType="Targeted", HitShape="Projectile", CastRange=1000, Radius=0, Angle=0,
               Range=1000, Width=0, ProjSpeed=900, ProjStartFwdCm=0, MaxTargets=0, BaseDamage=10, AttackScale=100, CooldownMs=0),
}
# MonsterSkillTable(D-336): Name, MonsterId, Phase, SkillId, Weight, MinRangeCm, MaxRangeCm, CooldownMs, Aim, TargetCount, Repeat, RepeatGapMs
MONSTER_SKILL_HEADER = ["Name", "MonsterId", "Phase", "SkillId", "Weight", "MinRangeCm", "MaxRangeCm", "CooldownMs", "Aim", "TargetCount", "Repeat", "RepeatGapMs"]
MONSTER_SKILL_ROWS = [
    [1, 1006, 0, 9106, 1, 0, 1000, RANGED[1006]["magicCdMs"], "Target", 1, 1, 0],   # 1006 유도 마법: 사거리 안이면 쿨타임마다
]
# 1006 MonsterTable 행(새 행 — 수치 열은 build_monsters가 채움). 외형은 Elemental 메시에 푸른 돌·발광 머티리얼을 입힌 복사본(임시, D-334 — Tough 스킨은 뼈 2개짜리 시험 메시라 못 씀)
def _monster_look(name):
    """무기까지 메시 하나로 합친 VARCO 몬스터의 MonsterTable 외형 열"""
    mesh, anims = f"{_MON}{name}/SK_Monster_{name}.SK_Monster_{name}", f"{_MON}{name}/Anims/"
    return dict(Mesh=mesh, AnimClass=_MON + "ABP_MonsterBase.ABP_MonsterBase_C", Locomotion=f"{anims}BS_{name}_Locomotion.BS_{name}_Locomotion",
                HitMontage=f"{anims}AM_{name}_Hit.AM_{name}_Hit", DeathMontage=f"{anims}AM_{name}_Death.AM_{name}_Death")


MONSTER_NEW_ROWS = {
    # DisplayName(ED1, D-371): 새 행은 첫 행을 복사해 만들므로 이름을 꼭 적는다(빠지면 첫 행 이름 "늑대"가 들어감)
    1006: dict(DisplayName="돌 던지는 짐승인", SkillId=9006, MoveSpeed=400, RespawnSec=15, DeathRemoveDelaySec=3, WanderRadiusCm=500, AggroRangeCm=1200,
               LeashRangeCm=3000, ReturnMode=1, Scale=1.0, BodyRadiusCm=42,
               Mesh="/Game/Character/Rampage/Ranged/SK_Rampage_Ranged.SK_Rampage_Ranged"),
    1007: dict(DisplayName="고블린", SkillId=9007, MoveSpeed=350, RespawnSec=10, DeathRemoveDelaySec=3, WanderRadiusCm=500, AggroRangeCm=600,
               LeashRangeCm=2500, ReturnMode=0, Scale=1.0, BodyRadiusCm=26, WeaponMesh="", **_monster_look("Goblin")),
    1008: dict(DisplayName="사제", SkillId=9008, MoveSpeed=350, RespawnSec=15, DeathRemoveDelaySec=3, WanderRadiusCm=200, AggroRangeCm=800,
               LeashRangeCm=2000, ReturnMode=1, Scale=1.0, BodyRadiusCm=42, WeaponMesh="", **_monster_look("Priest")),
}
# 보스 전투(D-338, D-342 "맞으면 아픔" — 장판 ≈ 기본 공격 2배·돌진 2.5배·큰 원 4배): 패턴 스킬(Slot 1, 쿨타임은 MonsterSkillTable 행)
# TelegraphMs = 경고 시간(시전 뒤 판정 시각), DurationMs = Dash의 돌진 이동 시간. AnimMs·HitDelayMs = 몽타주 길이·몽타주 안의 타격 시각(ExportSkillTiming이 덮음)
# 행동 잠금 = TelegraphMs + DurationMs + (AnimMs - HitDelayMs) — 클라이언트는 타격 시각이 경고 끝에 오게 몽타주를 늦춰 튼다
BOSS_PATTERN_SKILLS = {
    9103: dict(WeaponType="Monster", Slot=1, TargetingType="NonTargeted", HitShape="Circle", CastRange=0, Radius=250, Angle=0,
               Range=0, Width=0, ProjSpeed=0, TelegraphMs=1500, DurationMs=0, BaseDamage=10, AttackScale=200, CooldownMs=0),   # 장판(대상 발밑·Spread)
    9104: dict(WeaponType="Monster", Slot=1, TargetingType="NonTargeted", HitShape="Dash", CastRange=0, Radius=0, Angle=0,
               Range=800, Width=200, ProjSpeed=0, TelegraphMs=1200, DurationMs=400, BaseDamage=10, AttackScale=250, CooldownMs=0),   # 돌진(벽 앞에서 멈춤)
    9107: dict(WeaponType="Monster", Slot=1, TargetingType="NonTargeted", HitShape="Circle", CastRange=0, Radius=700, Angle=0,
               Range=0, Width=0, ProjSpeed=0, TelegraphMs=2500, DurationMs=0, BaseDamage=10, AttackScale=400, CooldownMs=0),   # 보스 주변 큰 원(Self)
    9109: dict(WeaponType="Monster", Slot=1, TargetingType="NonTargeted", HitShape="Circle", CastRange=0, Radius=250, Angle=0,
               Range=0, Width=0, ProjSpeed=0, TelegraphMs=1500, DurationMs=0, BaseDamage=10, AttackScale=200, CooldownMs=0),   # 사제 장판(대상 발밑)
}
# (AnimMs, HitDelayMs) — 새 행을 만들 때만 쓰는 값. 행이 있으면 apply_exported_timing이 CSV 값으로 바꾼다
BOSS_PATTERN_TIMING_INIT = {9103: (1167, 280), 9104: (485, 20), 9107: (1533, 1000), 9109: (1800, 1000)}


def apply_exported_timing():
    """ExportSkillTiming이 몽타주에서 SkillTable에 써 둔 동작 길이로 위 상수를 바꾼다(아직 없는 행은 상수 그대로)."""
    with open(os.path.join(DATA, "SkillTable.csv"), encoding="utf-8-sig", newline="") as f:
        rows = {int(r["Name"]): (int(r["AnimMs"]), int(r["HitDelayMs"])) for r in csv.DictReader(f)}
    for sid, (anim, hit_delay) in rows.items():
        if sid in SKILLS:
            SKILLS[sid] = (*SKILLS[sid][:3], anim, *SKILLS[sid][4:])
        if sid in MONSTER_SKILL_ANIM_SEC:
            MONSTER_SKILL_ANIM_SEC[sid] = anim / 1000
        if sid in BOSS_PATTERN_TIMING_INIT:
            BOSS_PATTERN_TIMING_INIT[sid] = (anim, hit_delay)


apply_exported_timing()
PATTERN_MONSTERS = (1003, 1005, 1008)   # 검사표에서 패턴 한 번의 피해를 보는 몬스터
BOSS_HIT_RATE = 0.5      # 물약 계산 가정: 패턴의 절반을 맞음(D-338 "패턴 피격 가정까지 넣어 재계산")
MONSTER_SKILL_ROWS += [
    [2, 1003, 0, 9103, 1, 0, 1200, 8000, "Target", 1, 1, 0],      # 숲 우두머리: 장판
    [3, 1003, 0, 9104, 1, 300, 800, 12000, "Target", 1, 1, 0],    # 숲 우두머리: 돌진(가까우면 안 씀)
    [4, 1005, 1, 9103, 1, 0, 1200, 8000, "Target", 1, 1, 0],      # 던전 우두머리 1단계
    [5, 1005, 1, 9104, 1, 300, 800, 12000, "Target", 1, 1, 0],
    [6, 1005, 2, 9103, 1, 0, 1200, 10000, "Spread", 3, 1, 0],     # 2단계: 장판 3개
    [7, 1005, 2, 9104, 1, 300, 800, 15000, "Target", 1, 2, 300],  # 2단계: 돌진 2연속(RepeatGapMs = 앞 돌진의 행동 잠금이 끝난 뒤 기다림)
    [8, 1005, 2, 9107, 1, 0, 600, 20000, "Self", 1, 1, 0],        # 2단계: 큰 원
    [9, 1008, 0, 9108, 1, 0, 1000, RANGED[1008]["magicCdMs"], "Target", 1, 1, 0],   # 사제: 유도 마법탄
    [10, 1008, 0, 9109, 1, 0, 1000, 10000, "Target", 1, 1, 0],    # 사제: 장판
]
# MonsterPhaseTable(D-336): 행이 없는 몬스터는 계속 1단계(1003 포함). NoticeText는 UI 문구 규칙대로 괄호 없이
MONSTER_PHASE_HEADER = ["Name", "MonsterId", "Phase", "Trigger", "TriggerValue", "EnterSkillId", "NoticeText"]
# 단계 표에 행이 있는 몬스터 = 보스(복귀하면 1단계·행 쿨타임을 처음으로 — 서버 Monster::ResetPattern). 1003은 1단계 한 행만
MONSTER_PHASE_ROWS = [
    [1, 1005, 1, "Start", 0, 0, ""],
    [2, 1005, 2, "HpBelowPct", 50, 9107, "던전 우두머리가 분노합니다."],
    [3, 1003, 1, "Start", 0, 0, ""],
]
LOOT_SHARE = {1006: 1002, 1007: 1001, 1008: 1004}   # 드랍을 다른 몬스터와 같게 둠(몬스터: 본뜰 몬스터)
BAND_MONSTER = {"A": 1001, "B": 1002, "C": 1004}  # A = 1~9 초원, B = 10~19 숲, C = 20~29 던전
DUNGEON_KILLS = {1004: 8, 1008: 1, 1005: 1}   # 던전 1회 처치: room1 수호자 4, room2 수호자 4 + 사제 1, 우두머리 1
BIG_HP_POTION = 600
DPS_SIM_SEC = 60                         # 지속 DPS = 허수아비를 60초 때린 평균(MP 소모·회복 포함)

CONSUMABLES = [
    # id, 이름, 효과, 값, 재사용(ms), 구매가, 판매가, 한 칸 최대 수량(MaxStack — 경매 한 등록의 최대 수량이기도 함, D-281)
    (8001, "HP 물약", "HealHp", 200, 5000, 30, 5, 100),
    (8002, "MP 물약", "HealMp", 100, 5000, 30, 5, 100),
    (8003, "큰 HP 물약", "HealHp", 600, 5000, 90, 15, 100),
    (8004, "큰 MP 물약", "HealMp", 300, 5000, 90, 15, 100),
]
LOOT = [
    # id, 이름, 떨어뜨리는 몬스터, 판매가, 한 칸 최대 수량(MaxStack, D-281)
    (8051, "거친 가죽 조각", 1001, 10, 100),
    (8052, "뒤틀린 뿔", 1002, 20, 100),
    (8053, "숲 군주의 송곳니", 1003, 100, 100),
    (8054, "이끼 낀 돌조각", 1004, 30, 100),
    (8055, "던전 군주의 문장", 1005, 300, 100),
]

# 드랍(만분율, 아이템 한 종류마다 독립 — D-157). 그 등급 9종에 같은 확률
GEAR_DROP = {
    1001: {1: 20},                 # 0.2%
    1002: {1: 100, 2: 10},         # 1%, 0.1%
    1003: {1: 1000, 2: 500},       # 10%, 5%
    1004: {2: 200},                # 2%
    1005: {2: 1000, 3: 500},       # 10%, 5%
}
GOLD_DROP = {1001: (10, 30), 1002: (30, 60), 1003: (300, 600), 1004: (50, 100), 1005: (1000, 2000)}
LOOT_DROP = {1001: (4000, 1, 1), 1002: (4000, 1, 2), 1003: (10000, 2, 3), 1004: (5000, 1, 2), 1005: (10000, 2, 4)}
POTION_DROP = {  # 몬스터: [(아이템, 만분율, 최소, 최대)]
    1001: [(8001, 1500, 1, 1), (8002, 1000, 1, 1)],
    1002: [(8001, 1500, 1, 2), (8002, 1000, 1, 1)],
    1003: [(8003, 10000, 2, 3), (8004, 10000, 1, 2)],
    1004: [(8003, 1000, 1, 1), (8004, 1000, 1, 1)],
    1005: [(8003, 10000, 3, 5), (8004, 10000, 2, 3)],
}
for _d in (GEAR_DROP, GOLD_DROP, LOOT_DROP, POTION_DROP):
    for _mid, _src in LOOT_SHARE.items():
        _d[_mid] = _d[_src]

QUEST_NPC = 1003   # 경비대장(NpcTable) — 모든 퀘스트를 이 NPC에게서 받고 완료한다 (Q1, D-259)
QUESTS = [
    # id, 이름, NPC, 종류, 대상, 수량, 권장 레벨, 경험치, 골드, 보상 아이템, 수량, 설명(클라이언트 전용 — 서버는 읽지 않는다. 쉼표를 쓰지 않는다)
    # 진행이 DB에 ID로 저장되므로 기존 ID는 바꾸지 않고, 목록은 클라이언트가 권장 레벨순으로 보여 준다(D-348).
    # 경험치 = 그 레벨의 레벨업 하나 정도(PlayerStatTable.ExpToNext), 4~8은 사냥터 세 갈래 길 계단식 의뢰(D-353).
    (1, "초원 늑대 토벌", QUEST_NPC, "Kill", 1001, 15, 1, 1000, 300, 8001, 5, "마을 밖 초원의 늑대를 15마리 처치하세요."),
    (4, "경비대의 가죽 보급", QUEST_NPC, "Collect", 8051, 10, 3, 1500, 300, 8001, 5,
     "경비대장에게 거친 가죽 조각 10개를 건네세요. 모자란 가죽은 다른 모험가와 거래해도 됩니다. 무기는 마을의 잡화 상인에게서 살 수 있습니다."),
    (5, "수레길 늑대 무리", QUEST_NPC, "Kill", 1001, 30, 5, 2500, 500, 8002, 5,
     "늑대를 30마리 처치하세요. 동문 수레길에는 늑대가 무리 지어 다닙니다."),
    (6, "숲 입구 정찰", QUEST_NPC, "Kill", 1002, 5, 7, 3500, 700, 8003, 3,
     "북문의 태양기를 지나 숲 입구의 짐승인을 5마리 처치하세요. 공격이 강하니 물약을 챙기세요."),
    (2, "뿔 모으기", QUEST_NPC, "Collect", 8052, 10, 10, 5000, 1000, 4201, 1,
     "경비대장에게 뒤틀린 뿔 10개를 건네세요. 숲의 짐승인과 돌 던지는 짐승인에게서 얻을 수 있습니다."),
    (7, "숲의 돌팔매", QUEST_NPC, "Kill", 1006, 3, 15, 7500, 1500, 8004, 3,
     "숲에서 돌 던지는 짐승인을 3마리 처치하세요. 거리를 벌리며 공격하니 먼저 노리세요."),
    (8, "숲 군주의 송곳니", QUEST_NPC, "Kill", 1003, 1, 20, 10000, 2000, 8003, 5,
     "숲 우두머리를 처치하세요. 살아 있는 동안 가까운 파티원이 처치해도 됩니다."),
    (3, "던전의 군주", QUEST_NPC, "Kill", 1005, 1, 20, 10000, 3000, 8004, 5, "던전 우두머리를 처치하세요. 같은 던전에 있는 파티원이 처치해도 됩니다."),
]
QUEST_HEADER = ["Name", "DisplayName", "NpcId", "Kind", "TargetId", "Count", "RecommendLevel", "RewardExp", "RewardGold",
                "RewardItemId", "RewardItemCount", "Description"]

# ============================================================ 계산


def simple(v, step):
    return int(max(step, round(v / step) * step))


SLOT_DIGIT = {"Head": 1, "Top": 2, "Bottom": 3, "Gloves": 4, "Boots": 5, "Weapon": 6, "Offhand": 7}
SLOT_WORD = {"Head": "투구", "Top": "상의", "Bottom": "하의", "Gloves": "장갑", "Boots": "장화", "Offhand": "방패"}
WEAPON_SERIAL = {"Sword": 1, "Bow": 2, "TwoHandSword": 3}
WEAPON_WORD = {"Sword": "한손검", "Bow": "활", "TwoHandSword": "양손검"}


def item_id(slot, grade, serial=1):
    # 규칙(§8): [슬롯][등급 + 1][일련번호 01~99]
    return SLOT_DIGIT[slot] * 1000 + (grade + 1) * 100 + serial


def build_items():
    items = []
    for g in GRADES:
        for slot in ("Head", "Top", "Bottom", "Gloves", "Boots"):
            name = "천 두건" if (g == 0 and slot == "Head") else f"{GRADE_WORD[g]} {SLOT_WORD[slot]}"
            items.append(dict(id=item_id(slot, g), slot=slot, grade=g, weapon="None", atk=GLOVES_ATK[g] if slot == "Gloves" else 0,
                              hp=ARMOR_HP[g], mp=HEAD_MP[g] if slot == "Head" else 0, sell=SELL_PRICE[g], name=name,
                              starter=1 if g == 0 else 0))
        for w, serial in WEAPON_SERIAL.items():
            items.append(dict(id=item_id("Weapon", g, serial), slot="Weapon", grade=g, weapon=w, atk=WEAPON_ATK[w][g], hp=0, mp=0,
                              sell=SELL_PRICE[g], name=f"{GRADE_WORD[g]} {WEAPON_WORD[w]}", starter=1 if (g == 0 and w == "Sword") else 0))
        items.append(dict(id=item_id("Offhand", g), slot="Offhand", grade=g, weapon="None", atk=0, hp=SHIELD_HP[g], mp=0,
                          sell=SELL_PRICE[g], name=f"{GRADE_WORD[g]} 방패", starter=0))
    return items


ITEMS = build_items()
ITEM_BY_ID = {it["id"]: it for it in ITEMS}


def gear_of(grade, weapon):
    ids = [item_id(s, grade) for s in ("Head", "Top", "Bottom", "Gloves", "Boots")]
    ids.append(item_id("Weapon", grade, WEAPON_SERIAL[weapon]))
    if weapon == "Sword":   # 방패는 한손검만 낀다
        ids.append(item_id("Offhand", grade))
    return ids


def player(lv, grade, weapon="Sword"):
    hp, atk, mp = base_stat(lv)
    for i in gear_of(grade, weapon):
        it = ITEM_BY_ID[i]
        hp, atk, mp = hp + it["hp"], atk + it["atk"], mp + it["mp"]
    return dict(lv=lv, grade=grade, weapon=weapon, hp=hp, atk=atk, mp=mp)


def dps(p, sec=DPS_SIM_SEC):
    """허수아비를 sec초 때린 평균 피해(스킬은 쿨타임마다, MP가 모자라면 기본 공격)."""
    basic_id, skill_ids = WEAPON_SKILLS[p["weapon"]]
    basic = SKILLS[basic_id]
    skills = [SKILLS[s] for s in skill_ids]
    # 준비된 스킬 중 슬롯 번호가 큰 것(스킬2)을 먼저 쓴다. MP가 모자라거나 모두 쿨타임이면 기본 공격.
    skills.sort(key=lambda s: -s[1])
    t, dmg, mp = 0.0, 0.0, p["mp"]
    ready = [0.0] * len(skills)
    while t < sec:
        pick = next((i for i, s in enumerate(skills) if t >= ready[i] and mp >= s[5]), None)
        if pick is not None:
            skill = skills[pick]
            dmg += (skill[2] + p["atk"] * skill[7] / 100) * skill[6]
            mp -= skill[5]
            ready[pick] = t + skill[4] / 1000
            dt = skill[3] / 1000
        else:
            dmg += basic[2] + p["atk"] * basic[7] / 100
            dt = basic[3] / 1000
        t += dt
        mp = min(p["mp"], mp + p["mp"] * MP_REGEN_COMBAT * dt)
    return dmg / t


def _mon_dps(hit, every, magic, mid):
    """몬스터 초당 피해(맞는 쪽이 피하지 않을 때). 원거리는 마법을 쿨타임마다 더한다"""
    if magic is None:
        return hit / every
    r = RANGED[mid]
    cd = max(r["magicCdMs"] / 1000, every + MONSTER_SKILL_ANIM_SEC[r["magic"]])
    return hit / every + magic / cd


def pattern_hit(sid, atk):
    s = BOSS_PATTERN_SKILLS[sid]
    return s["BaseDamage"] + atk * s["AttackScale"] // 100


def pattern_lock_sec(sid):
    s = BOSS_PATTERN_SKILLS[sid]
    anim, hit_delay = BOSS_PATTERN_TIMING_INIT[sid]
    return (s["TelegraphMs"] + s["DurationMs"] + max(0, anim - hit_delay)) / 1000


def boss_fight_damage(mid, atk, base_dps, sec, rate):
    """보스가 sec초 동안 혼자인 플레이어에게 주는 피해. 패턴은 쿨타임마다 쓰고(반복 포함), 패턴에 쓴 시간(반복 사이 간격 포함)만큼 기본 공격이 준다.
    단계는 HP 몫으로 시간을 나눈다(플레이어 DPS가 일정하므로). 단계 진입 스킬은 그 단계 행의 첫 사용(그때 행 쿨타임 시작)이라
    그 행은 1 + floor(단계 시간 / 쿨타임)번으로 센다. 혼자면 Spread 장판도 한 번만 맞음"""
    rows = [r for r in MONSTER_SKILL_ROWS if r[1] == mid and r[3] in BOSS_PATTERN_SKILLS]
    if not rows:
        return base_dps * sec
    cuts = [100] + [r[4] for r in MONSTER_PHASE_ROWS if r[1] == mid and r[3] == "HpBelowPct"] + [0]
    total = 0.0
    for i in range(len(cuts) - 1):
        phase, share = i + 1, (cuts[i] - cuts[i + 1]) / 100
        phase_sec = share * sec
        enter = next((p[5] for p in MONSTER_PHASE_ROWS if p[1] == mid and p[2] == phase), 0)
        busy_sec = pat = 0.0
        for r in [r for r in rows if r[2] in (0, phase)]:
            cd = r[7] / 1000
            uses = 1 + math.floor(phase_sec / cd) if r[3] == enter else phase_sec / cd
            busy_sec += uses * (pattern_lock_sec(r[3]) * r[10] + r[11] / 1000 * (r[10] - 1))
            pat += uses * pattern_hit(r[3], atk) * r[10] * rate
        total += base_dps * max(0.0, phase_sec - busy_sec) + pat
    return total


def build_monsters():
    out = {}
    for mid, (name, show_lv, exp, ref_lv, ref_g, ttk, ttd, boss) in MONSTERS.items():
        p = player(ref_lv, ref_g)
        sim = max(DPS_SIM_SEC, ttk)
        speed = ELITE_ATTACK_SPEED if mid in ELITE_MONSTERS else MONSTER_ATTACK_SPEED[boss]
        mhp = simple(dps(p, sim) * ttk, 50)
        r = RANGED.get(mid)
        if r is None:
            every = MONSTER_SKILL_ANIM_SEC.get(MELEE_NEW_SKILL.get(mid), MONSTER_ANIM_SEC) / speed
            atk = simple(p["hp"] / ttd * every - MONSTER_BASE_DAMAGE, 10)
            magic = None
        else:
            # 초당 피해 = 돌(공격력 + 10) ÷ 돌 간격 + 마법(10 + 공격력 × 배율) ÷ max(쿨타임, 돌 간격 + 마법 동작)
            every = MONSTER_SKILL_ANIM_SEC[r["basic"]] / speed
            m = MONSTER_NEW_SKILLS[r["magic"]]
            cd = max(r["magicCdMs"] / 1000, every + MONSTER_SKILL_ANIM_SEC[r["magic"]])
            want = p["hp"] / ttd
            atk = simple((want - MONSTER_BASE_DAMAGE / every - m["BaseDamage"] / cd) / (1 / every + m["AttackScale"] / 100 / cd), 10)
            magic = m["BaseDamage"] + atk * m["AttackScale"] // 100
        hit = atk + MONSTER_BASE_DAMAGE
        bow, th = player(ref_lv, ref_g, "Bow"), player(ref_lv, ref_g, "TwoHandSword")
        t_sw = mhp / dps(p, sim)
        pots = max(0, math.ceil((hit / every * t_sw - p["hp"] * 0.8) / BIG_HP_POTION)) if boss else None
        # 패턴을 넣은 물약 수(보스 전투): 절반 피격(BOSS_HIT_RATE) / 모두 피격
        pat_pots = {rate: max(0, math.ceil((boss_fight_damage(mid, atk, hit / every, t_sw, rate) - p["hp"] * 0.8) / BIG_HP_POTION))
                    for rate in (BOSS_HIT_RATE, 1.0)} if boss else None
        out[mid] = dict(patternPotions=pat_pots, refHp=p["hp"], id=mid, name=name, level=show_lv, boss=boss, hp=mhp, attack=atk, hit=hit, attackSpeed=speed, exp=exp,
                        refLevel=ref_lv, refGrade=f"{ref_g:02d}",
                        ttkSword=round(t_sw, 1), ttkBow=round(mhp / dps(bow, sim), 1), ttkTwoHand=round(mhp / dps(th, sim), 1),
                        ttdSword=round(p["hp"] / _mon_dps(hit, every, magic, mid), 1), ttdTwoHand=round(th["hp"] / _mon_dps(hit, every, magic, mid), 1),
                        bigPotions=pots, magicHit=magic)
    return out


MONS = build_monsters()
DUNGEON_RUN_EXP = sum(n * MONS[mid]["exp"] for mid, n in DUNGEON_KILLS.items())


def band_of(lv):
    return "A" if lv < 10 else "B" if lv < 20 else "C"


def level_rows():
    rows = []
    for lv in range(1, LEVEL_MAX + 1):
        hp, atk, mp = base_stat(lv)
        need = exp_to_next(lv)
        if lv < LEVEL_MAX:
            b = band_of(lv)
            kills = round(need / MONS[BAND_MONSTER[b]]["exp"], 1)
            runs = round(need / DUNGEON_RUN_EXP, 2) if b == "C" else None
        else:
            b, kills, runs = "-", 0, None
        rows.append({"level": lv, "expToNext": need, "hp": hp, "atk": atk, "mp": mp, "band": b,
                     "killsToNext": kills, "dungeonRuns": runs})
    return rows


def grade_rows():
    rows = []
    for g in GRADES:
        lv = GRADE_SWITCH_LV[g]
        a, b, c = (player(lv, g, w) for w in ("Sword", "Bow", "TwoHandSword"))
        rows.append({"grade": f"{g:02d}", "name": GRADE_WORD[g], "level": lv, "hpSword": a["hp"], "atkSword": a["atk"],
                     "hpTwoHand": c["hp"], "atkTwoHand": c["atk"], "mp": a["mp"],
                     "dpsSword": round(dps(a)), "dpsBow": round(dps(b)), "dpsTwoHand": round(dps(c)),
                     "armorHp": ARMOR_HP[g], "shieldHp": SHIELD_HP[g], "weaponAtk": WEAPON_ATK["Sword"][g],
                     "twoHandAtk": WEAPON_ATK["TwoHandSword"][g], "headMp": HEAD_MP[g], "glovesAtk": GLOVES_ATK[g],
                     "sellPrice": SELL_PRICE[g]})
    return rows


def band_kills():
    """대역을 지나는 동안의 처치 수 = 대역 경험치 합 ÷ 몬스터 경험치(던전은 1회 = DUNGEON_KILLS)."""
    a = sum(exp_to_next(l) for l in range(1, 10))
    b = sum(exp_to_next(l) for l in range(10, 20))
    c = sum(exp_to_next(l) for l in range(20, 30))
    runs = c / DUNGEON_RUN_EXP
    return [("1~10", f"초원 하급 {a / MONS[1001]['exp']:.0f}마리", {1001: a / MONS[1001]["exp"]}),
            ("10~20", f"숲 중급 {b / MONS[1002]['exp']:.0f}마리", {1002: b / MONS[1002]["exp"]}),
            ("20~30", f"던전 {runs:.1f}회", {mid: runs * n for mid, n in DUNGEON_KILLS.items()})]


def drop_expect_rows():
    rows = []
    for band, src, ks in band_kills():
        per = {}
        for mid, k in ks.items():
            for g, rate in GEAR_DROP[mid].items():
                per[g] = per.get(g, 0) + k * rate / 10000
        for g, e in sorted(per.items()):
            rows.append({"band": band, "source": src, "grade": f"{g:02d}", "totalPieces": round(e * 9, 1), "perItem": round(e, 1)})
    return rows


# ============================================================ 출력


def write_csv(name, header, rows):
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, name), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(header)
        w.writerows(rows)


def drop_rows():
    rows, n = [], 1001
    for mid in MONSTERS:
        g0, g1 = GOLD_DROP[mid]
        rows.append([n, mid, 0, 10000, g0, g1]); n += 1
        for it, rate, c0, c1 in POTION_DROP[mid]:
            rows.append([n, mid, it, rate, c0, c1]); n += 1
        loot = next(l for l in LOOT if l[2] == LOOT_SHARE.get(mid, mid))
        r, c0, c1 = LOOT_DROP[mid]
        rows.append([n, mid, loot[0], r, c0, c1]); n += 1
        for g, rate in GEAR_DROP[mid].items():
            for it in ITEMS:
                if it["grade"] == g:
                    rows.append([n, mid, it["id"], rate, 1, 1]); n += 1
    return rows


def write_dash(levels, grades, drops):
    """그래프 페이지가 읽는 JSON: {rows, meta}. meta에 이 스크립트 원문을 싣는다."""
    with open(os.path.abspath(__file__), encoding="utf-8") as f:
        code = f.read()
    meta = [{"label": "balance.py", "value": code, "type": "code", "lang": "python"},
            {"label": "입력", "value": "스크립트 맨 위 쉬운 숫자 (Tools/Balance/balance.py, 2026-11-22 IT1 확정 — D-253)"}]

    def dump(name, rows):
        with open(os.path.join(OUT, name), "w", encoding="utf-8") as f:
            json.dump({"rows": rows, "meta": meta}, f, ensure_ascii=False)

    dump("dash_levels.json", levels)
    dump("dash_monsters.json", list(MONS.values()))
    dump("dash_grades.json", grades)
    dump("dash_drops.json", drops)


def checks(lines, grades):
    errors, warns = [], []
    for it in ITEMS:
        i = it["id"]
        if not (1000 <= i <= 9999 and i // 1000 == SLOT_DIGIT[it["slot"]] and (i // 100) % 10 == it["grade"] + 1 and i % 100 != 0):
            errors.append(f"ID 규칙 위반 {i}")
    for c in CONSUMABLES:
        if not (8001 <= c[0] <= 8049):
            errors.append(f"소비 아이템 ID 구간 위반 {c[0]}")
        if c[5] < c[6]:
            errors.append(f"구매가 < 판매가 {c[0]}")
        if not (1 <= c[7] <= 9999):
            errors.append(f"MaxStack 범위(1~9999) 위반 {c[0]}")
    for l in LOOT:
        if not (8051 <= l[0] <= 8099):
            errors.append(f"전리품 ID 구간 위반 {l[0]}")
        if not (1 <= l[4] <= 9999):
            errors.append(f"MaxStack 범위(1~9999) 위반 {l[0]}")
    if SHOP_GEAR_BUY < SELL_PRICE[0]:
        errors.append("00등급 구매가 < 판매가")
    ids = [it["id"] for it in ITEMS] + [c[0] for c in CONSUMABLES] + [l[0] for l in LOOT]
    if len(ids) != len(set(ids)):
        errors.append("아이템 ID 중복")
    # 전투 감각 검사(경고)
    for m in MONS.values():
        lo, hi = (11.0, 13.0) if m["id"] in ELITE_MONSTERS else (4.0, 6.0)
        if not m["boss"] and not (lo <= m["ttkSword"] <= hi):
            warns.append(f"{m['id']} 처치 시간 {m['ttkSword']}초 (기준 {lo:g}~{hi:g}초)")
        if not m["boss"] and not (18.0 <= m["ttdSword"] <= 30.0):
            warns.append(f"{m['id']} 맞아 죽는 시간 {m['ttdSword']}초 (기준 18~30초)")
    for mid in PATTERN_MONSTERS:
        for sid in BOSS_PATTERN_SKILLS:
            if any(r[1] == mid and r[3] == sid for r in MONSTER_SKILL_ROWS) and pattern_hit(sid, MONS[mid]["attack"]) > MONS[mid]["refHp"] * 0.3:
                warns.append(f"{mid} 패턴 {sid} 한 번 피해가 기준 플레이어 HP의 30% 초과")
    for g in grades:
        bow, th = g["dpsBow"] / g["dpsSword"], g["dpsTwoHand"] / g["dpsSword"]
        if not (0.8 <= bow <= 1.0):
            warns.append(f"{g['grade']}등급 활/검 DPS {bow:.2f} (기준 0.8~1.0)")
        if not (1.25 <= th <= 1.55):   # D-257
            warns.append(f"{g['grade']}등급 양손검/검 DPS {th:.2f} (기준 1.25~1.55, D-257)")
    lines.append("## 검사")
    lines.append("")
    lines.append("- 오류 없음" if not errors else "\n".join(f"- **오류: {e}**" for e in errors))
    lines.append("- 전투 감각 기준 안" if not warns else "\n".join(f"- 경고: {w}" for w in warns))
    lines.append("")
    return errors


# ============================================================ Common/DataTable 반영 (--write, A2.3b)


def fmt_num(v):
    """CSV 표기: 정수는 그대로, 실수는 소수 한 자리 이상(1.0, 0.5)."""
    if isinstance(v, float):
        return f"{v:.1f}" if v == round(v, 1) else repr(v)
    return str(v)


def merge_table(name, new_cols, updates, fill_if_empty=None, add_rows=None):
    """CSV 한 개에 이 스크립트가 맡은 칸만 덮어쓴 새 내용을 돌려준다(쓰지는 않음).
    new_cols : [(열 이름, 이 열 뒤에 넣음, 기본값)] — 없을 때만 끼워 넣는다(있으면 자리·값 그대로 두고 updates로 덮음)
    updates  : {ID: {열: 값}} — 그 행의 그 칸을 덮는다. 없는 ID는 오류(add_rows로만 행을 만든다)
    fill_if_empty : {ID: {열: 값}} — 그 칸이 비어 있을 때만 채운다(외형 열 예외)
    add_rows : {ID: {열: 값}} — 없는 행이면 이 값으로 만든다(나머지 칸은 template 행 = 첫 행의 값). 있으면 updates와 같게 덮는다
    """
    path = os.path.join(DATA, name)
    with open(path, encoding="utf-8", newline="") as f:
        before = f.read()
    rows = list(csv.reader(io.StringIO(before)))
    header, body = rows[0], [r for r in rows[1:] if r]
    for col, after, default in new_cols:
        if col in header:
            continue
        at = header.index(after) + 1
        header.insert(at, col)
        for r in body:
            r.insert(at, default)
    idx = {c: i for i, c in enumerate(header)}
    by_id = {r[0]: r for r in body}
    for rid, cols in (add_rows or {}).items():
        if str(rid) not in by_id:
            r = list(body[0])
            r[0] = str(rid)
            body.append(r)
            by_id[str(rid)] = r
        updates = dict(updates)
        updates[rid] = {**updates.get(rid, {}), **cols}
    for rid, cols in updates.items():
        r = by_id.get(str(rid))
        if r is None:
            raise SystemExit(f"[--write] {name}: 행 {rid} 이 없습니다")
        for col, v in cols.items():
            r[idx[col]] = fmt_num(v)
    for rid, cols in (fill_if_empty or {}).items():
        r = by_id.get(str(rid))
        if r is None:
            continue
        for col, v in cols.items():
            if r[idx[col]] == "":
                r[idx[col]] = v
    body.sort(key=lambda r: int(r[0]))
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(header)
    w.writerows(body)
    return path, before, out.getvalue()


def datatable_plan():
    """이 스크립트가 맡는 테이블의 새 내용. [(경로, 이전, 이후)]"""
    plans = []
    # PlayerStatTable: 레벨 1~30 (Name = 1000 + 레벨). AttackSpeed·MoveSpeed는 첫 행 값 그대로(맡지 않음)
    stat_rows = {}
    for r in level_rows():
        stat_rows[1000 + r["level"]] = {"Level": r["level"], "MaxHp": r["hp"], "AttackDamage": r["atk"], "MaxMp": r["mp"], "ExpToNext": r["expToNext"]}
    plans.append(merge_table("PlayerStatTable.csv", [("MaxMp", "MoveSpeed", "0"), ("ExpToNext", "MaxMp", "0")], {}, add_rows=stat_rows))
    # MonsterTable: 표시 레벨·경험치(새 열), HP·공격력·공격 속도·경직
    mon = {mid: {"Level": m["level"], "Exp": m["exp"], "MaxHp": m["hp"], "AttackDamage": m["attack"], "AttackSpeed": float(m["attackSpeed"]),
                 "HitStunMs": MONSTER_HIT_STUN_MS[m["boss"] or mid in ELITE_MONSTERS], "CallRadiusCm": 0, "KeepRangeCm": 0, **MONSTER_AI.get(mid, {})} for mid, m in MONS.items()}
    with open(os.path.join(DATA, "MonsterTable.csv"), encoding="utf-8", newline="") as f:
        mon_existing = {r[0] for r in list(csv.reader(f))[1:] if r}
    mon_new = {mid: {**MONSTER_NEW_ROWS[mid], **mon.pop(mid)} for mid in list(mon) if str(mid) not in mon_existing}
    plans.append(merge_table("MonsterTable.csv", [("Level", "BodyRadiusCm", "1"), ("Exp", "Level", "0"), ("CallRadiusCm", "Exp", "0"),
                                                ("KeepRangeCm", "CallRadiusCm", "0")], mon, add_rows=mon_new))
    # SkillTable: MpCost·AttackScale(새 열, 기본 0·100), BaseDamage. 아직 CSV에 없는 스킬(양손검 4001·4002 — WT1)은 건너뛴다
    with open(os.path.join(DATA, "SkillTable.csv"), encoding="utf-8", newline="") as f:
        existing = {r[0] for r in list(csv.reader(f))[1:] if r}
    sk, sk_new = {}, {}
    for sid, s in SKILLS.items():
        cols = {"BaseDamage": s[2], "MpCost": s[5], "AttackScale": s[7], "CooldownMs": s[4], **SKILL_SHAPE.get(sid, {})}
        if sid in SKILL_TIMING_INIT:
            hit, lock = SKILL_TIMING_INIT[sid]
            cols.update({"HitDelayMs": hit, "MoveLockMs": lock, "AnimMs": s[3]})
        if str(sid) in existing:
            sk[sid] = cols
        else:
            # SK2 새 행: 구조 칸 기본값(빈 외형) + SKILL_SHAPE + 시각 임시값
            base = {"WeaponType": s[0], "Slot": s[1], "TargetingType": "NonTargeted", "HitShape": "Sector",
                    "HitDelayMs": 0, "CooldownMs": s[4], "AnimMs": s[3], "MoveLockMs": 0, "CastRange": 0,
                    "Radius": 0, "Angle": 0, "Range": 0, "Width": 0, "BaseDamage": s[2], "ProjSpeed": 0,
                    "DurationMs": 0, "TickMs": 0, "AimMoveSpeedMul": "1.0", "AimMaxMs": 0, "MpCost": s[5],
                    "AttackScale": s[7], "Fx": "", "FxBaseRadius": 0, "HitFx": "", "Montage": "", "Icon": ""}
            sk_new[sid] = {**base, **cols}
    # SKILLS(DPS 계산)에 없는 행의 구조 칸(맨손 1001 — 단일 타겟팅 + 헛스윙, D-278)
    for sid, shape in SKILL_SHAPE.items():
        if sid not in SKILLS:
            sk[sid] = dict(shape)
    for sid in MONSTER_SKILL_IDS:
        sk[sid] = {"BaseDamage": MONSTER_BASE_DAMAGE}
    # 몬스터 AI 유형(D-334): 새 몬스터 스킬 행. 처음 만들 때만 시각 임시값(AnimMs = 동작 길이)과 빈 외형을 넣는다
    for sid, cols in MONSTER_NEW_SKILLS.items():
        if str(sid) in existing:
            sk[sid] = dict(cols)
        else:
            anim = int(MONSTER_SKILL_ANIM_SEC[sid] * 1000)
            sk_new[sid] = {"HitDelayMs": 0, "AnimMs": anim, "MoveLockMs": 0, "DurationMs": 0, "TickMs": 0, "AimMoveSpeedMul": "1.0",
                           "AimMaxMs": 0, "MpCost": 0, "Fx": "", "FxBaseRadius": 0, "HitFx": "", "Montage": "", "Icon": "", "ProjMesh": "",
                           "ProjMeshScale": "1.0", "ProjStartScale": "1.0", "ProjGrowMs": 0, **cols}
    # 보스 전투(D-338): 패턴 스킬 행. 처음 만들 때만 시각 임시값(BOSS_PATTERN_TIMING_INIT)과 빈 외형
    for sid, cols in BOSS_PATTERN_SKILLS.items():
        if str(sid) in existing:
            sk[sid] = dict(cols)
        else:
            anim, hit_delay = BOSS_PATTERN_TIMING_INIT[sid]
            sk_new[sid] = {"HitDelayMs": hit_delay, "AnimMs": anim, "MoveLockMs": 0, "TickMs": 0, "AimMoveSpeedMul": "1.0",
                           "AimMaxMs": 0, "MpCost": 0, "Fx": "", "FxBaseRadius": 0, "HitFx": "", "Montage": "", "Icon": "", "ProjMesh": "",
                           "ProjMeshScale": "1.0", "ProjStartScale": "1.0", "ProjGrowMs": 0, "ProjStartFwdCm": 0, "MaxTargets": 0, **cols}
    plans.append(merge_table("SkillTable.csv", [("MpCost", "AimMaxMs", "0"), ("AttackScale", "MpCost", "100"), ("HitFx", "FxBaseRadius", ""),
                                              ("ProjStartFwdCm", "ProjGrowMs", "0"), ("MaxTargets", "ProjStartFwdCm", "0"),
                                              ("TelegraphMs", "MaxTargets", "0")],
                             sk, fill_if_empty=SKILL_ASSET_FILL, add_rows=sk_new))
    plans.append(full_table("MonsterSkillTable.csv", MONSTER_SKILL_HEADER, MONSTER_SKILL_ROWS))
    plans.append(full_table("MonsterPhaseTable.csv", MONSTER_PHASE_HEADER, MONSTER_PHASE_ROWS))
    plans.extend(item_shop_drop_plans())
    return plans


ITEM_PATH_COLS = ["Icon", "MeshM", "MeshF", "StaticMesh", "AttachSocket", "AttachM", "AttachF", "Mask", "HideHair",
                  "BackSocket", "BackM", "BackF", "HelmetHairM", "HelmetHairF", "SleeveTopId", "SleeveKeepCm", "GripOffsets"]


def item_shop_drop_plans():
    """IT3: ItemTable(기존 행은 능력치·이름·등급 열만, 새 행은 외형 칸을 비움), ShopTable·DropTable(전체 다시 씀)."""
    plans = []
    with open(os.path.join(DATA, "ItemTable.csv"), encoding="utf-8", newline="") as f:
        existing = {r[0] for r in list(csv.reader(f))[1:] if r}
    rows = {}
    for it in ITEMS:
        cols = dict(Slot=it["slot"], Grade=GRADE_ENUM[it["grade"]], Tier=TIER_ENUM[it["grade"]], WeaponType=it["weapon"],
                    BonusAttackDamage=it["atk"], BonusMaxHp=it["hp"], BonusMaxMp=it["mp"], Starter=it["starter"], RequiredLevel=1,
                    MaxStack=1, UseEffect="None", UseValue=0, UseCooldownMs=0, SellPrice=it["sell"], DisplayName=it["name"])
        rows[it["id"]] = cols
    for c in CONSUMABLES:
        rows[c[0]] = dict(Slot="None", Grade="Common", Tier="None", WeaponType="None", BonusAttackDamage=0, BonusMaxHp=0,
                          BonusMaxMp=0, Starter=0, RequiredLevel=1, MaxStack=c[7], UseEffect=c[2], UseValue=c[3],
                          UseCooldownMs=c[4], SellPrice=c[6], DisplayName=c[1])
    for l in LOOT:
        rows[l[0]] = dict(Slot="None", Grade="Common", Tier="None", WeaponType="None", BonusAttackDamage=0, BonusMaxHp=0,
                          BonusMaxMp=0, Starter=0, RequiredLevel=1, MaxStack=l[4], UseEffect="None", UseValue=0,
                          UseCooldownMs=0, SellPrice=l[3], DisplayName=l[1])
    updates, adds = {}, {}
    for rid, cols in rows.items():
        if str(rid) in existing:
            updates[rid] = cols
        else:
            adds[rid] = {**cols, **{c: "" for c in ITEM_PATH_COLS}}
    plans.append(merge_table("ItemTable.csv", [("BonusMaxMp", "BonusMaxHp", "0")], updates, add_rows=adds))

    # ShopTable: 물약 4종 + 00등급 9종 (전체 다시 씀)
    shop = [[1001 + i, 1, c[0], c[5]] for i, c in enumerate(CONSUMABLES)]
    for it in ITEMS:
        if it["grade"] == 0:
            shop.append([1001 + len(shop), 1, it["id"], SHOP_GEAR_BUY])
    plans.append(full_table("ShopTable.csv", ["Name", "ShopId", "ItemId", "BuyPrice"], shop))
    # DropTable: 몬스터별 전부 다시 씀 (IT3). 드랍을 같이 쓰는 몬스터(LOOT_SHARE)는 본뜬 행을 맨 뒤에 덧붙인다(기존 행 번호 그대로)
    plans.append(full_table("DropTable.csv", ["Name", "MonsterId", "ItemId", "DropRate", "MinCount", "MaxCount"], drop_rows()))
    # QuestTable: 전체 다시 씀 (Q1 — 서버·UE 공용, Description은 클라이언트 전용)
    plans.append(full_table("QuestTable.csv", QUEST_HEADER, [list(q) for q in sorted(QUESTS)]))
    return plans


def full_table(name, header, rows):
    path = os.path.join(DATA, name)
    before = ""   # 아직 없는 테이블은 새로 만든다
    if os.path.exists(path):
        with open(path, encoding="utf-8", newline="") as f:
            before = f.read()
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(header)
    w.writerows(rows)
    return path, before, out.getvalue()


def write_datatables(really_write):
    changed = 0
    for path, before, after in datatable_plan():
        name = os.path.basename(path)
        if before == after:
            print(f"[--write] {name}: 바뀐 것 없음")
            continue
        changed += 1
        diff = difflib.unified_diff(before.splitlines(), after.splitlines(), f"a/{name}", f"b/{name}", lineterm="", n=0)
        print("\n".join(diff))
        if really_write:
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(after)
            print(f"[--write] {name}: 씀")
    if not really_write:
        print(f"[--diff] 바뀔 파일 {changed}개 (쓰지 않음)")


def main():
    L = ["# IT1 검사표 (balance.py가 만든 파일 — 직접 고치지 않음)", ""]
    levels = level_rows()
    grades = grade_rows()
    drops = drop_expect_rows()

    L += ["## 레벨별 기본 스탯·경험치", "",
          "다음 레벨 경험치 = 500 × 레벨, HP = 500 + 100/레벨, 공격 = 2/레벨, MP = 100 + 10/레벨. 처치 수는 참고(그 대역 일반 몬스터만 잡을 때).", "",
          "| 레벨 | 다음 레벨 경험치 | 기본 HP | 기본 공격 | 기본 MP | 대역 | 필요 처치 수 | 던전 횟수 |",
          "|---|---|---|---|---|---|---|---|"]
    rows = []
    for r in levels:
        runs = "-" if r["dungeonRuns"] is None else f"{r['dungeonRuns']:.2f}"
        L.append(f"| {r['level']} | {r['expToNext']} | {r['hp']} | {r['atk']} | {r['mp']} | {r['band']} | {r['killsToNext']:g} | {runs} |")
        rows.append([1000 + r["level"], r["level"], r["hp"], r["atk"], 1.0, 500, r["mp"], r["expToNext"]])
    L.append("")
    write_csv("PlayerStatTable.preview.csv", ["Name", "Level", "MaxHp", "AttackDamage", "AttackSpeed", "MoveSpeed", "MaxMp", "ExpToNext"], rows)

    L += ["## 장비 능력치", "", "| ID | 이름 | 등급 | 부위 | 무기 | 공격 | HP | MP | 판매가 | 기본 지급 |", "|---|---|---|---|---|---|---|---|---|---|"]
    rows = []
    for it in sorted(ITEMS, key=lambda x: (x["grade"], x["id"])):
        L.append(f"| {it['id']} | {it['name']} | {it['grade']:02d} | {it['slot']} | {it['weapon']} | {it['atk']} | {it['hp']} | {it['mp']} | {it['sell']} | {it['starter']} |")
        rows.append([it["id"], it["slot"], GRADE_ENUM[it["grade"]], TIER_ENUM[it["grade"]], it["weapon"], it["atk"], it["hp"], it["mp"], it["starter"], 1, 1, "None", 0, 0, it["sell"], it["name"]])
    for c in CONSUMABLES:
        rows.append([c[0], "None", "Common", "None", "None", 0, 0, 0, 0, 1, c[7], c[2], c[3], c[4], c[6], c[1]])
    for l in LOOT:
        rows.append([l[0], "None", "Common", "None", "None", 0, 0, 0, 0, 1, l[4], "None", 0, 0, l[3], l[1]])
    write_csv("ItemTable.preview.csv", ["Name", "Slot", "Grade", "Tier", "WeaponType", "BonusAttackDamage", "BonusMaxHp", "BonusMaxMp", "Starter", "RequiredLevel", "MaxStack", "UseEffect", "UseValue", "UseCooldownMs", "SellPrice", "DisplayName"], rows)
    L.append("")

    L += ["## 등급 교체 레벨의 전신 능력치와 무기별 지속 DPS (허수아비 60초, MP 포함)", "",
          "| 레벨 | 등급 | HP(검+방패) | 공격(검) | HP(양손검) | 공격(양손검) | MP | DPS 검 | 활 | 양손검 | 활/검 | 양손검/검 |",
          "|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for g in grades:
        L.append(f"| {g['level']} | {g['grade']} | {g['hpSword']} | {g['atkSword']} | {g['hpTwoHand']} | {g['atkTwoHand']} | {g['mp']} | "
                 f"{g['dpsSword']} | {g['dpsBow']} | {g['dpsTwoHand']} | {g['dpsBow'] / g['dpsSword']:.2f} | {g['dpsTwoHand'] / g['dpsSword']:.2f} |")
    L.append("")

    L += ["## 몬스터 (기준 = 한손검 + 방패 혼자, 몬스터 경직은 빼고 계산)", "",
          "| ID | 이름 | 표시 레벨 | HP | 공격력 | 한 대 피해 | 공격 속도 | 경험치 | 기준 플레이어 | 처치 검(초) | 활 | 양손검 | 맞아 죽는 시간 검+방패 | 양손검 | 혼자 잡을 때 큰 HP 물약 |",
          "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    rows = []
    for m in MONS.values():
        pots = "-" if m["bigPotions"] is None else m["bigPotions"]
        L.append(f"| {m['id']} | {m['name']} | {m['level']} | {m['hp']} | {m['attack']} | {m['hit']} | {m['attackSpeed']} | {m['exp']} | Lv{m['refLevel']} {m['refGrade']} | "
                 f"{m['ttkSword']} | {m['ttkBow']} | {m['ttkTwoHand']} | {m['ttdSword']} | {m['ttdTwoHand']} | {pots} |")
        rows.append([m["id"], m["level"], m["hp"], m["attack"], m["attackSpeed"], m["exp"]])
    L += ["", f"- 몬스터 스킬 9001~9005의 `BaseDamage`는 모두 {MONSTER_BASE_DAMAGE}(한 대 피해 = 공격력 + {MONSTER_BASE_DAMAGE}).",
          f"- 던전 1회(수호자 {DUNGEON_KILLS[1004]} + 사제 {DUNGEON_KILLS[1008]} + 우두머리) 경험치 {DUNGEON_RUN_EXP:,}.", ""]
    write_csv("MonsterTable.preview.csv", ["Name", "Level", "MaxHp", "AttackDamage", "AttackSpeed", "Exp"], rows)

    L += ["## 보스 패턴 (보스 전투, D-338·D-342)", "",
          "| 스킬 | 판정 | 크기 | 경고(ms) | 행동 잠금(초) | AttackScale | " + " | ".join(f"{mid} 피해(HP 대비)" for mid in PATTERN_MONSTERS) + " |",
          "|---|---|---|---|---|---|" + "---|" * len(PATTERN_MONSTERS)]
    for sid, s in BOSS_PATTERN_SKILLS.items():
        size = f"반지름 {s['Radius']}" if s["HitShape"] == "Circle" else f"길이 {s['Range']} · 폭 {s['Width']} · 이동 {s['DurationMs']}ms"
        cells = []
        for mid in PATTERN_MONSTERS:
            used = any(r[1] == mid and r[3] == sid for r in MONSTER_SKILL_ROWS) or any(r[1] == mid and r[5] == sid for r in MONSTER_PHASE_ROWS)
            d = pattern_hit(sid, MONS[mid]["attack"])
            cells.append(f"{d} ({d / MONS[mid]['refHp']:.0%})" if used else "-")
        L.append(f"| {sid} | {s['HitShape']} | {size} | {s['TelegraphMs']} | {pattern_lock_sec(sid):.1f} | {s['AttackScale']} | " + " | ".join(cells) + " |")
    L += ["", "| 우두머리 | 기본 공격만 큰 HP 물약 | 패턴 절반 피격 | 패턴 모두 피격 |", "|---|---|---|---|"]
    for mid in (1003, 1005):
        m = MONS[mid]
        L.append(f"| {mid} {m['name']} | {m['bigPotions']} | {m['patternPotions'][BOSS_HIT_RATE]} | {m['patternPotions'][1.0]} |")
    L += ["", "- 패턴은 쿨타임마다 쓰고, 패턴에 쓴 시간만큼 기본 공격이 준다고 봄(단계는 HP 몫으로 시간을 나눔, 2단계 진입 큰 원 1회 포함). 혼자면 Spread 장판도 한 번만 맞음.", ""]

    L += ["## 대역을 지나는 동안 얻는 장비 기대값 (처치 수 = 대역 경험치 ÷ 몬스터 경험치)", "",
          "| 대역 | 처치 | 등급 | 9종 합계 | 특정 아이템 하나 |", "|---|---|---|---|---|"]
    for d in drops:
        L.append(f"| {d['band']} | {d['source']} | {d['grade']} | {d['totalPieces']} | {d['perItem']} |")
    L += ["", f"- 03 특정 아이템 하나 = 던전 우두머리 평균 {10000 / GEAR_DROP[1005][3]:.0f}회, 03 아무거나 하나 = {10000 / (GEAR_DROP[1005][3] * 9):.1f}회마다. 나머지는 경매장.", ""]
    write_csv("DropTable.preview.csv", ["Name", "MonsterId", "ItemId", "DropRate", "MinCount", "MaxCount"], drop_rows())

    shop = [[1001 + i, 1, c[0], c[5]] for i, c in enumerate(CONSUMABLES)]
    for it in ITEMS:
        if it["grade"] == 0:
            shop.append([1001 + len(shop), 1, it["id"], SHOP_GEAR_BUY])
    write_csv("ShopTable.preview.csv", ["Name", "ShopId", "ItemId", "BuyPrice"], shop)
    write_csv("SkillMp.preview.csv", ["Name", "WeaponType", "Slot", "BaseDamage", "AnimMs", "CooldownMs", "MpCost", "AttackScale"],
              [[sid, s[0], s[1], s[2], s[3], s[4], s[5], s[7]] for sid, s in SKILLS.items()])

    L += ["## 퀘스트 보상", "", "| ID | 이름 | NPC | 종류 | 대상 | 수량 | 권장 레벨 | 경험치 | 골드 | 보상 아이템 |", "|---|---|---|---|---|---|---|---|---|---|"]
    qrows = []
    for q in QUESTS:
        L.append(f"| {q[0]} | {q[1]} | {q[2]} | {q[3]} | {q[4]} | {q[5]} | {q[6]} | {q[7]} | {q[8]} | {q[9]} × {q[10]} |")
        qrows.append(list(q))
    L.append("")
    write_csv("QuestTable.preview.csv", QUEST_HEADER, qrows)

    write_dash(levels, grades, drops)
    errs = checks(L, grades)
    with open(os.path.join(OUT, "report.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    sys.stdout.reconfigure(encoding="utf-8")
    if "--write" in sys.argv or "--diff" in sys.argv:
        # 검사표는 파일에만 남기고, 화면에는 CSV 변경만 보인다
        if errs:
            print("\n".join(L))
            print("[--write] 검사 오류가 있어 CSV를 쓰지 않습니다")
            return 1
        write_datatables("--write" in sys.argv)
        return 0
    print("\n".join(L))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
