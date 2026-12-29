"""DB 없이 실제 DummyClient의 입장 판정과 로컬 계측을 확인한다."""
import csv
import os
from pathlib import Path
import socketserver
import subprocess
import sys
import tempfile
import threading
import unittest

SERVER = Path(__file__).resolve().parents[2]
BOT = Path(os.environ.get("BOT_EXE", SERVER / "Binaries/Release/DummyClient.exe"))
sys.path.insert(0, str(SERVER / "Tests/Integration/lib"))
import movekit
import rawsock as rs


class LoginHandler(socketserver.BaseRequestHandler):
    def handle(self):
        reader = rs.Reader(self.request)
        if reader.wait_for(rs.CS_LOGIN, 3) is None:
            return
        own = movekit.f_msg(1, rs.f_int(1, 42))
        self.request.sendall(rs.packet(rs.SC_LOGIN, own + rs.f_int(2, 1)))
        if reader.wait_for(rs.CS_ENTER_ROOM, 3) is None:
            return
        other = movekit.f_msg(1, rs.f_int(1, 43))
        self.request.sendall(rs.packet(movekit.SC_ADD_OBJECT, other))
        if self.server.spawn:
            # 중복 통지가 와도 한 명으로 센다.
            self.request.sendall(rs.packet(movekit.SC_ADD_OBJECT, own) * 2)
        if self.server.disconnect:
            return
        try:
            while self.request.recv(4096):
                pass
        except ConnectionResetError:
            pass


class LoadReportTest(unittest.TestCase):
    def run_case(self, bots=1, rate=10, seconds=1, spawn=True, disconnect=False, match=True, chaos=False):
        with tempfile.TemporaryDirectory() as folder, socketserver.ThreadingTCPServer(("127.0.0.1", 0), LoginHandler) as server:
            server.spawn = spawn
            server.disconnect = disconnect
            path = Path(folder) / "bot.csv"
            thread = threading.Thread(target=server.serve_forever, args=(0.05,))
            thread.start()
            try:
                run = subprocess.run([
                    str(BOT), "--bots", str(bots), "--duration", str(seconds), "--ramp-rate", str(rate),
                    "--profile", "idle", "--port", str(server.server_address[1]), "--out", str(path),
                    "--server-proc", Path(sys.executable).name if match else "GameServer.exe",
                    *(["--chaos"] if chaos else []),
                ], capture_output=True, timeout=15, encoding="utf-8", errors="replace")
            finally:
                server.shutdown()
                thread.join()
            with path.open() as source:
                last = list(csv.DictReader(source))[-1]
            with path.with_suffix(".summary.csv").open() as source:
                summary = next(csv.DictReader(source))
            self.assertNotIn(None, last)
            self.assertNotIn(None, summary)
            self.assertEqual(summary["active_end"], last["in_game"])
            self.assertEqual(summary["server_pid"], last["server_pid"])
            self.assertEqual(summary["result"], "PASS" if run.returncode == 0 else "FAIL")
            self.assertIn("[summary] result=" + summary["result"], run.stdout)
            return run.returncode, summary

    def test_full_target(self):
        code, row = self.run_case(bots=16, rate=16, seconds=3)
        self.assertEqual((code, row["enter_n"], row["active_end"]), (0, "16", "16"))
        self.assertEqual(row["server_pid"], str(os.getpid()))
        self.assertGreater(float(row["server_mem_max_mb"]), 0)
        self.assertGreaterEqual(float(row["server_cpu_total_avg_pct"]), 0)

    def test_slow_ramp(self):
        code, row = self.run_case(bots=16, rate=1, seconds=3)
        self.assertEqual(code, 2)
        self.assertIn("entered=3/16", row["fail_reason"])

    def test_login_without_own_spawn(self):
        code, row = self.run_case(spawn=False)
        self.assertEqual((code, row["login_ok"], row["enter_n"], row["active_end"]), (2, "1", "0", "0"))

    def test_disconnect(self):
        code, row = self.run_case(disconnect=True)
        self.assertEqual((code, row["enter_n"], row["active_end"]), (2, "1", "0"))
        self.assertEqual(self.run_case(disconnect=True, chaos=True)[0], 0)

    def test_wrong_process(self):
        code, row = self.run_case(match=False)
        self.assertEqual(code, 0)
        for key in ("server_pid", "server_mem_max_mb", "server_cpu_avg_pct", "server_cpu_total_max_pct"):
            self.assertEqual(row[key], "")


if __name__ == "__main__":
    unittest.main()
