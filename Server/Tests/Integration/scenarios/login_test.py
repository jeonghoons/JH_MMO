# SV1 로그인 보안 회귀(원시 소켓, D-372). 사용: python -I -X utf8 login_test.py [<포트>] <시나리오> [...]
# 서버는 regress.sh의 login 묶음이 띄운다(AllowDummyLogin=true). 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유".
# 일반 로그인은 dummy=False로 보내고 SC_LOGIN.result를 그대로 판정한다(계정 상태별로 기대값 고정 — "INVALID가 아님"으로 판정하지 않음).
#   bounds   입력 규칙(AccountTable 4~16 / 4~20): 범위 밖·허용 밖 문자·빈 값·200자 → INVALID_INPUT, 경계 안의 없는 ID → NO_ACCOUNT,
#            Test3 + 20자 틀린 비밀번호 → WRONG_PASSWORD, Test3 + 1234 → SUCCESS, 대소문자만 다른 test3 → SUCCESS(DB 정렬이 대소문자 무시)
#   lock     Test4: 틀림 4회(응답 받음) + 5번째는 보내자마자 FIN으로 끊음(서버가 받은 요청은 응답 못 보내도 센다) → 맞는 비밀번호도 LOCKED(대소문자 바꾼 TEST4도),
#            잠금 시간(30초) 뒤 → SUCCESS
#   busy     Test2 두 연결에서 동시에 로그인 → 하나 SUCCESS, 하나 BUSY(같은 계정의 비밀번호 확인은 한 번에 1건)
#   dummy    더미 로그인 두 연결 동시 → 둘 다 SUCCESS(공용 계정은 진행 중 1건·잠금 표를 건너뜀)
#   dup      Test1 중복 접속: A 로그인 SUCCESS → B 로그인 → A는 SC_KICK 받고 끊김, B는 A의 저장이 끝난 뒤 SC_LOGIN을 정확히 한 번(SUCCESS) 받음
#            (대기자 재조회가 실제로 돌고 응답이 두 번 가지 않는지 — SV1 사후 검토 r11)
#   signup   고정 계정 SignupProbe(regress.sh가 실행 전에 지움 + JH_SIGNUP_FRESH=1): 가입(처음이면 true, 이미 있으면 false) → 새 연결 로그인 SUCCESS →
#            다른 미로그인 연결의 중복 가입 false → 다시 로그인 SUCCESS. 범위 밖 ID 가입 → false
import os, socket, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
import rawsock as rs

CS_SIGNUP, SC_SIGNUP = 1001, 2001
R = {0: "NONE", 1: "SUCCESS", 2: "NO_ACCOUNT", 3: "WRONG_PASSWORD", 4: "ALREADY_LOGGED_IN", 5: "SERVER_ERROR", 6: "BUSY", 7: "LOCKED", 8: "INVALID_INPUT"}
PORT = 8888
LOCK_SEC = 30
PROBE = ("SignupProbe", "probe1234")


def fields(body):
    """protobuf 본문 → {필드 번호: 값}(varint는 정수, 길이 있는 것은 bytes). 같은 번호는 마지막 값."""
    out, i = {}, 0
    def varint():
        nonlocal i
        n = shift = 0
        while True:
            b = body[i]; i += 1
            n |= (b & 0x7F) << shift; shift += 7
            if not b & 0x80:
                return n
    while i < len(body):
        key = varint(); num, wt = key >> 3, key & 7
        if wt == 0:
            out[num] = varint()
        elif wt == 2:
            n = varint(); out[num] = body[i:i + n]; i += n
        else:
            raise ValueError(f"wire type {wt}")
    return out


def connect():
    s = rs.connect(port=PORT)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return s


def login_packet(account, pw):
    return rs.login(account, pw, dummy=False)


def recv_login(sock, timeout=10.0):
    body = rs.Reader(sock).wait_for(rs.SC_LOGIN, timeout)
    if body is None:
        return "CLOSED"
    return R.get(fields(body).get(2, 0), "?")


