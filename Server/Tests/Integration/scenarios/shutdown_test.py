# CC3 정상 종료 시험(원시 소켓, 계정 Test1~Test3, D-330). 사용: python -I -X utf8 shutdown_test.py <포트> <묶음>...
#   이 스크립트가 묶음마다 서버를 직접 띄우고(표준 입력 파이프) "quit" 한 줄로 끈 뒤 종료 코드·걸린 시간·로그·DB를 판정한다.
#   환경변수: JH_SERVER_EXE(서버 exe), JH_CONFIG_SRC(원본 ServerConfig.ini), JH_SERVER_CWD(작업 폴더), JH_RUN_DIR(결과 폴더) — regress.sh가 넣는다.
#   공통 설정: PlayerSaveIntervalSec=600(시험 동안 주기 저장이 없음 → DB에 남는 진행은 종료 때의 마지막 저장뿐), DevCommands·PortalNoRange·AllowDummyLogin=true.
#
#   progress  Test1 마을(DEV 경험치로 레벨업 + 아이템·골드 지급), Test2 던전 안(DEV 경험치), Test3 던전 로딩 대기 중(CS_ENTER_ROOM 안 보냄)에서 quit
#             → 셋 다 SC_KICK(사유 없음)을 받고 끊김, 새 접속 거부, 종료 코드 0·"종료 완료"·ERROR 0,
#               DB 레벨·경험치·HP = 클라이언트가 마지막으로 받은 값, 아이템 행·골드 = 클라이언트가 받은 인벤토리
#   inflight  (DbSaveDelayMs=3000) 아이템·골드 지급과 DEV 경험치를 보내고 결과가 오기 전에 quit
#             → 서버가 DB 작업을 기다렸다가 끝남(2.5초 이상), DB에 지급분과 경험치가 들어가 있음, ERROR 0
#   timeout   (ShutdownWaitSec=2, DbSaveDelayMs=6000) 지급 직후 quit → 2초 상한을 넘겨 ERROR "끝나지 않은 일이 남은 채" 한 줄,
#             그래도 종료 코드 0(DB 스레드는 남은 작업을 실행한 뒤 멈추므로 지급분은 DB에 들어감)
#   idle      접속 없이 quit → 1초 안에 종료 코드 0
# 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유". 묶음 끝에 "BUNDLE PASS|FAIL <묶음>".
import glob, math, os, re, socket, subprocess, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib")); sys.path.insert(0, HERE)
import movekit as mk
import dungeon_test as dt
import dg4_test  # noqa: F401  (dt의 던전 시작 지점을 지금 맵에 맞춘다)

PORT = int(sys.argv[1])
_orig_connect = mk.rs.connect
mk.rs.connect = lambda **kw: _orig_connect(port=PORT, **kw)

SERVER_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
EXE = os.environ.get("JH_SERVER_EXE") or os.path.join(SERVER_ROOT, "Binaries", "Debug", "GameServer.exe")
CONFIG_SRC = os.environ.get("JH_CONFIG_SRC") or os.path.join(SERVER_ROOT, "Data", "Config", "ServerConfig.ini")
SERVER_CWD = os.environ.get("JH_SERVER_CWD") or os.path.join(SERVER_ROOT, "Saved")
RUN_DIR = os.environ.get("JH_RUN_DIR") or os.path.join(SERVER_ROOT, "Saved", "shutdown_test")

SC_GAIN_EXP, SC_LEVEL_UP, SC_CHANGE_HP, SC_DAMAGE = 2039, 2040, 2028, 2009
KICK_REASON_NONE = 0
ITEM_GIVE = 1201        # 가죽 투구(겹치지 않음 — 지급 한 번 = 새 행 하나)
T0 = time.time()
RESULTS = []
CURRENT = None   # 지금 띄운 서버(실패로 남으면 묶음 끝에 끈다)


def log(msg):
    print(f"[{time.time() - T0:7.2f}] {msg}", flush=True)


def check(name, cond, why=""):
    RESULTS.append((name, bool(cond)))
    print(f"PASS {name}" if cond else f"FAIL {name}: {why}", flush=True)


dt.check = check   # 던전 도우미(to_field 등)의 판정도 같은 목록으로


def f_i64(field, v):
    return mk.rs.varint(field << 3) + mk.rs.varint(v & ((1 << 64) - 1))


