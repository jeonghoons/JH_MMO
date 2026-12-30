# 회귀 시험용 DB를 새로 만든다. 사용: python -I -X utf8 make_test_db.py <GameServer_이름>
#   schema.sql로 만들고 시험 계정 Test1~Test4(비밀번호 1234)와 더미 로그인이 함께 쓰는 dummy 계정을 넣은 뒤 sql/restore_accounts.sql로 고정 상태에 맞춘다.
#   이미 있는 DB는 건드리지 않고 멈춘다. 실제 DB(GameServer)는 이름으로 막는다.
#   이 DB로 회귀를 돌리려면 JH_TEST_DB=<이름> bash Server/Tests/Integration/regress.sh (서버·sqlcmd·시나리오가 모두 이 DB를 쓴다, env.sh)
import hashlib, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER_ROOT = os.path.normpath(os.path.join(HERE, ".."))
ACCOUNTS = {"Test1": "1234", "Test2": "1234", "Test3": "1234", "Test4": "1234", "dummy": "dummy"}   # 아이디: 비밀번호


def _read(*parts):
    with open(os.path.join(SERVER_ROOT, *parts), encoding="utf-8-sig") as f:
        return f.read()


def _sqlcmd(*args):
    r = subprocess.run(["sqlcmd", "-S", r".\SQLEXPRESS", "-E", "-I", "-b", "-f", "65001", "-h", "-1", "-W", *args],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        sys.exit("sqlcmd 실패: " + (r.stdout + r.stderr).strip()[:800])
    return r.stdout.strip()


def _run_text(db, text):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "run.sql")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return _sqlcmd("-d", db, "-i", path)


def main():
    if len(sys.argv) != 2 or not re.fullmatch(r"GameServer_[A-Za-z0-9]+", sys.argv[1]):
        sys.exit("사용: make_test_db.py GameServer_<영문·숫자>")
    db = sys.argv[1]
    if _sqlcmd("-d", "master", "-Q", f"SET NOCOUNT ON; SELECT COUNT(*) FROM sys.databases WHERE name = N'{db}'") != "0":
        sys.exit(f"이미 있는 DB입니다: {db}")

    # 주석이 아닌 곳의 DB 이름과 파일 이름만 바꾼다
    schema = re.sub(r"\[GameServer\]|(?<=N')GameServer(?=(_log)?')|(?<=\\)GameServer(?=(_log)?\.[ml]df)",
                    lambda m: f"[{db}]" if m.group(0).startswith("[") else db, _read("Database", "schema.sql"))
    code = "\n".join(line for line in schema.splitlines() if not line.lstrip().startswith("--"))
    left = re.search(r"\bGameServer\b(?!/)", re.sub(r"/\*.*?\*/", "", code, flags=re.S))
    if left:
        sys.exit("schema.sql에 바꾸지 못한 GameServer 이름이 남아 있습니다")
    _run_text("master", schema)

    iterations = int(re.search(r"constexpr int32_t ITERATIONS = (\d+);", _read("GameServer", "Db", "PasswordHash.h")).group(1))
    sql = ["SET NOCOUNT ON; SET XACT_ABORT ON; BEGIN TRAN;"]
    for name, password in ACCOUNTS.items():
        salt = os.urandom(16)
        digest = hashlib.pbkdf2_hmac("sha256", password.encode(), salt, iterations, 32)
        sql.append(f"INSERT INTO User_Account (LoginId, PasswordSalt, PasswordHash, PasswordIter) VALUES ('{name}', '{salt.hex()}', '{digest.hex()}', {iterations});")
        sql.append("INSERT INTO User_Info (AccountId) VALUES (SCOPE_IDENTITY());")
        # UpdatedAt이 NULL이면 로그인 때 저장된 HP를 쓰지 않는다(시험은 저장된 HP를 전제로 한다)
        sql.append(f"INSERT INTO Player_Info (AccountId, Name, PlayerType, [Level], Exp, Hp, Gold, UpdatedAt) SELECT AccountId, LoginId, 1, 1, 0, 650, 0, SYSDATETIME() FROM User_Account WHERE LoginId = '{name}';")
    sql.append("COMMIT;")
    _run_text(db, "\n".join(sql))
    print(_sqlcmd("-d", db, "-i", os.path.join(HERE, "Integration", "sql", "restore_accounts.sql")))
    print(f"만들었습니다: {db}")


if __name__ == "__main__":
    main()
