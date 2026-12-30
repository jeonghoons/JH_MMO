# DB 작업 줄이 밀릴 때 새 요청만 거부하는지 보는 원시 소켓 시험 (regress.sh의 db_busy 묶음). 사용: python -I -X utf8 db_busy_test.py <포트>
# 서버 설정: Connections=1·DbSaveDelayMs=3000 — 아이템 작업 두 건이면 뒤 요청은 1초(MaxQueueWaitMs)를 넘겨 기다린다.
#   Test1·Test2의 지급이 줄을 막은 동안 Test3의 요청·새 로그인·새 가입은 바로 거부되고, 이미 합의한 Test3·Test4의 거래는 성사된다.
#   줄이 풀리면 다시 받는다. 한 연결이 인증·가입을 겹쳐 보내면 둘째는 밀림과 상관없이 거부된다.
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # -I는 스크립트 폴더를 경로에 넣지 않는다
import trade_test as tt
from trade_test import Trader, check, mk, rs, first, decode

CS_SIGNUP, SC_SIGNUP = 1001, 2001
CS_CHANGE_EQUIP, SC_CHANGE_EQUIP_RESULT = 1009, 2013
CS_USE_ITEM, CS_AUCTION_MY, SC_AUCTION_RESULT = 1015, 1028, 2026
CS_QUEST_REQUEST, SC_QUEST_RESULT = 1038, 2044
ITEM_TRY_LATER, EQUIP_TRY_LATER, QUEST_TRY_LATER, AUCTION_TRY_LATER = 21, 16, 18, 20
LOGIN_NO_ACCOUNT, LOGIN_BUSY = 2, 6
WEAPON = 6
QUICK_S = 0.5   # 거부는 줄을 기다리지 않으므로 이 안에 온다


class Player(Trader):
    def __init__(self, account):
        self.answers = []   # (패킷 id, 결과)
        super().__init__(account)

    def handle(self, pid, body):
        super().handle(pid, body)
        field = {mk.SC_ITEM_RESULT: 2, SC_CHANGE_EQUIP_RESULT: 1, SC_QUEST_RESULT: 3, SC_AUCTION_RESULT: 2}.get(pid)
        if field:
            self.answers.append((pid, first(decode(body), field)))

    def ask(self, pid, body=b""):
        """요청 하나를 보내고 QUICK_S 안에 온 거부 [(패킷 id, 결과)]를 돌려준다."""
        seen = len(self.answers)
        self.send(pid, body)
        end = time.time() + QUICK_S
        while len(self.answers) == seen and time.time() < end:
            self.pump(0.02)
        return self.answers[seen:]


class Visitor:
    """로그인하지 않은 연결."""
    def __init__(self):
        self.sock = rs.connect()
        self.reader = rs.Reader(self.sock)

    def login(self, account):
        self.sock.sendall(rs.login(account, "1234", dummy=False))

    def signup(self, account):
        self.sock.sendall(rs.packet(CS_SIGNUP, rs.f_str(1, account) + rs.f_str(2, "1234") + rs.f_int(3, 1)))

    def answer(self, pid, timeout):
        """그 패킷의 본문. 시간 안에 안 오면 None."""
        try:
            body = self.reader.wait_for(pid, timeout)
        except TimeoutError:
            return None
        return None if body is None else decode(body)


def signup_answer(m):
    """(성공, 이미 있는 아이디, 잠시 뒤에 다시)"""
    return None if m is None else (first(m, 1), first(m, 2), first(m, 3))


def login_answer(m):
    return None if m is None else first(m, 2)


def main():
    rs.connect.__defaults__ = ("127.0.0.1", int(sys.argv[1])) + rs.connect.__defaults__[2:]
    try:
        run()
    except Exception as e:
        check("db_busy-error", False, repr(e))
    good = sum(tt.RESULTS)
    print(f"합계 PASS {good} / FAIL {len(tt.RESULTS) - good}", flush=True)
    sys.exit(0 if tt.RESULTS and good == len(tt.RESULTS) else 1)