class C(dt.Client):
    """던전 시험 클라이언트(SC_KICK·로딩) + 레벨·경험치·HP·인벤토리"""

    def __init__(self, account, **kw):
        self.lv, self.exp, self.hp = 0, 0, 0   # lv: dt.Client의 level은 맵 이름
        self.exp_msgs = []
        self.inv = {}          # item_db_id -> item_id
        self.kick_reasons = []
        super().__init__(account, **kw)

    def handle(self, pid, body):
        if pid == mk.SC_ADD_OBJECT:
            info = mk.decode(mk.first(mk.decode(body), 1, b""))
            if mk.first(info, 1) == self.id:
                self.lv, self.exp = mk.first(info, 11), mk.first(info, 14)
                self.hp = mk.first(mk.decode(mk.first(info, 5, b"")), 2)
        elif pid == SC_GAIN_EXP:
            self.exp = mk.first(mk.decode(body), 1)
            self.exp_msgs.append(self.exp)
        elif pid == SC_LEVEL_UP:
            m = mk.decode(body)
            if mk.first(m, 1) == self.id:
                self.lv = mk.first(m, 2)
                self.hp = mk.first(mk.decode(mk.first(m, 3, b"")), 2)
        elif pid == SC_CHANGE_HP:
            m = mk.decode(body)
            if mk.first(m, 1) == self.id:
                self.hp = mk.first(m, 2)
        elif pid == SC_DAMAGE:
            m = mk.decode(body)
            if mk.first(m, 2) == self.id:
                self.hp = mk.first(m, 4)
        elif pid in (mk.SC_INVENTORY, mk.SC_INVENTORY_UPDATE):
            for raw in mk.decode(body).get(1, []):
                r = mk.decode(raw)
                self.inv[mk.first(r, 1)] = mk.first(r, 2)
            if pid == mk.SC_INVENTORY_UPDATE:
                for gone in mk.decode(body).get(2, []):
                    self.inv.pop(gone, None)
        elif pid == dt.SC_KICK:
            self.kick_reasons.append(mk.first(mk.decode(body), 1))
        super().handle(pid, body)

    def dev_exp(self, amount):
        self.send(mk.CS_DEV_GIVE, f_i64(3, amount))

    def give(self, item_id, count):
        self.send(mk.CS_DEV_GIVE, mk.rs.f_int(1, item_id) + mk.rs.f_int(2, count))


# ---- DB ----
def db_progress(account):
    out = mk.db_scalar(f"SELECT CONCAT(P.Level, ',', P.Exp, ',', P.Hp, ',', P.Gold) FROM Player_Info P JOIN User_Account A ON A.AccountId = P.AccountId WHERE A.LoginId = N'{account}'")
    return tuple(int(v) for v in out.split(","))


def db_items(account):
    out = mk.db_scalar("SELECT STRING_AGG(CONCAT(I.ItemDbId, ':', I.ItemId), ';') FROM Player_Item I JOIN Player_Info P ON P.PlayerId = I.OwnerId "
                       f"JOIN User_Account A ON A.AccountId = P.AccountId WHERE A.LoginId = N'{account}' AND I.[Count] > 0")
    if not out or out == "NULL":
        return {}
    return {int(a): int(b) for a, b in (p.split(":") for p in out.split(";"))}


# ---- 서버 ----
class Server:
    def __init__(self, bundle, **cfg):
        self.dir = os.path.join(RUN_DIR, bundle)
        os.makedirs(os.path.join(self.dir, "logs"), exist_ok=True)
        keys = {"Port": PORT, "DevCommands": "true", "PortalNoRange": "true", "AllowDummyLogin": "true", "Level": "Debug",
                "Dir": os.path.join(self.dir, "logs").replace("\\", "/"), "PlayerSaveIntervalSec": 600, "DbSaveDelayMs": 0, "ShutdownWaitSec": 30}
        keys.update(cfg)
        text = open(CONFIG_SRC, encoding="utf-8-sig").read()
        for k, v in keys.items():
            text, n = re.subn(rf"(?m)^{k}=.*$", f"{k}={v}", text)
            if n != 1:
                raise RuntimeError(f"설정 키 {k}가 {n}번 있음(1번이어야 함)")
        self.cfg = os.path.join(self.dir, "ServerConfig.ini")
        open(self.cfg, "w", encoding="utf-8").write(text)
        self.out = open(os.path.join(self.dir, "server_console.txt"), "wb")
        global CURRENT
        CURRENT = self
        self.proc = subprocess.Popen([EXE, "--config", self.cfg], cwd=SERVER_CWD, stdin=subprocess.PIPE, stdout=self.out, stderr=subprocess.STDOUT)
        end = time.time() + 60
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError(f"서버가 시작하다 끝남(코드 {self.proc.returncode})")
            if "종료하려면" in self.console():   # 로그 파일은 서버가 쓰는 동안 잠겨 있다 — 콘솔 출력으로 본다
                return
            time.sleep(0.3)
        raise RuntimeError("서버 시작 시간 초과")

    def console(self):
        return open(os.path.join(self.dir, "server_console.txt"), encoding="utf-8", errors="replace").read()

    def logs(self):
        """로그 파일(서버가 끝난 뒤에 읽는다)."""
        return "".join(open(p, encoding="utf-8", errors="replace").read() for p in glob.glob(os.path.join(self.dir, "logs", "*.log")))

    def quit(self, limit=45.0):
        """quit을 보내고 끝날 때까지 기다린다. (종료 코드, 걸린 초). 시간을 넘기면 강제로 끄고 코드 None."""
        t = time.time()
        self.proc.stdin.write(b"quit\n")
        self.proc.stdin.flush()
        self.quit_sent = t
        try:
            rc = self.proc.wait(timeout=limit)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
            rc = None
        self.out.close()
        return rc, time.time() - t

    def errors(self):
        return [l for l in self.logs().splitlines() if " ERROR " in l]


