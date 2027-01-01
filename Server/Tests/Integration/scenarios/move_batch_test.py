# 이동 묶음 시험(원시 소켓, 더미 로그인 — 시험 계정 Test1~4를 쓰지 않는다). 사용: python -I -X utf8 move_batch_test.py <시나리오> [...]
# 서버는 regress.sh의 move_batch 묶음이 띄운다(포트 8888, AllowDummyLogin=true, PortalNoRange=true). 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유".
# 다른 대상의 이동은 Room 틱(100ms) 끝에 받는 사람별 SC_MOVE_BATCH 하나로 온다.
#   tick      30ms마다 걸어도 이동은 틱마다 한 번만, 그때까지의 마지막 위치로 온다. 본인에게는 오지 않는다
#   attack    이동 직후 공격하면 그 이동이 공격보다 먼저 오고, 틱 끝에 한 번 더 오지 않는다
#   stop      걷다 멈추면 멈춘 위치와 속도 0이 온다
#   leave     움직인 직후 Room을 떠난 대상은 사라짐 알림 뒤에 이동이 오지 않는다
#   far       시야 밖 대상의 이동은 오지 않는다(시야 안에 있는 사람에게는 온다)
import math, os, select, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib")); sys.path.insert(0, HERE)   # -I 는 스크립트 폴더를 경로에 넣지 않는다
import movekit as mk

SC_PLAYER_ATTACK = 2008
START_POINTS = 4        # 로그인 순서대로 돌아가며 서는 시작 지점 수(move_test.py starts)
STEP_S = 0.03
SPEED = 380.0


class Watcher(mk.Client):
    """다른 대상의 이동·공격·사라짐을 도착한 순서대로 적는다: (시각, 종류, id, x, y, 속도)"""

    def __init__(self, tag):
        self.events = []
        super().__init__("bot_raw", dummy=True, tag=tag)

    def handle(self, pid, body):
        now = time.time()
        if pid == mk.SC_MOVE_BATCH:
            for entry in mk.decode(body).get(1, []):
                e = mk.decode(entry)
                self._add(now, "batch", mk.first(e, 1), mk.first(e, 2, b""))
        elif pid == mk.SC_MOVE_OBJECT:
            info = mk.decode(mk.first(mk.decode(body), 1, b""))
            self._add(now, "move", mk.first(info, 1), mk.first(info, 4, b""))
        elif pid == SC_PLAYER_ATTACK:
            self.events.append((now, "attack", mk.first(mk.decode(body), 1), 0.0, 0.0, 0.0))
        elif pid == mk.SC_REMOVE_OBJECT:
            self.events.append((now, "remove", mk.first(mk.decode(body), 1), 0.0, 0.0, 0.0))
        super().handle(pid, body)

    def read_ready(self):
        """도착한 만큼만 처리한다. 소켓에 읽을 것이 있을 때 부른다."""
        while True:
            try:
                got = self.reader.read_packet(0.01)
            except TimeoutError:
                return
            if got is None:
                self.closed = True
                return
            self.handle(*got)
            buf = self.reader.buf
            if len(buf) < 4 or len(buf) < int.from_bytes(buf[:2], "little"):
                return

    def _add(self, now, kind, oid, pos):
        p = mk.decode(pos)
        self.events.append((now, kind, oid, mk.fl(p, 1), mk.fl(p, 2), math.hypot(mk.fl(p, 5), mk.fl(p, 6))))

    def of(self, oid, *kinds):
        return [e for e in self.events if e[2] == oid and (not kinds or e[1] in kinds)]


def check(cond, why):
    if not cond:
        raise AssertionError(why)


class Crowd:
    """시작 지점마다 한 명씩 세우고 한 명을 더 넣는다. walker와 near는 같은 지점, others는 다른 지점에 선다."""

    def __enter__(self):
        self.all = [Watcher(f"m{i}").enter() for i in range(START_POINTS + 1)]
        self.walker, self.near, self.others = self.all[0], self.all[-1], self.all[1:-1]
        self.pump(0.5)
        check(self.walker.id in self.near.objects, "같은 시작 지점의 두 명이 서로 보이지 않음")
        for c in self.all:
            c.events.clear()
        return self

    def __exit__(self, *_):
        for c in self.all:
            c.close()

    def pump(self, seconds):
        """모두의 소켓을 함께 기다리며 받은 패킷을 오는 대로 처리한다(한 명씩 기다리면 Windows 타이머 때문에 바퀴마다 수십 ms가 걸린다)."""
        end = time.time() + seconds
        while (left := end - time.time()) > 0:
            by_sock = {c.sock: c for c in self.all if not c.closed}
            for sock in select.select(list(by_sock), [], [], left)[0]:
                by_sock[sock].read_ready()


def walk(crowd, seconds, direction=1):
    """walker가 30ms마다 걷는다. 보낸 (시각, x) 목록을 돌려준다."""
    c, sent = crowd.walker, []
    end = time.time() + seconds
    while time.time() < end:
        t0 = time.time()
        c.x += direction * SPEED * STEP_S
        c.send_move(c.x, c.y, c.z, direction * SPEED, 0.0)
        sent.append((time.time(), c.x))
        crowd.pump(max(0.0, STEP_S - (time.time() - t0)))
    return sent


