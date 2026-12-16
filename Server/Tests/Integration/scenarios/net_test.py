# SV10 조각 수신 시험(원시 소켓, 더미 로그인 — 시험 계정 Test1~4를 쓰지 않는다). 사용: python -I -X utf8 net_test.py <시나리오> [...]
# 서버는 regress.sh의 net 묶음이 띄운다(포트 8888, AllowDummyLogin=true). 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유".
# TCP는 패킷 경계를 지켜 주지 않으므로 패킷이 어디서 잘려 오든 서버는 같은 결과를 내야 한다. 시나리오마다 서버 수신 버퍼(RecvBuffer)에
# 다른 상태를 만든 뒤 ① 응답이 보낸 순서·내용 그대로 오는지(빠짐·중복·다른 값 없음) ② 그 뒤에도 연결이 살아 있는지 본다.
# 응답 확인은 CS_PING → SC_PONG(보낸 값을 그대로 돌려줌)으로 한다 — 핑마다 값과 길이가 달라 버퍼가 섞이면 값이 달라진다.
#   byte_login    로그인 패킷을 1바이트씩 20ms 간격으로            버퍼: 읽기 위치 0에서 미완성 패킷이 1바이트씩 자람(옮길 것 없음)
#   header_first  로그인·입장·핑을 헤더 4바이트 → 지연 → 나머지로   버퍼: 읽기 위치 0, 남은 데이터가 정확히 헤더 하나
#   one_and_half  핑 1.5개 → 지연 → 나머지 0.5개 + 다음 핑          버퍼: 패킷 하나를 처리한 뒤(읽기 위치 > 0) 다음 패킷의 앞 절반이 남은 채 정리
#   split_header  핑 + 다음 핑의 헤더 2바이트(다음은 4바이트) → 지연 → 나머지   버퍼: 처리 뒤 남은 데이터가 헤더보다 짧음 / 정확히 헤더 하나
#   burst         핑 40개 묶음을 1~23바이트 조각으로 10ms 간격       버퍼: 여러 패킷을 처리하고 잘린 패킷이 남는 정리가 연달아 일어남(남는 길이 제각각)
import os, random, socket, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib")); sys.path.insert(0, HERE)   # -I 는 스크립트 폴더를 경로에 넣지 않는다 — 공용 모듈은 lib/, 시나리오끼리는 같은 폴더(Server/Tests/Integration, D-319·D-323)
import movekit as mk
rs = mk.rs

HEADER = 4
GAP_S = 0.3        # 조각 사이 지연 — 서버가 앞 조각을 따로 받아 처리하고 버퍼를 정리할 시간
ACCOUNT = "bot_raw"
_ping_count = 0


class Conn:
    """더미 계정 연결 하나. 보낼 바이트를 원하는 곳에서 잘라 보낸다."""

    def __init__(self):
        self.sock = rs.connect()
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)   # 작은 조각이 모이지 않고 바로 나가게(Nagle 끔)
        self.reader = rs.Reader(self.sock)
        self.id = 0

    def send_parts(self, parts, gap=GAP_S):
        """parts를 차례로 보낸다. 조각 사이에 gap초를 쉰다."""
        for i, part in enumerate(parts):
            if i:
                time.sleep(gap)
            self.sock.sendall(part)

    def wait_login(self):
        body = self.reader.wait_for(rs.SC_LOGIN, 40.0)
        if body is None:
            raise RuntimeError("SC_LOGIN 전에 끊김")
        self.id = mk.first(mk.decode(mk.first(mk.decode(body), 1, b"")), 1)
        if not self.id:
            raise RuntimeError("로그인 실패(SC_LOGIN에 캐릭터 정보 없음)")

    def wait_entered(self):
        """내 SC_ADD_OBJECT(방에 들어감)를 기다린다 — 그 전의 핑은 서버가 버린다."""
        end = time.time() + 10.0
        while True:
            body = self.reader.wait_for(mk.SC_ADD_OBJECT, max(0.01, end - time.time()))
            if body is None:
                raise RuntimeError("입장 전에 끊김")
            if mk.first(mk.decode(mk.first(mk.decode(body), 1, b"")), 1) == self.id:
                return

    def join(self):
        """잘라 보내지 않는 보통 로그인 + 입장."""
        self.sock.sendall(rs.login(ACCOUNT))
        self.wait_login()
        self.sock.sendall(rs.enter_room())
        self.wait_entered()
        return self

    def expect_pongs(self, values, timeout=8.0):
        """SC_PONG이 values 순서·값 그대로 오는지 본다. 다 받은 뒤 잠깐 더 읽어 덤(중복 처리)이 없는지도 본다."""
        got, end = [], time.time() + timeout
        try:
            while len(got) < len(values):
                body = self.reader.wait_for(rs.SC_PONG, max(0.01, end - time.time()))
                if body is None:
                    raise AssertionError(f"서버가 끊음 — 받은 퐁 {len(got)}/{len(values)}")
                got.append(mk.first(mk.decode(body), 1))
        except TimeoutError:
            raise AssertionError(f"시간 초과 — 받은 퐁 {len(got)}/{len(values)}: {got[:6]}") from None
        try:
            extra = self.reader.wait_for(rs.SC_PONG, 0.4)
            raise AssertionError("서버가 끊음(퐁을 다 받은 뒤)" if extra is None else f"퐁이 더 옴: {mk.first(mk.decode(extra), 1)}")
        except TimeoutError:
            pass
        if got != values:
            bad = next(i for i in range(len(values)) if got[i] != values[i])
            raise AssertionError(f"퐁 값이 다름: {bad}번째 보낸 값 {values[bad]}, 받은 값 {got[bad]}")

    def check_alive(self):
        """연결 유지 확인: 자르지 않은 핑 하나에 퐁이 온다."""
        value, pkt = ping()
        self.sock.sendall(pkt)
        self.expect_pongs([value])

    def close(self):
        try:
            rs.rst_close(self.sock)
        except OSError:
            pass


