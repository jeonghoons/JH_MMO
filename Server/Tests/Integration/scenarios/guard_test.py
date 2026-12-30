# 이동 검증·추방·계정 정지 시험(원시 소켓, 계정 Test1~Test4). 사용: python -I -X utf8 guard_test.py <시나리오> [...]
# 서버는 regress.sh의 guard 묶음이 기본 추방 설정(MoveKick=true)으로 띄운다. 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유".
#   stall      정상 속도로 걷다가 1초·2초 막혔다 몰려 와도 보정 0번(핑이 먼저 도착해도), 5초 막히면 보정됨
#   stall_mix  2초 막힌 동안 조준 켜기 → 느리게 걷기 → 시전 → 이동 잠금 → 다시 걷기가 섞여도 보정 0번
#   late       첫 이동부터 1.5초 늦은 접속, 지연이 갑자기 사라지고 다시 생기는 접속에서 보정 0번
#   fastclock  클라이언트 시계를 1.2배·3배로 돌려 그만큼 빨리 움직여도 허용 속도의 거리를 넘지 못함
#   wall       얇은 벽을 한 번·두 번·네 번에 나눠 건너려 해도 거부되고 벽 앞에 남음
#   kick_speed 거래 중에 과속을 반복 → SC_KICK(비정상 이동) 뒤 끊김, 추방 기록, 상대의 거래 취소, 얻은 경험치 저장, 곧바로 다시 로그인됨
#   kick_wall  벽으로 계속 밀고 들어감 → 추방
#   kick_nan   숫자가 아닌 위치를 보냄 → 추방
#   flood      한 연결이 패킷을 쏟아 부으면 끊기고(로그인 전에도) 기록이 남음, 같은 방 사람의 핑은 계속 돌아옴
#   backlog    60초 막혔던 양(초당 50개 × 60초)이 한꺼번에 와도 끊기지 않음
#   ban        Tools/Account/ban_account.ps1로 정지 → 맞는 비밀번호만 BANNED, 틀리면 WRONG_PASSWORD, 해제·기간 만료 뒤 SUCCESS
import ctypes, math, os, subprocess, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib")); sys.path.insert(0, HERE)
import movekit as mk
import move_test as mt
from move_test import check

rs = mk.rs
CS_SKILL_AIM, SC_PLAYER_ATTACK = 1011, 2008
KICK_ABNORMAL_MOVE = 2
LOG_MOVE, LOG_FLOOD = 1, 2   # Player_Kick_Log.Reason
LOGIN_SUCCESS, LOGIN_WRONG_PASSWORD, LOGIN_BANNED = 1, 3, 9
BASE = float(mt.table_row("PlayerStatTable", "1001")["MoveSpeed"])
RULE = mt.table_row("MovementTable", "1001")
BAN_TOOL = os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "Tools", "Account", "ban_account.ps1"))


class HoldSocket:
    """느린 네트워크 흉내. hold가 켜진 동안 보낸 것은 모았다가 release 때 한꺼번에, delay_s가 있으면 그만큼 늦게(순서는 그대로) 보낸다."""

    def __init__(self, sock):
        self._sock, self.hold, self._held = sock, False, b""
        self.delay_s, self._late = 0.0, []   # _late = [(보낼 시각, 내용)]

    def sendall(self, data):
        if self.hold:
            self._held += data
        elif self.delay_s > 0 or self._late:
            self._late.append((time.perf_counter() + self.delay_s, data))
            self.deliver()
        else:
            self._sock.sendall(data)

    def release(self, first=b""):
        self.hold = False
        self._sock.sendall(first + self._held)
        self._held = b""

    def deliver(self):
        """보낼 때가 된 것을 보낸다. 지연이 줄면 앞에 밀린 것도 함께 도착한다(TCP는 순서를 지킨다)."""
        now = time.perf_counter()
        ready = max((i + 1 for i, (due, _) in enumerate(self._late) if due <= now), default=0)
        if ready:
            self._sock.sendall(b"".join(data for _, data in self._late[:ready]))
            del self._late[:ready]

    def __getattr__(self, name):
        return getattr(self._sock, name)