def t_tick():
    with Crowd() as crowd:
        sent = walk(crowd, 1.5)
        crowd.pump(0.3)
        got = crowd.near.of(crowd.walker.id, "batch")
        check(crowd.walker.corrections == 0, f"걷기가 {crowd.walker.corrections}번 거부됨(시험이 되지 않음)")
        check(len(sent) >= 35, f"보낸 이동이 {len(sent)}건뿐임(시험이 되지 않음)")
        # 1.5초 = 틱 15번. 앞뒤로 걸친 틱과 늦은 틱을 2번까지 봐준다
        check(13 <= len(got) <= 17, f"이동을 {len(sent)}건 보냈는데 {len(got)}번 옴(틱마다 한 번이면 15번 안팎)")
        gaps = [b[0] - a[0] for a, b in zip(got, got[1:])]
        check(sorted(gaps)[len(gaps) // 2] >= 0.08, f"도착 간격의 중앙값 {sorted(gaps)[len(gaps) // 2] * 1000:.0f}ms(100ms여야 함)")
        check(abs(got[-1][3] - sent[-1][1]) < 1, f"마지막으로 온 위치 {got[-1][3]:.0f} != 마지막으로 보낸 위치 {sent[-1][1]:.0f}")
        # 묶음마다 그때까지 보낸 것 가운데 마지막 위치여야 한다(도착까지 걸린 시간만큼 두 건까지 봐준다)
        for t, _, _, x, _, _ in got:
            last = max((i for i, (st, _) in enumerate(sent) if st <= t), default=0)
            near = [sent[i][1] for i in range(max(0, last - 2), last + 1)]
            check(min(abs(x - sx) for sx in near) < 1, f"묶음의 위치 {x:.0f}가 그때까지의 마지막 위치 {near}가 아님")
        check(not crowd.walker.of(crowd.walker.id), "본인에게 자기 이동이 옴")


def t_attack():
    with Crowd() as crowd:
        w, near = crowd.walker, crowd.near
        ordered = 0
        for i in range(6):
            crowd.pump(1.3)          # 앞 공격의 동작과 쿨타임이 끝나기를 기다린다
            for c in crowd.all:
                c.events.clear()
            crowd.pump(0.017 * i)    # 틱 안의 여러 시점에서 본다
            w.x += 20
            w.send_move(w.x, w.y, w.z, SPEED, 0.0)
            w.attack(0, w.x + 100, w.y)
            crowd.pump(0.4)
            got = near.of(w.id)
            kinds = [e[1] for e in got]
            check("attack" in kinds, f"{i}번째 공격이 오지 않음: {kinds}")
            before = [e for e in got[:kinds.index("attack")] if e[1] in ("move", "batch")]
            check(before and abs(before[-1][3] - w.x) < 1, f"{i}번째 공격 앞에 그 이동이 오지 않음: {kinds}")
            after = kinds[kinds.index("attack") + 1:]
            check(not [k for k in after if k in ("move", "batch")], f"{i}번째 공격 뒤에 같은 이동이 또 옴: {kinds}")
            ordered += kinds.count("move")
        # 틱이 사이에 끼지 않은 경우(바로 보낸 이동)가 있어야 순서 지키기를 실제로 본 것이다
        check(ordered >= 3, f"공격이 기다리던 이동을 먼저 보낸 경우가 {ordered}번뿐임(시험이 되지 않음)")


def t_stop():
    with Crowd() as crowd:
        w, near = crowd.walker, crowd.near
        for i in range(5):
            walk(crowd, 0.35 + 0.02 * i, 1 if i % 2 == 0 else -1)
            w.send_move(w.x, w.y, w.z)
            crowd.pump(0.35)
            last = near.of(w.id, "move", "batch")[-1]
            check(abs(last[3] - w.x) < 1, f"{i}번째 멈춤의 위치 {last[3]:.0f} != {w.x:.0f}")
            check(last[5] == 0.0, f"{i}번째 멈춤의 속도가 {last[5]:.0f}")
        check(w.corrections == 0, f"걷기가 {w.corrections}번 거부됨(시험이 되지 않음)")


def t_leave():
    with Crowd() as crowd:
        w, near = crowd.walker, crowd.near
        for i in range(4):
            w.x += 10 if i % 2 == 0 else -10
            w.send_move(w.x, w.y, w.z, SPEED, 0.0)
        w.use_portal(101)
        w.pump_until(lambda: w.room_changes, 8.0, "SC_ROOM_CHANGE")
        crowd.pump(0.5)
        kinds = [e[1] for e in near.of(w.id)]
        check("remove" in kinds, f"떠난 대상의 사라짐이 오지 않음: {kinds}")
        after = kinds[kinds.index("remove") + 1:]
        check(not after, f"사라진 뒤에 이동이 옴: {kinds}")
        check(w.id not in near.objects, "떠난 대상이 남아 있음")


def t_far():
    with Crowd() as crowd:
        w = crowd.walker
        blind = [c for c in crowd.others if w.id not in c.objects]
        check(blind, "시야 밖에 선 사람이 없음(시험이 되지 않음)")
        walk(crowd, 0.5)
        crowd.pump(0.3)
        check(crowd.near.of(w.id, "batch"), "시야 안에 있는 사람에게 이동이 오지 않음")
        for c in blind:
            check(not c.of(w.id), f"시야 밖의 {c.tag}에게 {[e[1] for e in c.of(w.id)]}가 옴")


CASES = {"tick": t_tick, "attack": t_attack, "stop": t_stop, "leave": t_leave, "far": t_far}

if __name__ == "__main__":
    failed = 0
    for name in sys.argv[1:]:
        try:
            CASES[name]()
            print(f"PASS {name}")
        except Exception as e:
            failed += 1
            print(f"FAIL {name}: {type(e).__name__}: {e}")
        time.sleep(1.0)
    sys.exit(1 if failed else 0)