def login_once(account, pw):
    s = connect()
    try:
        s.sendall(login_packet(account, pw))
        return recv_login(s)
    finally:
        s.close()


def signup_once(account, pw, sock=None, taken=False):
    """가입 결과(result). taken=True면 (result, id_taken)을 돌려준다."""
    s = sock or connect()
    try:
        s.sendall(rs.packet(CS_SIGNUP, rs.f_str(1, account) + rs.f_str(2, pw) + rs.f_int(3, 1)))
        body = rs.Reader(s).wait_for(SC_SIGNUP, 10.0)
        if body is None:
            return None
        got = fields(body)
        return (bool(got.get(1, 0)), bool(got.get(2, 0))) if taken else bool(got.get(1, 0))
    finally:
        if sock is None:
            s.close()


def expect(name, got, want, fails):
    if got != want:
        fails.append(f"{name}: {got} (기대 {want})")


def t_bounds():
    f = []
    for name, acc, pw in [
        ("id3", "abc", "1234"), ("id17", "Test_67890abcdefg", "1234"), ("id_space", "ab cd", "1234"), ("id_dash", "ab-cd", "1234"),
        ("id_korean", "아이디이", "1234"), ("id_quote", "Test1'--", "1234"), ("id_empty", "", "1234"), ("id_200", "a" * 200, "1234"),
        ("pw3", "Test3", "123"), ("pw21", "Test3", "1" * 21), ("pw_empty", "Test3", ""), ("pw_tab", "Test3", "12\t34"), ("pw_korean", "Test3", "비밀번호"),
        ("pw_200", "Test3", "x" * 200),
    ]:
        expect(name, login_once(acc, pw), "INVALID_INPUT", f)
    expect("id4_unreg", login_once("zq_4", "1234"), "NO_ACCOUNT", f)
    expect("id16_unreg", login_once("zq_unreg_1234567", "1234"), "NO_ACCOUNT", f)
    expect("pw20_wrong", login_once("Test3", "1" * 20), "WRONG_PASSWORD", f)
    expect("pw4_ok", login_once("Test3", "1234"), "SUCCESS", f)
    time.sleep(1.0)   # 앞 접속의 정리(중복 접속 대기)가 끝난 뒤
    expect("case_ok", login_once("test3", "1234"), "SUCCESS", f)
    return f


def t_lock():
    f = []
    for i in range(4):
        expect(f"wrong{i + 1}", login_once("Test4", "wrong"), "WRONG_PASSWORD", f)
    # 5번째: 보내자마자 끊는다(FIN — 보낸 데이터가 먼저 도착. RST는 서버가 받기 전에 버려질 수 있어 쓰지 않음) — 응답을 받지 못한 시도도 세어야 한다
    s = connect(); s.sendall(login_packet("Test4", "wrong")); s.shutdown(socket.SHUT_WR); s.close()
    time.sleep(1.0)
    started = time.time()
    expect("locked_right_pw", login_once("Test4", "1234"), "LOCKED", f)
    expect("locked_upper", login_once("TEST4", "1234"), "LOCKED", f)
    expect("locked_wrong", login_once("Test4", "wrong"), "LOCKED", f)
    time.sleep(max(0.0, LOCK_SEC + 1.0 - (time.time() - started)))
    expect("unlocked", login_once("Test4", "1234"), "SUCCESS", f)
    return f


def t_busy():
    f = []
    a, b = connect(), connect()
    try:
        a.sendall(login_packet("Test2", "1234"))
        b.sendall(login_packet("Test2", "1234"))
        got = sorted([recv_login(a), recv_login(b)])
        expect("pair", got, ["BUSY", "SUCCESS"], f)
    finally:
        a.close(); b.close()
    return f


def t_dummy():
    f = []
    a, b = connect(), connect()
    try:
        a.sendall(rs.login("bot_raw", "1234", dummy=True))
        b.sendall(rs.login("bot_raw", "1234", dummy=True))
        expect("pair", [recv_login(a), recv_login(b)], ["SUCCESS", "SUCCESS"], f)
    finally:
        a.close(); b.close()
    return f


