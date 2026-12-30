# 개인 거래 원시 소켓 시험 (trade.sh가 부른다). 사용: python -I -X utf8 trade_test.py <포트> <묶음>
#   check  거래가 성사된 뒤 두 사람의 화면·DB·재접속 결과가 같은지: 골드만, 맞바꾸기, 스택 일부, 8개씩, 두 사람이 역할을 바꿔서
#   fail   서버가 저장을 일부러 롤백하면([Debug] DbItemFailEvery=1) 아이템·골드·거래 기록이 그대로인지
#   speed  서로 다른 거래 SPEED_TRADES건의 DB 실행 시간([itemop] Trade). 비교용으로 칸 옮기기도 잰다. 전원 관리 옵션이 고성능이 아니면 CPU 절전 때문에 값이 크게 흔들린다
import os, re, subprocess, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib"))
import movekit as mk
from movekit import rs, decode, first

CS_TRADE_SET_OFFER, CS_TRADE_LOCK, CS_TRADE_CONFIRM, CS_MOVE_ITEM = 1020, 1021, 1022, 1030
TRADE_SUCCESS, TRADE_DB_ERROR = 1, 16
POTION, MP_POTION = 8001, 8002
SPEED_TRADES, SPEED_MOVES = 120, 60
RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append(ok)
    print(f"{'PASS' if ok else 'FAIL'} {name} {detail}", flush=True)


def _signed(v):
    return v - (1 << 64) if v >= 1 << 63 else v


class Trader(mk.Client):
    def __init__(self, account):
        self.items = {}   # ItemDbId -> (종류, 수량, 장착 슬롯, 칸)
        self.trade_rejects = []
        super().__init__(account)

    def _put(self, rows):
        for body in rows:
            m = decode(body)
            self.items[first(m, 1)] = (first(m, 2), first(m, 3), first(m, 4), _signed(first(m, 5)))

    def handle(self, pid, body):
        super().handle(pid, body)
        m = decode(body) if pid in (mk.SC_INVENTORY, mk.SC_INVENTORY_UPDATE, mk.SC_TRADE_RESULT) else None
        if pid == mk.SC_INVENTORY:
            self.items = {}
            self._put(m.get(1, []))
        elif pid == mk.SC_INVENTORY_UPDATE:
            for dbid in m.get(2, []):
                # 필드 하나에 여러 값이 묶여 온다(packed varint)
                for d in (_packed(dbid) if isinstance(dbid, bytes) else [dbid]):
                    self.items.pop(d, None)
            self._put(m.get(1, []))
        elif pid == mk.SC_TRADE_RESULT:
            self.trade_rejects.append((first(m, 1), first(m, 2)))

    def bag(self, item_id=None):
        """가방의 행 [(ItemDbId, 수량)], 칸 순서."""
        rows = [(r[3], d, r[1]) for d, r in self.items.items() if r[2] == 0 and (item_id is None or r[0] == item_id)]
        return [(d, n) for _, d, n in sorted(rows)]


def _packed(data):
    out, v, shift = [], 0, 0
    for b in data:
        v |= (b & 0x7F) << shift; shift += 7
        if not b & 0x80:
            out.append(v); v, shift = 0, 0
    return out


def wait(cs, cond, what, limit=8.0):
    end = time.time() + limit
    while not cond():
        if time.time() >= end or any(c.closed for c in cs):
            raise RuntimeError(f"기다리던 것이 오지 않음: {what} (거부 {[c.trade_rejects for c in cs]}, 끊김 {[c.closed for c in cs]})")
        for c in cs:
            c.pump(0.005)


def offer(rows, gold):
    return b"".join(mk.f_msg(1, rs.f_int(1, d) + rs.f_int(3, n)) for d, n in rows) + rs.f_int(2, gold)