def enter_on_road(account="Test1", need=2500.0):
    """포털까지 곧은 길이 need보다 긴 시작 지점(들어올 때마다 다음 곳)이 나올 때까지 들어온다. 반환 = (클라이언트, 길의 두 끝)"""
    for _ in range(len(mt.STARTS)):
        c = mk.Client(account)
        c.sock = HoldSocket(c.sock)
        c.enter()
        gate = c.portals[c.nearest_portal()[0]][:2]
        road = math.hypot(gate[0] - c.x, gate[1] - c.y)
        if road > need + 1000:
            f = need / road
            return c, ((c.x, c.y), (c.x + (gate[0] - c.x) * f, c.y + (gate[1] - c.y) * f))
        c.close()
        time.sleep(1.0)
    raise AssertionError("곧은 길이 긴 시작 지점이 없음")


class Walker:
    """길의 두 끝 사이를 오가며 실제로 흐른 시간만큼 걷는다."""

    def __init__(self, c, ends):
        self.c, self.ends, self.goal, self.last = c, ends, 1, time.perf_counter()

    def step(self, speed, wait_s=0.1, at_ms=None):
        c = self.c
        end = time.perf_counter() + wait_s
        while time.perf_counter() < end:
            c.pump(min(0.02, max(0.001, end - time.perf_counter())))
            c.sock.deliver()
        now = time.perf_counter()
        left, self.last = speed * (now - self.last), now
        dx, dy = self.ends[self.goal][0] - c.x, self.ends[self.goal][1] - c.y
        d = math.hypot(dx, dy)
        if d < left + 1:
            self.goal = 1 - self.goal
            dx, dy = self.ends[self.goal][0] - c.x, self.ends[self.goal][1] - c.y
            d = math.hypot(dx, dy)
        c.x += dx / d * left
        c.y += dy / d * left
        c.send_move(c.x, c.y, c.z, dx / d * speed, dy / d * speed, at_ms=at_ms)

    def walk(self, seconds, speed=BASE, wait_s=0.1):
        end = time.perf_counter() + seconds
        while time.perf_counter() < end:
            self.step(speed, wait_s)

    def rest(self, seconds):
        self.c.pump(seconds)
        self.last = time.perf_counter()


def t_stall():
    c, ends = enter_on_road()
    try:
        w = Walker(c, ends)
        w.walk(1.0)
        for stall_s, ping_first in ((1.0, False), (2.0, False), (2.0, True)):
            corr0 = c.corrections
            c.sock.hold = True
            w.walk(stall_s)
            c.sock.release(rs.ping() if ping_first else b"")
            w.walk(1.0)
            check("nocorr", c.corrections == corr0, f"{stall_s:.0f}초 막힘(핑 먼저 {ping_first})에 보정 {c.corrections - corr0}번(0이어야 함)")
        corr0 = c.corrections
        c.sock.hold = True
        w.walk(5.0)
        c.sock.release()
        c.pump(0.5)
        check("cut", c.corrections > corr0, "5초 막힘에 보정이 없음(2초까지만 인정해야 함)")
        w.rest(0.5)
        corr0 = c.corrections
        w.walk(1.5)
        check("resume", c.corrections == corr0 and not c.closed, f"5초 막힘 뒤 다시 걷는데 보정 {c.corrections - corr0}번, 끊김 {c.closed}")
    finally:
        c.close()