def ping():
    """(값, 패킷). 값은 매번 다르고 varint 길이가 2~7바이트로 바뀌어 패킷 길이도 달라진다."""
    global _ping_count
    _ping_count += 1
    value = (1 << (7 * (_ping_count % 6) + 10)) | _ping_count   # 아래 10비트 = 순번(핑은 1024개보다 적게 쓴다)
    return value, rs.packet(rs.CS_PING, rs.f_int(1, value))


def t_byte_login():
    c = Conn()
    try:
        c.send_parts([bytes([b]) for b in rs.login(ACCOUNT)], gap=0.02)
        c.wait_login()
        c.sock.sendall(rs.enter_room())
        c.wait_entered()
        c.check_alive()
    finally:
        c.close()


def t_header_first():
    c = Conn()
    try:
        pkt = rs.login(ACCOUNT)
        c.send_parts([pkt[:HEADER], pkt[HEADER:]])
        c.wait_login()
        pkt = rs.enter_room()
        c.send_parts([pkt[:HEADER], pkt[HEADER:]])
        c.wait_entered()
        value, pkt = ping()
        c.send_parts([pkt[:HEADER], pkt[HEADER:]])
        c.expect_pongs([value])
        c.check_alive()
    finally:
        c.close()


def t_one_and_half():
    c = Conn().join()
    try:
        (va, a), (vb, b), (vc, d) = ping(), ping(), ping()
        half = len(b) // 2
        c.send_parts([a + b[:half], b[half:] + d])
        c.expect_pongs([va, vb, vc])
        c.check_alive()
    finally:
        c.close()


def t_split_header():
    c = Conn().join()
    try:
        for cut in (2, HEADER):
            (va, a), (vb, b) = ping(), ping()
            c.send_parts([a + b[:cut], b[cut:]])
            c.expect_pongs([va, vb])
        c.check_alive()
    finally:
        c.close()


def t_burst():
    c = Conn().join()
    try:
        pings = [ping() for _ in range(40)]
        data = b"".join(pkt for _, pkt in pings)
        rng = random.Random(20261216)   # 고정 시드 — 실패가 같은 조각 경계에서 다시 나온다
        parts, i = [], 0
        while i < len(data):
            n = rng.randint(1, 23)
            parts.append(data[i:i + n])
            i += n
        c.send_parts(parts, gap=0.01)
        c.expect_pongs([value for value, _ in pings], timeout=15.0)
        c.check_alive()
    finally:
        c.close()


CASES = {
    "byte_login": t_byte_login, "header_first": t_header_first, "one_and_half": t_one_and_half,
    "split_header": t_split_header, "burst": t_burst,
}

if __name__ == "__main__":
    failed = 0
    for name in sys.argv[1:]:
        try:
            CASES[name]()
            print(f"PASS {name}")
        except Exception as e:
            failed += 1
            print(f"FAIL {name}: {type(e).__name__}: {e}")
        time.sleep(0.5)
    sys.exit(1 if failed else 0)
