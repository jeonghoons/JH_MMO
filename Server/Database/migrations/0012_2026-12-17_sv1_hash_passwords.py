"""SV1 로그인 보안 (D-372) — 기존 계정의 평문 비밀번호를 PBKDF2-HMAC-SHA256 해시로 일괄 전환한다.

migrate.ps1이 0012_*.sql을 적용하기 직전에 부른다(같은 순번의 .py = 그 마이그레이션의 사전 단계).
  python -I 0012_2026-12-17_sv1_hash_passwords.py -Server .\\SQLEXPRESS -Database GameServer

- 해시가 비어 있는 행만 채운다 → 중간에 멈춰도 다시 실행하면 이어서 한다.
- 채운 뒤 모든 행(이전 실행에서 채운 행 포함)을 평문으로 다시 계산해 저장된 해시와 맞는지 검증한다.
  하나라도 틀리면 종료 코드 1 → 0012(평문 열 삭제)가 실행되지 않는다.
- 평문은 16진(varbinary)으로 읽어 공백·구분자가 섞여도 바이트 그대로 해시한다.
- 형식은 서버 PasswordHash.h와 같다: salt 16바이트 무작위, 해시 32바이트, 둘 다 소문자 16진. 반복 횟수는 PasswordHash.h ITERATIONS를 읽는다.
- 끝나면 빈 행 수를 다시 세어 0이 아니면 종료 코드 1(0012가 실행되지 않음).
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
HEADER = HERE.parents[1] / "GameServer" / "Db" / "PasswordHash.h"


def iterations() -> int:
    m = re.search(r"constexpr int32_t ITERATIONS = (\d+);", HEADER.read_text(encoding="utf-8"))
    if not m:
        sys.exit(f"[hash] {HEADER}에서 ITERATIONS를 찾지 못했습니다")
    return int(m.group(1))


def sqlcmd(server: str, db: str, *args: str) -> str:
    r = subprocess.run(["sqlcmd", "-S", server, "-d", db, "-E", "-b", *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        # 출력에는 이미 받은 행(평문 비밀번호의 16진)이 섞여 있을 수 있으므로 내보내지 않는다 — SQL Server 오류 줄(Msg …)만 보인다
        errors = [l for l in (r.stdout + r.stderr).splitlines() if l.startswith(("Msg ", "Sqlcmd:"))]
        sys.exit(f"[hash] sqlcmd 실패({r.returncode}): " + " / ".join(errors[:3]))
    return r.stdout


def query(server: str, db: str, q: str) -> list[str]:
    out = sqlcmd(server, db, "-h", "-1", "-W", "-s", "|", "-Q", "SET NOCOUNT ON; " + q)
    return [line.strip() for line in out.splitlines() if line.strip()]


def remaining(server: str, db: str) -> int:
    return int(query(server, db, "SELECT COUNT(*) FROM dbo.User_Account WHERE PasswordHash IS NULL")[0])


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("-Server", default=r".\SQLEXPRESS")
    ap.add_argument("-Database", default="GameServer")
    a = ap.parse_args()

    iters = iterations()
    rows = query(a.Server, a.Database,
                 "SELECT AccountId, CONVERT(varchar(max), CAST(LoginPassword AS varbinary(200)), 2) "
                 "FROM dbo.User_Account WHERE PasswordHash IS NULL ORDER BY AccountId")
    print(f"[hash] 전환할 계정 {len(rows)}개, 반복 {iters}회")

    updates = []
    for n, line in enumerate(rows, 1):
        acc, _, hexpw = line.partition("|")
        if not acc.isdigit():
            sys.exit(f"[hash] 알 수 없는 줄: {n}번째 행(내용은 비밀번호가 섞일 수 있어 출력하지 않음)")
        pw = bytes.fromhex(hexpw) if hexpw and hexpw != "NULL" else b""
        salt = os.urandom(16)
        digest = hashlib.pbkdf2_hmac("sha256", pw, salt, iters, 32)
        updates.append(f"UPDATE dbo.User_Account SET PasswordSalt='{salt.hex()}', PasswordHash='{digest.hex()}', PasswordIter={iters} "
                       f"WHERE AccountId={int(acc)} AND PasswordHash IS NULL;")

    # 500행씩 한 트랜잭션(중간에 멈추면 끝난 묶음은 남고, 다시 실행하면 나머지만 한다)
    for start in range(0, len(updates), 500):
        chunk = updates[start:start + 500]
        with tempfile.NamedTemporaryFile("w", suffix=".sql", delete=False, encoding="utf-8") as f:
            f.write("SET NOCOUNT ON; SET XACT_ABORT ON; BEGIN TRAN;\n" + "\n".join(chunk) + "\nCOMMIT TRAN;\n")
            path = f.name
        try:
            sqlcmd(a.Server, a.Database, "-i", path)
        finally:
            os.unlink(path)
        print(f"[hash] {min(start + 500, len(updates))}/{len(updates)}")

    left = remaining(a.Server, a.Database)
    if left != 0:
        print(f"[hash] 해시가 빈 계정이 {left}개 남았습니다")
        return 1

    # 검증: 저장된 salt·반복 횟수와 평문으로 다시 계산해 저장된 해시와 비교(형식만 맞고 값이 틀린 행을 거른다)
    rows = query(a.Server, a.Database,
                 "SELECT AccountId, CONVERT(varchar(max), CAST(LoginPassword AS varbinary(200)), 2), PasswordSalt, PasswordHash, PasswordIter "
                 "FROM dbo.User_Account ORDER BY AccountId")
    bad = []
    for n, line in enumerate(rows, 1):
        parts = line.split("|")
        if len(parts) != 5:
            sys.exit(f"[hash] 검증 조회의 {n}번째 행 형식이 틀렸습니다(내용은 출력하지 않음)")
        acc, hexpw, salt, stored, it = parts
        pw = bytes.fromhex(hexpw) if hexpw and hexpw != "NULL" else b""
        try:
            ok = re.fullmatch(r"[0-9a-f]{32}", salt) and re.fullmatch(r"[0-9a-f]{64}", stored) and \
                hashlib.pbkdf2_hmac("sha256", pw, bytes.fromhex(salt), int(it), 32).hex() == stored
        except ValueError:
            ok = False
        if not ok:
            bad.append(acc)
    if bad:
        print(f"[hash] 해시가 평문과 맞지 않는 계정 {len(bad)}개: {bad[:20]} — 그 행의 PasswordHash를 NULL로 지우고 다시 실행하세요")
        return 1
    print(f"[hash] 검증 완료: {len(rows)}개 모두 일치")
    return 0


if __name__ == "__main__":
    sys.exit(main())