def t_stall_mix():
    # Test1은 활(6102)을 들고 있다: 슬롯 1(3002) = 조준하면 느려지고, 시전하면 이동이 잠긴다
    skill = mt.table_row("SkillTable", "3002")
    slow, lock_s = float(skill["AimMoveSpeedMul"]), int(skill["MoveLockMs"]) / 1000
    c, ends = enter_on_road()
    try:
        w = Walker(c, ends)
        w.walk(1.0)
        c.log.clear()
        c.sock.hold = True
        w.walk(0.4)
        c.send(CS_SKILL_AIM, rs.f_int(1, 1) + rs.f_int(2, 1) + rs.f_int(3, 1) + rs.f_int(4, rs.client_ms()))
        w.walk(0.6, BASE * slow)
        c.attack(0, c.x + 300, c.y, slot=1)
        w.rest(lock_s)
        w.walk(0.5)
        c.sock.release(rs.ping())
        w.walk(1.5)
        check("cast", any(pid == SC_PLAYER_ATTACK for _, pid in c.log), "시전이 받아들여지지 않아 이동 잠금을 시험하지 못함")
        check("nocorr", c.corrections == 0, f"보정 {c.corrections}번(0이어야 함)")
    finally:
        c.close()


def t_late():
    c, ends = enter_on_road()
    try:
        w = Walker(c, ends)
        for late_ms in (1500, 0, 1000, 200, 1500):
            c.sock.delay_s = late_ms / 1000
            w.walk(2.5)
            check("nocorr", c.corrections == 0, f"지연 {late_ms}ms로 바뀐 뒤 보정 {c.corrections}번(0이어야 함)")
    finally:
        c.close()


def t_fastclock():
    limit = BASE * float(RULE["ServerSpeedTolerance"])
    spare = limit * (float(RULE["ServerMoveBudgetMs"]) + float(RULE["ServerMaxEarlyMs"])) / 1000 + BASE * float(RULE["ServerMoveSlackMs"]) / 1000
    for rate in (1.2, 3.0):
        c, ends = enter_on_road()
        try:
            w = Walker(c, ends)
            w.rest(1.2)   # 예산을 가득 채운다(가장 유리한 조건)
            t0, ms0 = time.perf_counter(), rs.client_ms()
            accepted, seconds = 0.0, 8.0
            while time.perf_counter() - t0 < seconds and c.kick_reason is None and not c.closed:   # 추방 뒤의 이동은 보정 없이 버려지므로 세지 않는다
                x, y, corr = c.x, c.y, c.corrections
                w.step(limit * rate, 0.05, at_ms=ms0 + int((rs.client_ms() - ms0) * rate))
                moved = math.hypot(c.x - x, c.y - y)
                c.pump(0.02)
                if c.corrections == corr and c.kick_reason is None:
                    accepted += moved
            took = time.perf_counter() - t0
            most = spare + limit * took
            print(f"  시계 {rate}배: {took:.2f}초에 {accepted:.0f}cm (상한 {most:.0f}cm), 보정 {c.corrections}번, 추방 {c.kick_reason}")
            check("bounded", accepted <= most, f"시계 {rate}배로 {accepted:.0f}cm를 감(상한 {most:.0f}cm)")
            check("sent", c.corrections > 0, "보정이 없음(시계 조작이 만들어지지 않았거나 서버가 거르지 못함)")
        finally:
            c.close()
        time.sleep(1.0)


# 마을 동쪽 건물의 얇은 벽(내비 질의로 찾음): 벽 앞 (-11000, 3400), 벽 뒤 (-10850, 3400). 시작 지점마다 벽 앞까지의 꺾임점
WALL_FRONT, WALL_BACK = (-11000.0, 3400.0), (-10850.0, 3400.0)
WALL_ROUTES = [[], [(-11000, 880)], [(-12260, 4060), (-12080, 3960)], [(-14700, -1200), (-12500, 0), (-11000, 880)]]


def enter_at_wall(account="Test1"):
    c = mk.Client(account).enter()
    idx = min(range(4), key=lambda k: math.hypot(c.x - mt.STARTS[k][0], c.y - mt.STARTS[k][1]))
    for x, y in WALL_ROUTES[idx] + [WALL_FRONT]:
        c.walk_to(x, y, stop_cm=5)
    check("arrive", math.hypot(c.x - WALL_FRONT[0], c.y - WALL_FRONT[1]) < 60, f"벽 앞까지 걷지 못함 ({c.x:.0f},{c.y:.0f})")
    c.pump(0.5)
    return c