def connect_refused():
    s = socket.socket()
    s.settimeout(2.0)
    try:
        s.connect(("127.0.0.1", PORT))
        return False
    except OSError:
        return True
    finally:
        s.close()


def pump_until_closed(cs, limit):
    """서버가 끊을 때까지 받는다(SC_KICK 포함)."""
    end = time.time() + limit
    while time.time() < end and not all(c.closed for c in cs):
        dt.pump_all(cs, 0.1)


def common_end(srv, rc, took, limit_s, expect_errors=0):
    logs = srv.logs()
    check("exit-code-0", rc == 0, f"종료 코드 {rc}")
    check("exit-time", took <= limit_s, f"{took:.1f}초 걸림(상한 {limit_s}초)")
    check("log-done", "종료 완료" in logs, "로그에 '종료 완료'가 없음")
    errs = srv.errors()
    check("errors", len(errs) == expect_errors, f"ERROR {len(errs)}줄(기대 {expect_errors}): {[e[:200] for e in errs[:3]]}")
    for line in logs.splitlines():
        if "[Shutdown]" in line:
            log("  " + line[24:220])


# =====================================================================================================
def t_progress():
    srv = Server("progress")
    before = {a: db_progress(a) for a in ("Test1", "Test2", "Test3")}
    a = C("Test1").enter()
    b = C("Test2").enter()
    c = C("Test3").enter()
    cs = [a, b, c]
    dt.pump_all(cs, 0.5)
    # Test2: 사냥터 → 던전 안, Test3: 사냥터 → 던전 입구를 눌러 로딩 대기(CS_ENTER_ROOM을 보내지 않음)
    dt.to_field(b, [a, c])
    dt.to_field(c, [a, b])
    dt.cooldown()
    dt.enter_dungeon(b, [a, c])
    c.auto_load = False
    n = len(c.room_changes)
    c.use_portal(dt.ENTRANCE)
    dt.wait_all(cs, lambda: len(c.room_changes) > n and c.loading, 10.0, "Test3 로딩 대기")
    # Test1: 레벨업 + 남는 경험치, 아이템·골드 지급 / Test2: 경험치만
    a.dev_exp(250)
    dt.wait_all(cs, lambda: a.exp_msgs, 5.0, "Test1 SC_GAIN_EXP")
    time.sleep(0.15)
    rows0 = set(a.inv)
    a.give(ITEM_GIVE, 1)
    dt.wait_all(cs, lambda: len(set(a.inv) - rows0) == 1, 5.0, "Test1 아이템 지급")
    time.sleep(0.15)
    gold0 = a.gold
    a.give(0, 7)
    dt.wait_all(cs, lambda: a.gold == gold0 + 7, 5.0, "Test1 골드 지급")
    b.dev_exp(40)
    dt.wait_all(cs, lambda: b.exp_msgs, 5.0, "Test2 SC_GAIN_EXP")
    dt.pump_all(cs, 0.5)
    seen = {x.tag: (x.lv, x.exp, x.hp) for x in cs}
    log(f"quit 직전(클라이언트): {seen} Test1 골드 {a.gold} 아이템 {len(a.inv)}행 / 시험 전 DB {before}")
    check("changed", seen["Test1"][:2] != before["Test1"][:2] and seen["Test2"][:2] != before["Test2"][:2], "경험치가 바뀌지 않음")

    srv.proc.stdin.write(b"quit\n")
    srv.proc.stdin.flush()
    t = time.time()
    # 새 접속 거부는 다른 스레드에서 본다 — 그동안에도 클라이언트는 계속 받아야 한다(받지 않으면 쌓인 이동 묶음 뒤의 SC_KICK이 늦게 닿는다)
    box = {}
    th = threading.Thread(target=lambda: (time.sleep(0.15), box.__setitem__("refused", connect_refused())))
    th.start()
    pump_until_closed(cs, 20.0)
    th.join()
    refused = box.get("refused", False)
    try:
        rc = srv.proc.wait(timeout=45)
    except subprocess.TimeoutExpired:
        srv.proc.kill()
        srv.proc.wait()
        rc = None
    took = time.time() - t
    srv.out.close()
    log(f"quit → 종료 {took:.2f}초, 코드 {rc}")
    check("new-connect-refused", refused, "quit 뒤 새 접속이 받아짐")
    for x in cs:
        check(f"kicked-{x.tag}", x.closed and x.kick_reasons == [KICK_REASON_NONE], f"끊김 {x.closed} SC_KICK {x.kick_reasons} 마지막 받은 패킷 {[p for _, p in x.log[-6:]]}")
    common_end(srv, rc, took, 10.0)
    for x in cs:
        lv, ex, hp, gold = db_progress(x.tag)
        check(f"db-progress-{x.tag}", (lv, ex, hp) == seen[x.tag], f"DB {(lv, ex, hp)} 클라이언트 {seen[x.tag]}")
    lv, ex, hp, gold = db_progress("Test1")
    check("db-gold", gold == a.gold, f"DB 골드 {gold} 클라이언트 {a.gold}")
    items = db_items("Test1")
    check("db-items", items == a.inv, f"DB {sorted(items.items())} 클라이언트 {sorted(a.inv.items())}")