def trade(a, b, give_a=(), gold_a=0, give_b=(), gold_b=0):
    """a가 신청해 확정까지 간다. 두 사람이 받은 종료 사유를 돌려준다."""
    cs = (a, b)
    n_req, n_end = len(b.trade_requests), len(a.trade_ends)
    a.send(mk.CS_TRADE_REQUEST, rs.f_int(1, b.id))
    wait(cs, lambda: len(b.trade_requests) > n_req, "거래 신청")
    b.send(mk.CS_TRADE_RESPOND, rs.f_int(1, 1))
    states = [sum(1 for _, p in c.log if p == mk.SC_TRADE_STATE) for c in cs]
    wait(cs, lambda: sum(1 for _, p in b.log if p == mk.SC_TRADE_STATE) >= states[1] + 1, "수락")
    a.send(CS_TRADE_SET_OFFER, offer(give_a, gold_a))
    b.send(CS_TRADE_SET_OFFER, offer(give_b, gold_b))
    seen = sum(1 for _, p in b.log if p == mk.SC_TRADE_STATE)
    wait(cs, lambda: sum(1 for _, p in b.log if p == mk.SC_TRADE_STATE) >= seen + 2, "제시")   # 제시가 바뀌면 잠금이 풀리므로 둘 다 반영된 뒤 잠근다
    for pid, body in ((CS_TRADE_LOCK, rs.f_int(1, 1)), (CS_TRADE_CONFIRM, b"")):
        seen = sum(1 for _, p in b.log if p == mk.SC_TRADE_STATE)
        a.send(pid, body); b.send(pid, body)
        if pid == CS_TRADE_LOCK:
            wait(cs, lambda: sum(1 for _, p in b.log if p == mk.SC_TRADE_STATE) >= seen + 2, "잠금")
    wait(cs, lambda: len(a.trade_ends) > n_end and len(b.trade_ends) > n_end, "거래 끝")
    return a.trade_ends[-1], b.trade_ends[-1]


def give(c, item_id, count):
    n = len(c.inv_updates)
    c.send(mk.CS_DEV_GIVE, rs.f_int(1, item_id) + rs.f_int(2, count))
    wait([c], lambda: len(c.inv_updates) > n, "개발 지급")
    c.pump(0.2)   # 아이템 요청 최소 간격


def db_rows(query):
    r = subprocess.run(["sqlcmd", "-S", r".\SQLEXPRESS", "-d", mk.DB_NAME, "-E", "-I", "-b", "-h", "-1", "-W", "-s", "|", "-Q", "SET NOCOUNT ON; " + query],
                       capture_output=True, text=True, timeout=60)
    if r.returncode != 0:
        raise RuntimeError("sqlcmd 실패: " + (r.stdout + r.stderr)[:300])
    return [line.strip().split("|") for line in r.stdout.splitlines() if line.strip()]


def db_state(account):
    """DB의 (아이템 행, 골드) — Trader.items와 같은 모양."""
    rows = db_rows(f"SELECT I.ItemDbId, I.ItemId, I.[Count], I.EquipSlot, I.BagSlot FROM Player_Item I JOIN Player_Info P ON P.PlayerId = I.OwnerId "
                   f"JOIN User_Account A ON A.AccountId = P.AccountId WHERE A.LoginId = '{account}' AND I.Location IN (1, 2)")
    gold = db_rows(f"SELECT P.Gold FROM Player_Info P JOIN User_Account A ON A.AccountId = P.AccountId WHERE A.LoginId = '{account}'")
    return {int(r[0]): tuple(int(v) for v in r[1:]) for r in rows}, int(gold[0][0])


def trade_logs():
    return int(mk.db_scalar("SELECT COUNT(*) FROM Trade_Log"))


def same_as_db(name, a, b):
    for c, account in ((a, "Test1"), (b, "Test2")):
        items, gold = db_state(account)
        check(f"{name}-{account}-db", items == c.items and gold == c.gold,
              f"골드 화면 {c.gold} DB {gold}, 다른 행 {sorted(set(items.items()) ^ set(c.items.items()))[:4]}")


def kinds(rows, c):
    return sorted((c.items[d][0], n) for d, n in rows)