def t_wall():
    c = enter_at_wall()
    try:
        for parts in (1, 2, 4):
            c.x, c.y = WALL_FRONT
            c.send_move(c.x, c.y, c.z)
            c.pump(1.0)
            corr0 = c.corrections
            for i in range(1, parts + 1):
                c.x = WALL_FRONT[0] + (WALL_BACK[0] - WALL_FRONT[0]) * i / parts
                c.send_move(c.x, c.y, c.z)
                c.pump(0.3)
            check("blocked", c.corrections > corr0, f"{parts}번에 나눠 벽을 지남")
            check("side", c.x < WALL_BACK[0] - 50, f"{parts}번에 나눈 뒤 서버 위치 x {c.x:.0f}(벽 앞 {WALL_FRONT[0]:.0f})")
    finally:
        c.close()


def kick_rows(account, reason):
    return int(mk.db_scalar(f"SELECT COUNT(*) FROM Player_Kick_Log K JOIN User_Account A ON A.AccountId = K.AccountId WHERE A.LoginId = '{account}' AND K.Reason = {reason}"))


def expect_kick(c, account, rows0, act, limit_s):
    """act()를 되풀이하다 추방되면 걸린 시간을 돌려준다."""
    t0 = time.time()
    while not c.closed and time.time() - t0 < limit_s:
        try:
            act()
        except OSError:   # 서버가 끊은 뒤의 보내기
            c.pump(0.5)
            c.closed = True
    took = time.time() - t0
    check("kicked", c.closed, f"{limit_s:.0f}초 동안 추방되지 않음(보정 {c.corrections}번)")
    check("reason", c.kick_reason == KICK_ABNORMAL_MOVE, f"SC_KICK 사유 {c.kick_reason}(2여야 함 — 알림이 끊기 전에 닿아야 한다)")
    time.sleep(0.5)
    check("log", kick_rows(account, LOG_MOVE) == rows0 + 1, "Player_Kick_Log에 기록이 없거나 여러 줄임")
    print(f"  {took:.1f}초 만에 추방, 보정 {c.corrections}번")
    return took


def speeder(c, speed=1400.0, step_s=0.055):
    """지금 자리에서 좌우로 speed로 움직이는 과속 패킷 하나"""
    state = {"dir": 1, "x0": c.x}

    def act():
        if abs(c.x - state["x0"]) > 400:
            state["dir"] = -1 if c.x > state["x0"] else 1
        c.x += state["dir"] * speed * step_s
        c.send_move(c.x, c.y, c.z, state["dir"] * BASE, 0.0)
        c.pump(step_s)
    return act


def t_kick_speed():
    # 5레벨 Test2가 경험치를 얻고 Test1과 거래하는 중에 추방된다
    a, b = mk.Client("Test1").enter(), mk.Client("Test2").enter()
    try:
        exp0 = b.exp
        mt.to_portal_101(a); b.pump(0.1); mt.to_portal_101(b)
        a.pump(0.3)
        b.give_exp(100)
        b.pump(0.5)
        a.send(mk.CS_TRADE_REQUEST, rs.f_int(1, b.id))
        b.pump_until(lambda: b.trade_requests, 5.0, "SC_TRADE_REQUEST")
        b.send(mk.CS_TRADE_RESPOND, rs.f_int(1, 1))
        b.pump(0.6); a.pump(0.3)
        expect_kick(b, "Test2", kick_rows("Test2", LOG_MOVE), speeder(b), 20.0)
        a.pump(1.0)
        check("trade", len(a.trade_ends) == 1, f"상대의 거래 종료 {a.trade_ends}")
        check("unseen", b.id not in a.objects, "추방된 사람이 아직 보임")
        again, took = mt.relogin_time("Test2")
        again.close()
        check("relogin", took < 8.0, f"다시 로그인에 {took:.1f}초(퇴장 정리가 빠짐)")
        check("exp", again.exp == exp0 + 100, f"경험치 {exp0} + 100 → 다시 로그인하니 {again.exp}")
    finally:
        a.close(); b.close()


