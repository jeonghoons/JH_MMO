# A5.2 봇 계정(bot_0 ~ bot_{N-1}) 생성 SQL을 만든다(D-296). 사용: python -I make_bot_accounts.py [계정 수=5000] [출력=bot_accounts.sql] [봇 --mix 값]
# 세 번째 인자를 주면 전원 1레벨 대신 1~30레벨을 고르게 나누고 레벨에 맞는 장비·물약·퀘스트 진행을 넣는다. 값은 봇에 줄 --mix와 같아야 한다 —
# 봇 번호마다의 프로필을 봇과 같은 규칙으로 계산해 던전 봇은 20레벨 이상, 파티·던전 묶음은 같은 레벨로 맞춘다.
# 만든 SQL은 한 트랜잭션으로 ① 'bot_' 계정의 흔적(경매·우편·퀘스트·빠른 칸·아이템·캐릭터·계정)을 지우고 ② 같은 내용으로 다시 넣는다.
# 그래서 실행할 때마다 봇 계정이 같은 처음 상태가 된다(서버를 끈 채로 실행). Test1~4·dummy는 건드리지 않는다.
# 외형(D-294와 같은 규칙)·인벤토리·골드는 ItemTable에서 고르며 시드가 고정이라 매번 같다.
# 비밀번호는 서버와 같은 PBKDF2-HMAC-SHA256 해시로 넣는다(SV1, D-372 — 반복 횟수는 PasswordHash.h ITERATIONS, 5,000개에 약 40초).
import csv, hashlib, os, random, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))   # Load → Tests → Server → 저장소
COUNT = int(sys.argv[1]) if len(sys.argv) > 1 else 5000
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(REPO, 'Server', 'PerfResults', 'bot_accounts.sql')   # 생성물이라 git 제외 폴더에 둔다
MIX = sys.argv[3] if len(sys.argv) > 3 else ''
PASSWORD = '1234'
SEED = 20261124

def hash_iterations():
    path = os.path.join(REPO, 'Server', 'GameServer', 'Db', 'PasswordHash.h')
    with open(path, encoding='utf-8') as f:
        m = re.search(r'constexpr int32_t ITERATIONS = (\d+);', f.read())
    assert m, f'{path}에서 ITERATIONS를 찾지 못함'
    return int(m.group(1))

ITERATIONS = hash_iterations()

def read_table(name):
    with open(os.path.join(REPO, 'Common', 'DataTable', name), encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))

items = read_table('ItemTable.csv')
stats = read_table('PlayerStatTable.csv')
max_hp = {int(r['Level']): int(r['MaxHp']) for r in stats}
exp_to_next = {int(r['Level']): int(r['ExpToNext']) for r in stats}

SLOT_NO = {'Head': 1, 'Top': 2, 'Bottom': 3, 'Gloves': 4, 'Boots': 5, 'Weapon': 6, 'Offhand': 7}
armor = {s: [int(r['Name']) for r in items if r['Slot'] == s] for s in ('Head', 'Top', 'Bottom', 'Gloves', 'Boots')}
weapons = {k: [int(r['Name']) for r in items if r['Slot'] == 'Weapon' and r['WeaponType'] == k] for k in ('Sword', 'Bow', 'TwoHandSword')}
offhand = [int(r['Name']) for r in items if r['Slot'] == 'Offhand']
heal = [int(r['Name']) for r in items if r['UseEffect'] in ('HealHp', 'HealMp')]
max_stack = {int(r['Name']): int(r['MaxStack']) for r in items}
gear = [i for s in armor.values() for i in s] + [i for w in weapons.values() for i in w] + offhand
for k, v in list(armor.items()) + list(weapons.items()) + [('Offhand', offhand), ('heal', heal)]:
    assert v, f'ItemTable에 후보가 없음: {k}'

PARTY_SIZE = 4            # 봇의 기본 파티 크기(BotParty.cpp)
DUNGEON_MIN_LEVEL = 20
GRADE_BY_LEVEL = ((25, ('Rare', 'Epic')), (15, ('Rare',)), (7, ('Uncommon', 'Rare')), (3, ('Common', 'Uncommon')), (1, ('Common',)))
PROFILE_ORDER = ('idle', 'move', 'turn', 'chat', 'hunt', 'loot', 'trade', 'auction', 'solo', 'party', 'dungeon', 'town', 'shop')   # BotEngine.h BotProfile


def assign_profiles(mix_text, count):
    """봇 번호 → (프로필, 같은 프로필 안의 순번). BotEngine::Start와 같은 규칙(비율에 가장 모자란 것부터)."""
    mix = {k: 0 for k in PROFILE_ORDER}
    for part in mix_text.split(','):
        name, pct = part.split('=')
        mix[name] += int(pct)
    assert sum(mix.values()) == 100, f'--mix 합이 100이 아님: {mix_text}'
    given = {k: 0 for k in PROFILE_ORDER}
    result = []
    for i in range(count):
        # 비율 % × 번호를 정수로 비교해 봇(double)과 같은 순서로 고른다
        name = max((k for k in PROFILE_ORDER if mix[k] > 0), key=lambda k: ((i + 1) * mix[k] / 100.0 - given[k], -PROFILE_ORDER.index(k)))
        result.append((name, given[name]))
        given[name] += 1
    return result