def run_case(name, a, b, give_a=(), gold_a=0, give_b=(), gold_b=0):
    totals, logs = mk.db_totals(), trade_logs()
    before = [(dict(c.items), c.gold) for c in (a, b)]
    want_a, want_b = kinds(give_b, b), kinds(give_a, a)
    ends = trade(a, b, give_a, gold_a, give_b, gold_b)
    for c in (a, b):
        c.pump(0.2)
    check(f"{name}-end", ends == (TRADE_SUCCESS, TRADE_SUCCESS), f"끝 {ends}")
    check(f"{name}-gold", (a.gold, b.gold) == (before[0][1] - gold_a + gold_b, before[1][1] - gold_b + gold_a), f"{before[0][1]}/{before[1][1]} → {a.gold}/{b.gold}")
    for c, side, want, gave in ((a, 0, want_a, give_a), (b, 1, want_b, give_b)):
        old = before[side][0]
        got = sorted((c.items[d][0], c.items[d][1]) for d in set(c.items) - set(old))
        left = all((d not in c.items) if old[d][1] == n else c.items.get(d, (0, 0))[1] == old[d][1] - n for d, n in gave)
        check(f"{name}-{'AB'[side]}-items", got == want and left, f"받음 {got} 기대 {want}, 내놓은 행 정리 {left}")
    check(f"{name}-totals", mk.db_totals() == totals, f"{totals} → {mk.db_totals()}")
    check(f"{name}-log", trade_logs() == logs + 1, f"거래 기록 {logs} → {trade_logs()}")
    want_log = [str(gold_a), str(gold_b)] + [",".join(f"{d}:{before[side][0][d][0]}:{n}" for d, n in rows) for side, rows in ((0, give_a), (1, give_b))]
    got_log = db_rows("SELECT TOP 1 GoldA, GoldB, ItemsA, ItemsB FROM Trade_Log ORDER BY TradeId DESC")[0]
    check(f"{name}-log-text", got_log == want_log, f"{got_log} 기대 {want_log}")
    same_as_db(name, a, b)


def enter_near():
    """두 사람이 접속해 거래 거리 안에 선다."""
    a, b = Trader("Test1").enter(), Trader("Test2").enter()
    print(f"거리 {((a.x - b.x) ** 2 + (a.y - b.y) ** 2) ** 0.5:.0f}cm를 걸어서 좁힌다", flush=True)
    if not b.walk_to(a.x, a.y, stop_cm=200.0, limit_s=30.0):
        raise RuntimeError("Test2가 Test1 옆까지 걷지 못함")
    a.pump(0.2)
    return a, b


def enter_pair():
    a, b = enter_near()
    give(b, MP_POTION, 90)
    return a, b


def t_check():
    a, b = enter_pair()
    give(a, MP_POTION, 90)
    gear = lambda c: [(d, n) for d, n in c.bag() if n == 1]
    run_case("gold-only", a, b, gold_a=7)
    run_case("item-for-gold", a, b, give_a=gear(a)[:1], gold_b=123)
    run_case("swap", a, b, give_a=gear(a)[:1], give_b=gear(b)[:1])
    run_case("part", a, b, give_a=[(a.bag(MP_POTION)[0][0], 30)], gold_b=5)
    run_case("full", a, b, give_a=gear(a)[:7] + [(a.bag(MP_POTION)[0][0], 1)], gold_a=1, give_b=gear(b)[:6] + [(b.bag(POTION)[0][0], 2), (b.bag(MP_POTION)[0][0], 3)], gold_b=9)
    # 다시 접속해도 같은 것을 받는다
    want = [(dict(c.items), c.gold) for c in (a, b)]
    a.close(rst=False); b.close(rst=False)
    time.sleep(1.5)
    a, b = Trader("Test1").enter(), Trader("Test2").enter()
    check("relogin", [(c.items, c.gold) for c in (a, b)] == want, "다시 접속한 뒤 아이템·골드가 다름")
    a.close(rst=False); b.close(rst=False)