def t_dup():
    f = []
    a, b = connect(), connect()
    try:
        a.sendall(login_packet("Test1", "1234"))
        expect("first", recv_login(a), "SUCCESS", f)
        time.sleep(0.5)
        b.sendall(login_packet("Test1", "1234"))
        b_deadline = time.time() + 15.0   # B의 첫 응답 기한은 요청을 보낸 때부터
        # A: SC_KICK을 받고, 그 뒤 서버가 연결을 끊어야 한다(10초 안)
        ra, kicked, closed_after_kick = rs.Reader(a), False, False
        end = time.time() + 10.0
        while time.time() < end:
            try:
                got = ra.read_packet(end - time.time())
            except TimeoutError:
                break
            if got is None:
                closed_after_kick = kicked
                break
            if got[0] == rs.SC_KICK:
                kicked = True
        expect("old_kicked", kicked, True, f)
        expect("old_closed", closed_after_kick, True, f)
        # B: 첫 SC_LOGIN(15초 안)이 SUCCESS여야 하고, 그 뒤 3초 동안 연결이 유지되며 SC_LOGIN이 더 오지 않아야 한다
        rb, results, first_at, closed = rs.Reader(b), [], None, False
        end = b_deadline
        while time.time() < end:
            try:
                got = rb.read_packet(end - time.time())
            except TimeoutError:
                break
            if got is None:
                closed = True
                break
            if got[0] == rs.SC_LOGIN:
                results.append(R.get(fields(got[1]).get(2, 0), "?"))
                if first_at is None:
                    first_at = time.time()
                    end = first_at + 3.0
        expect("waiter_once", results, ["SUCCESS"], f)
        expect("waiter_alive_3s", closed, False, f)
    finally:
        a.close(); b.close()
    return f


def t_signup():
    f = []
    # 가입 전 상태로 첫 가입의 기대값을 정한다(없으면 True, 있으면 중복 False). 응답이 없으면(None) 실패.
    # JH_SIGNUP_FRESH=1이면 실행기가 SignupProbe를 지운 뒤라 반드시 새로 만들어져야 한다 — 가입이 늘 거부되는 결함을 매번 잡는다.
    before = login_once(*PROBE)
    if os.environ.get("JH_SIGNUP_FRESH") == "1":
        expect("fresh_before", before, "NO_ACCOUNT", f)
    if before not in ("NO_ACCOUNT", "SUCCESS"):
        f.append(f"before: {before}")
    time.sleep(1.0)
    first = signup_once(*PROBE)
    expect("first_signup", first, before == "NO_ACCOUNT", f)
    print(f"  signup {PROBE[0]}: 가입 전 {before}, 첫 가입 {first}")
    expect("login_after_signup", login_once(*PROBE), "SUCCESS", f)
    time.sleep(1.0)
    expect("dup_signup", signup_once(*PROBE, taken=True), (False, True), f)
    expect("login_again", login_once(*PROBE), "SUCCESS", f)
    expect("signup_bad_id", signup_once("ab", "1234", taken=True), (False, False), f)
    expect("signup_bad_pw", signup_once("SignupProbe2", "12"), False, f)
    expect("bad_not_created", login_once("SignupProbe2", "1234"), "NO_ACCOUNT", f)
    return f


TESTS = {"bounds": t_bounds, "lock": t_lock, "busy": t_busy, "dummy": t_dummy, "dup": t_dup, "signup": t_signup}

if __name__ == "__main__":
    args = sys.argv[1:]
    if args and args[0].isdigit():
        PORT = int(args.pop(0))
    for name in args or list(TESTS):
        try:
            fails = TESTS[name]()
        except Exception as e:   # 시험 도구 오류도 실패로
            fails = [f"예외 {type(e).__name__}: {e}"]
        print(f"PASS {name}" if not fails else f"FAIL {name}: " + "; ".join(fails), flush=True)