def assign_levels(mix_text, count):
    """봇 번호 → 레벨(1~30 고르게). 장비 난수열을 건드리지 않게 따로 뽑는다."""
    level_rng = random.Random(SEED + 2)
    party_levels = {}
    levels = []
    for name, ordinal in assign_profiles(mix_text, count):
        low = DUNGEON_MIN_LEVEL if name == 'dungeon' else 1
        if name in ('party', 'dungeon'):
            key = (name, ordinal // PARTY_SIZE)
            if key not in party_levels:
                party_levels[key] = level_rng.randint(low, 30)
            levels.append(party_levels[key])
        else:
            levels.append(level_rng.randint(low, 30))
    return levels


def pick_gear(candidates, level):
    """레벨에 맞는 등급의 장비만 남긴다."""
    grades = next(g for low, g in GRADE_BY_LEVEL if level >= low)
    return [i for i in candidates if grade[i] in grades]


def quest_rows(i, level):
    """권장 레벨이 3 넘게 지난 퀘스트는 끝냄, 그 안쪽은 진행 중(처치 수는 목표 아래에서 고르게)."""
    result = []
    for q in quests:
        gap = level - int(q['RecommendLevel'])
        if gap < 0:
            continue
        if gap > 3:
            result.append((i, int(q['Name']), 2, int(q['Count']) if q['Kind'] == 'Kill' else 0))
        else:
            result.append((i, int(q['Name']), 1, rng.randrange(int(q['Count'])) if q['Kind'] == 'Kill' else 0))
    return result


quests = read_table('QuestTable.csv')
grade = {int(r['Name']): r['Grade'] for r in items}
heal_value = {int(r['Name']): (r['UseEffect'], int(r['UseValue'])) for r in items if r['UseEffect'] in ('HealHp', 'HealMp')}
levels = assign_levels(MIX, COUNT) if MIX else [1] * COUNT

rng = random.Random(SEED)
salt_rng = random.Random(SEED + 1)   # salt 전용 — rng의 난수열을 소모하지 않아 장비·골드·아이템 행이 해시 전 판(A5.4b)과 같다
accounts = []   # (idx, login, playerType, gold, salt, hash, level, exp, hp)
quest_data = []   # (idx, questId, state, progress)
rows = []       # (idx, itemId, count, location, equipSlot, bagSlot)
for i in range(COUNT):
    ptype = 1 if rng.random() < 0.5 else 2
    gold = rng.randint(1000, 5000)
    salt = salt_rng.randbytes(16)   # 시드 고정이라 매번 같은 SQL(시험 계정 전용 — 서버 가입은 BCryptGenRandom)
    pwhash = hashlib.pbkdf2_hmac('sha256', PASSWORD.encode(), salt, ITERATIONS, 32)
    level = levels[i]
    exp = rng.randrange(max(1, exp_to_next[level])) if MIX else 0
    if MIX:
        gold += level * 200
        quest_data += quest_rows(i, level)
    accounts.append((i, f'bot_{i}', ptype, gold, salt.hex(), pwhash.hex(), level, exp, max_hp[level]))
    usable = (lambda cand: pick_gear(cand, level)) if MIX else (lambda cand: cand)
    for s, cand in armor.items():
        if rng.random() >= 0.15:
            rows.append((i, rng.choice(usable(cand)), 1, 2, SLOT_NO[s], -1))
    kind = rng.choice(('Sword', 'Bow', 'TwoHandSword'))
    rows.append((i, rng.choice(usable(weapons[kind])), 1, 2, 6, -1))
    if kind == 'Sword' and rng.random() < 0.5:
        rows.append((i, rng.choice(usable(offhand)), 1, 2, 7, -1))
    # 인벤토리: 물약 두 스택 + 거래·경매에 쓸 장비 3~5개
    bag = 0
    # 레벨을 나눌 때는 HP·MP 물약을 하나씩: 8레벨부터 가장 큰 물약, 그 아래는 가장 작은 물약
    big = level >= 8
    level_heal = [max((p for p in heal if heal_value[p][0] == e), key=lambda p: heal_value[p][1] if big else -heal_value[p][1]) for e in ('HealHp', 'HealMp')]
    for pid in (level_heal if MIX else rng.sample(heal, 2)):
        rows.append((i, pid, min(20, max_stack[pid]), 1, 0, bag)); bag += 1
    for _ in range(rng.randint(3, 5)):
        rows.append((i, rng.choice(gear), 1, 1, 0, bag)); bag += 1

def chunks(seq, n=900):
    for k in range(0, len(seq), n):
        yield seq[k:k + n]

out = []
w = out.append
w('-- 자동 생성: make_bot_accounts.py (수정하지 말 것). 서버를 끈 채로 실행.')
w('-- sqlcmd -S ".\\SQLEXPRESS" -d GameServer -E -I -b -f 65001 -h -1 -W -i bot_accounts.sql')
w('SET NOCOUNT ON; SET XACT_ABORT ON;')
w('BEGIN TRAN;')
w("DECLARE @P TABLE (PlayerId BIGINT PRIMARY KEY);")
w("INSERT INTO @P SELECT p.PlayerId FROM Player_Info p JOIN User_Account a ON a.AccountId = p.AccountId WHERE a.LoginId LIKE 'bot[_]%';")
w('DELETE s FROM Auction_Sale s WHERE s.BuyerId IN (SELECT PlayerId FROM @P) OR s.ListingId IN (SELECT ListingId FROM Auction_Listing WHERE SellerId IN (SELECT PlayerId FROM @P));')
w('DELETE FROM Player_Mail WHERE PlayerId IN (SELECT PlayerId FROM @P) OR ListingId IN (SELECT ListingId FROM Auction_Listing WHERE SellerId IN (SELECT PlayerId FROM @P));')
w('DELETE FROM Auction_Listing WHERE SellerId IN (SELECT PlayerId FROM @P);')
w('DELETE FROM Player_Quest WHERE PlayerId IN (SELECT PlayerId FROM @P);')
w('DELETE FROM Player_QuickSlot WHERE PlayerId IN (SELECT PlayerId FROM @P);')
w('DELETE FROM Trade_Log WHERE PlayerA IN (SELECT PlayerId FROM @P) OR PlayerB IN (SELECT PlayerId FROM @P);')
w('DELETE FROM Player_Item WHERE OwnerId IN (SELECT PlayerId FROM @P);')
w('DELETE FROM Player_Info WHERE PlayerId IN (SELECT PlayerId FROM @P);')
w("DELETE FROM User_Account WHERE LoginId LIKE 'bot[_]%';")
w('CREATE TABLE #B (Idx INT PRIMARY KEY, LoginId VARCHAR(50), PlayerType INT, Gold BIGINT, Salt CHAR(32), Hash CHAR(64), Lv INT, Exp BIGINT, Hp INT);')
w('CREATE TABLE #Q (Idx INT, QuestId INT, State TINYINT, Progress INT);')
w('CREATE TABLE #I (Idx INT, ItemId INT, Cnt INT, Loc TINYINT, EquipSlot TINYINT, BagSlot INT);')
for part in chunks(accounts):
    w('INSERT INTO #B VALUES ' + ','.join(f"({i},'{l}',{t},{g},'{sa}','{h}',{lv},{e},{hp})" for i, l, t, g, sa, h, lv, e, hp in part) + ';')
for part in chunks(rows):
    w('INSERT INTO #I VALUES ' + ','.join(f'({a},{b},{c},{d},{e},{f})' for a, b, c, d, e, f in part) + ';')
for part in chunks(quest_data):
    w('INSERT INTO #Q VALUES ' + ','.join(f'({a},{b},{c},{d})' for a, b, c, d in part) + ';')
w(f"INSERT INTO User_Account (LoginId, PasswordSalt, PasswordHash, PasswordIter) SELECT LoginId, Salt, Hash, {ITERATIONS} FROM #B ORDER BY Idx;")
w('INSERT INTO User_Info (AccountId) SELECT a.AccountId FROM User_Account a JOIN #B b ON b.LoginId = a.LoginId;')
w('INSERT INTO Player_Info (AccountId, Name, PlayerType, [Level], Exp, Hp, Gold) SELECT a.AccountId, b.LoginId, b.PlayerType, b.Lv, b.Exp, b.Hp, b.Gold FROM User_Account a JOIN #B b ON b.LoginId = a.LoginId ORDER BY b.Idx;')
w('INSERT INTO Player_Item (OwnerId, ItemId, [Count], Location, EquipSlot, BagSlot) SELECT p.PlayerId, i.ItemId, i.Cnt, i.Loc, i.EquipSlot, i.BagSlot FROM #I i JOIN #B b ON b.Idx = i.Idx JOIN Player_Info p ON p.Name = b.LoginId;')
w('INSERT INTO Player_Quest (PlayerId, QuestId, State, Progress, CompletedAt) SELECT p.PlayerId, q.QuestId, q.State, q.Progress, CASE WHEN q.State = 2 THEN SYSDATETIME() END FROM #Q q JOIN #B b ON b.Idx = q.Idx JOIN Player_Info p ON p.Name = b.LoginId;')
w('DROP TABLE #B; DROP TABLE #I; DROP TABLE #Q;')
w('COMMIT TRAN;')
w("SELECT COUNT(*) AS bots, (SELECT COUNT(*) FROM Player_Item it JOIN Player_Info p ON p.PlayerId = it.OwnerId WHERE p.Name LIKE 'bot[_]%') AS items FROM Player_Info WHERE Name LIKE 'bot[_]%';")
with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('\n'.join(out) + '\n')
print(f'{OUT}: accounts {len(accounts)}, item rows {len(rows)}, quest rows {len(quest_data)}')
