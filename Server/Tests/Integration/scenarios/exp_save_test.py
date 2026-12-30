# 경험치가 사라지지 않는지 보는 시험(원시 소켓, 계정 Test1~Test4). 사용: python -I -X utf8 exp_save_test.py <포트> <묶음>...
#   서버를 묶음마다 직접 띄우고 끈다(shutdown_test.py의 Server를 함께 쓴다). 주기 저장은 600초라 시험 중에는 돌지 않는다.
#
#   quest    (플레이어 저장이 모두 실패, 재시도 3초) 퀘스트 완료 → 진행 저장이 한 번도 성공하지 못해도 DB에 보상 경험치가 있다.
#            quit → 3초 동안 다시 시도한 뒤 포기 로그를 남기고 끝난다
#   retry    (처음 저장 6번 실패) 경험치를 얻고 끊김 → 1초마다 다시 시도해 저장되고, 그동안 기다린 재로그인이 새 경험치로 들어온다
#   levelup  레벨이 오르면 바로 저장된다 → 서버를 강제로 꺼도 DB에 오른 레벨이 남는다(그 뒤에 얻은 경험치만 잃는다)
#   leave    (DbSaveDelayMs=1500) 레벨업 저장이 DB에 가 있을 때 퀘스트 완료를 요청하고 바로 끊김 → 얻은 경험치와 보상이 모두 남는다
#   behind   DB의 레벨·경험치가 메모리보다 앞서면 덮어쓰지 않고 접속을 끊는다 → 다시 로그인하면 DB 값
# 판정 줄은 "PASS <이름>" / "FAIL <이름>: 이유". 묶음 끝에 "BUNDLE PASS|FAIL <묶음>".
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib")); sys.path.insert(0, HERE)
import movekit as mk
_connect = mk.rs.connect
import shutdown_test as st
mk.rs.connect = _connect     # 두 모듈이 각각 포트를 넣어 겹쳐 싸므로 한쪽을 되돌린다
import quest_test as qt

check, log = st.check, st.log
QUEST_ID, LEATHER = 4, 8051   # 가죽 수집(가방에 넣어 주기만 하면 바로 완료할 수 있다)


def db_level_exp(account):
    return qt.db_player(account)[:2]


def quest_ready(account):
    """퀘스트를 받고 낼 가죽까지 가진 채 NPC 앞에 선 클라이언트."""
    c = qt.Q(account).enter()
    qt.to_quest_npc(c)
    got = qt.accept(c, QUEST_ID)
    if got != ("ok", qt.Q_ACTIVE, 0):
        raise RuntimeError(f"수락 실패 {got}")
    qt.at.give(c, LEATHER, int(qt.QUEST[QUEST_ID]["Count"]))
    return c


def dev_exp(c, amount):
    n = len(c.exp_msgs)
    c.pump(qt.GAP)
    c.dev_exp(amount)
    qt.wait_all([c], lambda: len(c.exp_msgs) > n, 5.0, "SC_GAIN_EXP")


def wait_db(account, want, limit):
    end = time.time() + limit
    while time.time() < end and db_level_exp(account) != want:
        time.sleep(0.2)
    return db_level_exp(account)


def hard_kill(srv):
    srv.proc.kill()
    srv.proc.wait()
    srv.out.close()


def quit_clean(srv, limit=20.0):
    rc, took = srv.quit()
    check("quit", rc == 0 and took <= limit and "종료 완료" in srv.logs(), f"코드 {rc}, {took:.1f}초")
    return srv.errors()


def t_quest():
    srv = st.Server("quest", DbSaveFailCount=1000000, LeaveSaveRetrySec=3)
    c = quest_ready("Test3")
    want = qt.after_exp(c.level, c.exp, qt.reward_of(QUEST_ID)[0])
    check("quest-complete", qt.complete(c, QUEST_ID) == ("ok", qt.Q_DONE, 0), f"{c.quest_results[-1:]}")
    c.pump(0.5)
    check("quest-exp-in-db", db_level_exp("Test3") == want == (c.level, c.exp), f"DB {db_level_exp('Test3')} 클라이언트 {(c.level, c.exp)} 기대 {want}")
    dev_exp(c, 10)   # 저장할 것이 남게
    rc, took = srv.quit()
    log(f"quit → 종료 {took:.1f}초")
    errs = srv.errors()
    check("quest-give-up", rc == 0 and 3.0 <= took <= 8.0 and sum("퇴장 저장을 포기합니다" in e for e in errs) == 1, f"코드 {rc} {took:.1f}초 {errs[-2:]}")
    check("quest-exp-kept", db_level_exp("Test3") == want, f"DB {db_level_exp('Test3')}")