def t_fail():
    a, b = enter_near()
    totals, logs, before = mk.db_totals(), trade_logs(), [(dict(c.items), c.gold) for c in (a, b)]
    ends = trade(a, b, a.bag()[:3] + [(a.bag(POTION)[0][0], 5)], 10, b.bag()[:2], 20)
    for c in (a, b):
        c.pump(0.3)
    check("fail-end", ends == (TRADE_DB_ERROR, TRADE_DB_ERROR), f"끝 {ends}")
    check("fail-stay", not a.closed and not b.closed, "롤백이 확인됐으므로 끊지 않는다")
    check("fail-same", [(c.items, c.gold) for c in (a, b)] == before and mk.db_totals() == totals and trade_logs() == logs, "롤백인데 바뀐 것이 있음")
    same_as_db("fail", a, b)
    a.close(rst=False); b.close(rst=False)


def t_speed():
    a, b = enter_pair()
    for i in range(SPEED_TRADES):
        # 실제 거래처럼 아이템·칸·금액이 매번 다르다: 아이템 ↔ 골드, 아이템 ↔ 아이템, 스택 일부 ↔ 골드
        give_side, take_side = (a, b) if i % 2 == 0 else (b, a)
        gear = [r for r in give_side.bag() if r[1] == 1]
        back = [r for r in take_side.bag() if r[1] == 1]
        stack = max(give_side.bag(MP_POTION), key=lambda r: r[1], default=None)
        if i % 3 == 1 and back:
            ends = trade(give_side, take_side, [gear[i % len(gear)]], 0, [back[i % len(back)]], 1 + i % 7)
        elif i % 3 == 2 and stack and stack[1] > 2:
            ends = trade(give_side, take_side, [(stack[0], 1 + i % 2)], 0, (), 3 + i % 11)
        else:
            ends = trade(give_side, take_side, [gear[i % len(gear)]], 0, (), 2 + i % 13)
        if ends != (TRADE_SUCCESS, TRADE_SUCCESS):
            check("speed-trades", False, f"{i}번째 거래 {ends}"); return
        for c in (a, b):
            c.pump(0.06)   # 신청 최소 간격 100ms
    for i in range(SPEED_MOVES):
        n = len(a.inv_updates)
        used = {r[3] for r in a.items.values()}
        a.send(CS_MOVE_ITEM, rs.f_int(1, a.bag()[0][0]) + rs.f_int(2, 60 + i % 15 if 60 + i % 15 not in used else 79))
        wait([a], lambda: len(a.inv_updates) > n, "칸 옮기기")
        a.pump(0.11)
    time.sleep(6.0)   # 마지막 [itemop] 줄
    a.close(rst=False); b.close(rst=False)
    ms = {}
    with open(os.path.join(os.environ["JH_RUN_DIR"], "server_console.txt"), encoding="utf-8", errors="replace") as f:
        for kind, n, avg, p99 in re.findall(r" (Trade|Move)=(\d+) ([\d.]+)/([\d.]+) ", "".join(line for line in f if "[itemop]" in line)):
            ms.setdefault(kind, []).append((int(n), float(avg), float(p99)))
    for kind, rows in ms.items():
        total = sum(r[0] for r in rows)
        print(f"MEASURE {kind} {total}건 DB 실행 평균 {sum(r[0] * r[1] for r in rows) / total:.2f}ms, 구간 p99 최대 {max(r[2] for r in rows):.1f}ms", flush=True)
    done = sum(r[0] for r in ms.get("Trade", []))
    check("speed-trades", done == SPEED_TRADES, f"서버가 센 거래 {done}")


def main():
    port, group = int(sys.argv[1]), sys.argv[2]
    rs.connect.__defaults__ = ("127.0.0.1", port) + rs.connect.__defaults__[2:]
    try:
        {"check": t_check, "fail": t_fail, "speed": t_speed}[group]()
    except Exception as e:
        check(f"{group}-error", False, repr(e))
    good = sum(RESULTS)
    print(f"합계 PASS {good} / FAIL {len(RESULTS) - good}", flush=True)
    sys.exit(0 if RESULTS and good == len(RESULTS) else 1)


if __name__ == "__main__":
    main()