def run():
    a, b, c, d = cs = [Player(f"Test{i}").enter() for i in (1, 2, 3, 4)]
    if not d.walk_to(c.x, c.y, stop_cm=200.0, limit_s=30.0):
        raise RuntimeError("Test4가 Test3 옆까지 걷지 못함")
    states = lambda p: sum(1 for _, pid in p.log if pid == mk.SC_TRADE_STATE)
    c.send(mk.CS_TRADE_REQUEST, rs.f_int(1, d.id))
    tt.wait(cs, lambda: d.trade_requests, "거래 신청")
    d.send(mk.CS_TRADE_RESPOND, rs.f_int(1, 1))
    tt.wait(cs, lambda: states(d) >= 1, "수락")
    for p, pid, body in ((c, tt.CS_TRADE_SET_OFFER, tt.offer((), 3)), (c, tt.CS_TRADE_LOCK, rs.f_int(1, 1)), (d, tt.CS_TRADE_LOCK, rs.f_int(1, 1))):
        seen = states(d)
        p.send(pid, body)
        tt.wait(cs, lambda: states(d) > seen, "제시·잠금")
    gold = [p.gold for p in cs]

    start = block_queue(a, b)
    # 줄이 아직 짧을 때: 한 연결의 둘째 인증·가입만 거부된다
    twice_login, twice_signup = Visitor(), Visitor()
    twice_login.login("NoSuchA1"); twice_login.login("NoSuchB1")
    twice_signup.signup("Test1"); twice_signup.signup("Test2")
    got = login_answer(twice_login.answer(rs.SC_LOGIN, QUICK_S))
    check("one-login-per-connection", got == LOGIN_BUSY, f"둘째 로그인 {got}")
    got = signup_answer(twice_signup.answer(SC_SIGNUP, QUICK_S))
    check("one-signup-per-connection", got == (0, 0, 1), f"둘째 가입 {got}")

    # 맨 앞에서 기다리는 지급이 1초를 넘긴 뒤
    wait_blocked(cs, start)
    potion = c.bag(tt.POTION)[0][0]
    for name, pid, body, want in (
            ("move", tt.CS_MOVE_ITEM, rs.f_int(1, potion) + rs.f_int(2, 70), (mk.SC_ITEM_RESULT, ITEM_TRY_LATER)),
            ("equip", CS_CHANGE_EQUIP, rs.f_int(1, WEAPON), (SC_CHANGE_EQUIP_RESULT, EQUIP_TRY_LATER)),
            ("quest", CS_QUEST_REQUEST, rs.f_int(1, 1) + rs.f_int(2, 1), (SC_QUEST_RESULT, QUEST_TRY_LATER)),
            ("auction", CS_AUCTION_MY, b"", (SC_AUCTION_RESULT, AUCTION_TRY_LATER))):
        got = c.ask(pid, body)
        check(f"busy-{name}", got == [want], f"{got} 기대 {want}")
    newcomer = Visitor()
    newcomer.login("Test1")
    got = login_answer(newcomer.answer(rs.SC_LOGIN, QUICK_S))
    check("busy-login", got == LOGIN_BUSY and not a.closed, f"{got}, 접속 중이던 Test1 끊김 {a.closed}")
    newcomer.signup("Test1")
    got = signup_answer(newcomer.answer(SC_SIGNUP, QUICK_S))
    check("busy-signup", got == (0, 0, 1), f"{got}")
    check("still-busy", a.gold == gold[0] and b.gold == gold[1], "거부를 보는 사이 줄이 풀림(지연 설정 확인)")

    # 이미 합의한 거래와 받아 둔 일은 끝까지 간다
    c.send(tt.CS_TRADE_CONFIRM); d.send(tt.CS_TRADE_CONFIRM)
    tt.wait(cs, lambda: c.trade_ends and d.trade_ends, "거래 끝", 20.0)
    check("agreed-trade", (c.trade_ends[-1], d.trade_ends[-1]) == (tt.TRADE_SUCCESS, tt.TRADE_SUCCESS), f"{c.trade_ends} {d.trade_ends}")
    for p in cs:
        p.pump(0.3)
    check("accepted-work", [p.gold - g for p, g in zip(cs, gold)] == [5, 5, -3, 3], f"골드 변화 {[p.gold - g for p, g in zip(cs, gold)]}")
    got = login_answer(twice_login.answer(rs.SC_LOGIN, 5.0))
    check("first-login-answered", got == LOGIN_NO_ACCOUNT, f"첫 로그인 {got}")
    got = signup_answer(twice_signup.answer(SC_SIGNUP, 5.0))
    check("first-signup-answered", got == (0, 1, 0), f"첫 가입 {got}")

    # 물약: HP가 가득이면 밀림을 보기 전에 거부되므로, HP를 낮춰 새로 접속한 직후(자연 회복 전)에 본다. 줄이 풀리면 다시 받는다
    c.close(rst=False)
    d.pump(4.0)   # Test3의 마지막 저장(3초 지연)이 끝난 뒤에 고친다
    mk.db_scalar("UPDATE I SET Hp = 10 FROM Player_Info I JOIN User_Account A ON A.AccountId = I.AccountId WHERE A.LoginId = 'Test3'; SELECT 1")
    c = Player("Test3").enter()
    start = block_queue(a, b)
    wait_blocked([a, b, c, d], start)
    got = c.ask(CS_USE_ITEM, rs.f_int(1, potion))
    check("busy-use", got == [(mk.SC_ITEM_RESULT, ITEM_TRY_LATER)], f"{got}")
    n = len(b.inv_updates)
    tt.wait([a, b, c, d], lambda: len(b.inv_updates) > n, "줄이 풀림", 12.0)
    n = len(c.inv_updates)
    c.send(CS_USE_ITEM, rs.f_int(1, potion))
    tt.wait([c], lambda: len(c.inv_updates) > n, "풀린 뒤 물약", 8.0)
    newcomer.login("NoSuchA1")
    got = login_answer(newcomer.answer(rs.SC_LOGIN, 5.0))
    check("after", c.bag(tt.POTION)[0][1] == 19 and got == LOGIN_NO_ACCOUNT, f"물약 {c.bag(tt.POTION)}, 로그인 {got}")
    for p in (a, b, c, d):
        p.close(rst=False)
    for v in (twice_login, twice_signup, newcomer):
        v.sock.close()


def block_queue(a, b):
    """3초짜리 지급 둘로 줄을 막는다: a의 것은 실행 중, b의 것은 맨 앞에서 기다린다. 시작한 시각을 돌려준다."""
    start = time.time()
    a.give_gold(5)
    a.pump(0.2)
    b.give_gold(5)
    return start


def wait_blocked(cs, start):
    """맨 앞에서 기다리는 지급이 1초(MaxQueueWaitMs)를 넘길 때까지."""
    while time.time() - start < 1.6:
        for p in cs:
            p.pump(0.02)


if __name__ == "__main__":
    main()