def t_retry():
    srv = st.Server("retry", DbSaveFailCount=6)
    c = qt.Q("Test1").enter()
    dev_exp(c, 40)
    want = (c.level, c.exp)
    check("retry-not-saved-yet", db_level_exp("Test1") != want, "끊기 전에 이미 저장돼 시험이 되지 않음")
    c.close()
    t = time.time()
    c = qt.Q("Test1").enter()
    waited = time.time() - t
    log(f"재로그인까지 {waited:.1f}초")
    check("retry-login-waits", 4.0 <= waited <= 9.5, f"{waited:.1f}초")
    check("retry-exp", (c.level, c.exp) == want == db_level_exp("Test1"), f"로그인 {(c.level, c.exp)} DB {db_level_exp('Test1')} 기대 {want}")
    errs = quit_clean(srv)
    check("retry-errors", len(errs) == 6 and not any("포기" in e for e in errs), f"{len(errs)}줄 {errs[-1:]}")


def t_levelup():
    srv = st.Server("levelup")
    c = qt.Q("Test2").enter()
    dev_exp(c, int(qt.gt.PSTAT[c.level]["ExpToNext"]) - c.exp + 5)
    want = (c.level, c.exp)
    check("levelup-saved", wait_db("Test2", want, 3.0) == want, f"DB {db_level_exp('Test2')} 기대 {want}")
    dev_exp(c, 30)
    hard_kill(srv)
    check("levelup-kept", db_level_exp("Test2") == want, f"DB {db_level_exp('Test2')} 기대 {want}")
    check("levelup-errors", not srv.errors(), f"{srv.errors()[:2]}")


def t_leave():
    srv = st.Server("leave", DbSaveDelayMs=1500)
    c = quest_ready("Test4")
    dev_exp(c, int(qt.gt.PSTAT[c.level]["ExpToNext"]) - c.exp + 5)
    want = qt.after_exp(c.level, c.exp, qt.reward_of(QUEST_ID)[0])
    c.pump(qt.GAP)
    c.send_quest(qt.CS_QUEST_COMPLETE, QUEST_ID)
    c.pump(0.2)
    pending = qt.db_quest("Test4", QUEST_ID)
    c.close()
    check("leave-in-flight", pending == "1,0,0", f"끊기 전에 이미 완료됨 {pending}")
    c = qt.Q("Test4").enter()
    check("leave-quest-done", c.quests.get(QUEST_ID) == (qt.Q_DONE, 0), f"{c.quests}")
    check("leave-exp", (c.level, c.exp) == want == db_level_exp("Test4"), f"로그인 {(c.level, c.exp)} DB {db_level_exp('Test4')} 기대 {want}")
    check("leave-errors", quit_clean(srv) == [], f"{srv.errors()[:2]}")


def t_behind():
    srv = st.Server("behind")
    c = qt.Q("Test2").enter()
    ahead = (c.level + 1, 400)
    mk.db_scalar(f"UPDATE P SET [Level] = {ahead[0]}, Exp = {ahead[1]} FROM Player_Info P JOIN User_Account A ON A.AccountId = P.AccountId WHERE A.LoginId = N'Test2'; SELECT 1")
    dev_exp(c, int(qt.gt.PSTAT[c.level]["ExpToNext"]) - c.exp + 5)   # 레벨업 → 바로 저장하려다 거부된다
    qt.wait_all([c], lambda: c.closed, 5.0, "뒤처진 접속이 끊김")
    check("behind-kept", db_level_exp("Test2") == ahead, f"DB {db_level_exp('Test2')} 기대 {ahead}")
    c = qt.Q("Test2").enter()
    check("behind-relogin", (c.level, c.exp) == ahead, f"로그인 {(c.level, c.exp)} 기대 {ahead}")
    errs = quit_clean(srv)
    check("behind-errors", len(errs) == 1 and "DB보다 뒤처져" in errs[0], f"{errs[:2]}")


st.CASES = {"quest": t_quest, "retry": t_retry, "levelup": t_levelup, "leave": t_leave, "behind": t_behind}

if __name__ == "__main__":
    st.main(sys.argv[2:])