def t_kick_wall():
    c = enter_at_wall()
    try:
        def act():
            c.send_move(WALL_BACK[0], WALL_BACK[1], c.z)
            c.pump(0.05)
        expect_kick(c, "Test1", kick_rows("Test1", LOG_MOVE), act, 40.0)
    finally:
        c.close()


def t_kick_nan():
    c = mk.Client("Test1").enter()
    try:
        def act():
            c.send_move(float("nan"), c.y, c.z)
            c.pump(0.2)
        expect_kick(c, "Test1", kick_rows("Test1", LOG_MOVE), act, 5.0)
    finally:
        c.close()


class PingMeter:
    """같은 방 사람의 핑 왕복(ms)"""

    def __init__(self, c):
        self.c = c

    def worst(self, seconds):
        worst, end = 0.0, time.perf_counter() + seconds
        while time.perf_counter() < end:
            n = sum(1 for _, pid in self.c.log if pid == mk.SC_PONG)
            t0 = time.perf_counter()
            self.c.sock.sendall(rs.ping())
            while sum(1 for _, pid in self.c.log if pid == mk.SC_PONG) == n:
                check("pong", time.perf_counter() - t0 < 3.0 and not self.c.closed, "같은 방 사람의 핑이 돌아오지 않음")
                self.c.pump(0.002)
            worst = max(worst, (time.perf_counter() - t0) * 1000)
            self.c.pump(0.02)
        return worst


def pour(sock, data, limit_s=10.0):
    """서버가 끊을 때까지 같은 묶음을 쏟아 붓는다. 끊기면 보낸 묶음 수, 안 끊기거나 받지 않고 멈춰 있으면 None"""
    end, sent = time.time() + limit_s, 0
    sock.settimeout(2.0)
    while time.time() < end:
        try:
            sock.sendall(data)
            sent += 1
        except TimeoutError:
            return None
        except OSError:
            return sent
    return None


def t_flood():
    watcher = mk.Client("Test2").enter()
    c = mk.Client("Test1").enter()
    try:
        meter = PingMeter(watcher)
        before = meter.worst(1.0)
        rows0 = kick_rows("Test1", LOG_FLOOD)
        pos = mk.f_float(1, c.x) + mk.f_float(2, c.y) + mk.f_float(3, c.z)
        move = rs.packet(mk.CS_MOVE, mk.f_msg(1, pos) + rs.f_int(3, c.seq) + rs.f_int(4, rs.client_ms()))
        result = {}
        flood = threading.Thread(target=lambda: result.update(sent=pour(c.sock, move * 100)))
        flood.start()
        after = meter.worst(1.5)   # 쏟아 붓는 동안과 끊긴 직후를 함께 잰다
        flood.join()
        sent = result["sent"]
        check("closed", sent is not None, "10초 동안 쏟아 부어도 끊기지 않음")
        time.sleep(0.5)
        check("log", kick_rows("Test1", LOG_FLOOD) == rows0 + 1, "대량 전송 기록이 없거나 여러 줄임")
        print(f"  로그인한 연결: {sent * 100}개쯤에서 끊김, 같은 방 핑 최악 {before:.1f}ms → {after:.1f}ms")
        s = rs.connect()
        sent = pour(s, rs.ping() * 100)
        s.close()
        check("closed_lobby", sent is not None, "로그인 전 연결이 끊기지 않음")
        again, took = mt.relogin_time("Test1")
        again.close()
        check("relogin", took < 8.0, f"다시 로그인에 {took:.1f}초")
    finally:
        c.close(); watcher.close()