def t_inflight():
    srv = Server("inflight", DbSaveDelayMs=3000)
    lv0, ex0, hp0, gold0 = db_progress("Test1")
    rows0 = db_items("Test1")
    a = C("Test1").enter()
    dt.pump_all([a], 4.0)   # 들어올 때의 저장(지연 3초)이 끝나게
    a.dev_exp(30)
    dt.wait_all([a], lambda: a.exp_msgs, 5.0, "SC_GAIN_EXP")
    a.give(ITEM_GIVE, 1)
    time.sleep(0.15)
    a.pump(0.05)
    n_res = len(a.item_results)
    log(f"지급 요청 직후 quit (경험치 {a.exp}, 지급 결과 {len(a.item_results)}개)")
    rc, took = srv.quit()
    a.pump(0.5)
    log(f"quit → 종료 {took:.2f}초, 코드 {rc}")
    check("waited-db", took >= 2.5, f"{took:.2f}초 — DB 작업(지연 3초)을 기다리지 않음")
    common_end(srv, rc, took, 15.0)
    lv, ex, hp, gold = db_progress("Test1")
    check("db-exp", (lv, ex) == (a.lv, a.exp), f"DB {(lv, ex)} 클라이언트 {(a.lv, a.exp)}")
    new = {k: v for k, v in db_items("Test1").items() if k not in rows0}
    check("db-item-given", list(new.values()) == [ITEM_GIVE], f"새 행 {new} (quit 전 결과 {n_res}개)")


def t_timeout():
    srv = Server("timeout", ShutdownWaitSec=2, DbSaveDelayMs=6000)
    rows0 = db_items("Test1")
    a = C("Test1").enter()
    dt.pump_all([a], 7.0)   # 들어올 때의 저장(지연 6초)이 끝나게
    a.give(ITEM_GIVE, 1)
    time.sleep(0.2)
    rc, took = srv.quit()
    a.pump(0.5)
    log(f"quit → 종료 {took:.2f}초, 코드 {rc}")
    errs = srv.errors()
    check("timeout-error", len(errs) == 1 and "끝나지 않은 일이 남은 채" in errs[0], f"{[e[:200] for e in errs]}")
    common_end(srv, rc, took, 15.0, expect_errors=1)
    new = {k: v for k, v in db_items("Test1").items() if k not in rows0}
    check("db-item-given", list(new.values()) == [ITEM_GIVE], f"새 행 {new}")


def t_idle():
    srv = Server("idle")
    rc, took = srv.quit()
    log(f"quit → 종료 {took:.2f}초, 코드 {rc}")
    common_end(srv, rc, took, 1.0)


CASES = {"progress": t_progress, "inflight": t_inflight, "timeout": t_timeout, "idle": t_idle}


def main(names):
    """묶음을 차례로 돌리고 끝낸다(exp_save_test.py도 쓴다)."""
    failed = 0
    for name in names:
        n0 = len(RESULTS)
        try:
            CASES[name]()
        except Exception as e:
            check(f"{name}-run", False, f"{type(e).__name__}: {e}")
        bad = [r for r in RESULTS[n0:] if not r[1]]
        print(f"BUNDLE {'FAIL' if bad else 'PASS'} {name}", flush=True)
        failed += bool(bad)
        # 실패로 서버가 남아 있으면 끈다(이 스크립트가 띄운 것만)
        if CURRENT is not None and CURRENT.proc.poll() is None:
            print(f"(묶음 {name}: 남은 서버를 강제로 끔)", flush=True)
            CURRENT.proc.kill()
            CURRENT.proc.wait()
        time.sleep(1.0)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main(sys.argv[2:])