def t_backlog():
    c = mk.Client("Test1").enter()
    try:
        now = rs.client_ms()
        pos = mk.f_float(1, c.x) + mk.f_float(2, c.y) + mk.f_float(3, c.z)
        burst = b"".join(rs.packet(mk.CS_MOVE, mk.f_msg(1, pos) + rs.f_int(3, c.seq) + rs.f_int(4, now - 60000 + i * 20)) for i in range(3000))
        c.sock.sendall(burst)
        c.pump(1.0)
        worst = PingMeter(c).worst(0.5)
        check("alive", not c.closed and c.kick_reason is None, "정상으로 쌓일 수 있는 양에 끊김")
        print(f"  3000개를 한꺼번에 보낸 뒤에도 연결 유지, 핑 최악 {worst:.1f}ms")
    finally:
        c.close()


def login_result(account, pw):
    s = rs.connect()
    try:
        s.sendall(rs.login(account, pw, dummy=False))
        body = rs.Reader(s).wait_for(mk.SC_LOGIN, 10.0)
        return None if body is None else mk.first(mk.decode(body), 2)
    finally:
        s.close()
        time.sleep(0.7)   # 성공한 접속의 정리를 기다린다


def ban_tool(*args):
    env = dict(os.environ, JH_DB_CONNECTION="Driver={ODBC Driver 17 for SQL Server};Server=.\\SQLEXPRESS;Database=" + mk.DB_NAME + ";Trusted_Connection=Yes;")
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", BAN_TOOL, *args], capture_output=True, env=env, timeout=60)
    out = r.stdout.decode("utf-8", "replace") + r.stderr.decode("utf-8", "replace")
    check("tool", r.returncode == 0, f"ban_account.ps1 {args[0]} 실패: {out.strip()[:300]}")
    return out


def t_ban():
    def expect(what, pw, want):
        got = login_result("Test3", pw)
        check(what, got == want, f"{what}: 로그인 결과 {got}(기대 {want})")
    expect("before", "1234", LOGIN_SUCCESS)   # 원래 정지된 계정이면 여기서 멈춘다(아래 finally가 남의 정지를 풀지 않게)
    try:
        ban_tool("ban", "-LoginId", "Test3", "-Days", "1", "-Reason", "시험 '정지'")
        expect("banned", "1234", LOGIN_BANNED)
        expect("banned_again", "1234", LOGIN_BANNED)          # 앞 시도가 잠긴 채 남으면 BUSY가 온다
        expect("banned_wrong_pw", "9999", LOGIN_WRONG_PASSWORD)
        ban_tool("show", "-LoginId", "Test3")
        ban_tool("unban", "-LoginId", "Test3")
        expect("unbanned", "1234", LOGIN_SUCCESS)
        until = mk.db_scalar("SELECT CONVERT(char(19), DATEADD(second, 6, sysdatetime()), 120)")
        ban_tool("ban", "-LoginId", "Test3", "-Until", until, "-Reason", "expire")
        expect("short_ban", "1234", LOGIN_BANNED)
        time.sleep(7.0)
        expect("expired", "1234", LOGIN_SUCCESS)
        ban_tool("kicks")
    finally:
        ban_tool("unban", "-LoginId", "Test3")


CASES = {
    "stall": t_stall, "stall_mix": t_stall_mix, "late": t_late, "fastclock": t_fastclock, "wall": t_wall,
    "kick_speed": t_kick_speed, "kick_wall": t_kick_wall, "kick_nan": t_kick_nan, "flood": t_flood, "backlog": t_backlog, "ban": t_ban,
}

if __name__ == "__main__":
    failed = 0
    ctypes.WinDLL("winmm").timeBeginPeriod(1)   # 기본 단위(약 15ms)로는 50ms 간격이 흔들린다
    for name in sys.argv[1:]:
        totals = mk.db_totals()
        try:
            CASES[name]()
            time.sleep(2.0)   # 마지막 저장이 끝나기를 기다린다
            check("totals", mk.db_totals() == totals, f"DB 아이템·골드 합계가 다름: {totals} -> {mk.db_totals()}")
            print(f"PASS {name}")
        except Exception as e:
            failed += 1
            print(f"FAIL {name}: {type(e).__name__}: {e}")
        time.sleep(1.0)
    ctypes.WinDLL("winmm").timeEndPeriod(1)
    sys.exit(1 if failed else 0)
