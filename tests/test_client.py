#!/usr/bin/env python3
"""
Smoke test that drives the real CLI client binary (./client) through its menu
via stdin/stdout, against a server running on disposable data.

Checks: login, push-notification display, team join, multi-line response
formatting, chest question/answer flow, local input validation, invalid menu
choices and a clean QUIT.
"""

from pathlib import Path
import os
import queue
import shutil
import subprocess
import tempfile
import threading
import time

from test_battle import game_server, notes_with
from test_team import TestClient


ROOT = Path(__file__).resolve().parents[1]
CLIENT_BIN = ROOT / ("client.exe" if os.name == "nt" else "client")


class ClientProcess:
    """Runs the CLI client and collects its stdout on a background thread."""

    def __init__(self, port):
        env = dict(os.environ, NO_COLOR="1")
        self.proc = subprocess.Popen(
            [str(CLIENT_BIN), "127.0.0.1", str(port)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            env=env,
        )
        self.lines = queue.Queue()
        self.transcript = []
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        for raw in iter(self.proc.stdout.readline, b""):
            self.lines.put(raw.decode("utf-8", errors="replace").rstrip("\r\n"))
        self.lines.put(None)

    def send(self, *inputs):
        for text in inputs:
            self.proc.stdin.write((text + "\n").encode())
        self.proc.stdin.flush()

    def wait_for(self, fragment, timeout=5.0):
        """Return all output lines up to and including the first one containing fragment."""
        seen = []
        deadline = time.monotonic() + timeout
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise AssertionError(f"timeout waiting for {fragment!r}; output so far: {seen!r}")
            try:
                line = self.lines.get(timeout=remaining)
            except queue.Empty:
                continue
            if line is None:
                raise AssertionError(f"client exited before {fragment!r}; output: {seen!r}")
            seen.append(line)
            self.transcript.append(line)
            if fragment in line:
                return seen


def run():
    assert CLIENT_BIN.exists(), f"build the client first (missing {CLIENT_BIN})"
    with tempfile.TemporaryDirectory() as tmp:
        workdir = Path(tmp)
        (workdir / "data").mkdir()
        (workdir / "data" / "accounts.txt").write_text(
            "leader pw 0 1000 0 1 50 0 0 0 0\n"
            "cli pw 0 1000 0 1 50 0 0 0 0\n", encoding="ascii")
        questions = workdir / "data" / "questions.txt"
        shutil.copyfile(ROOT / "data" / "questions.txt", questions)
        answers = {}
        for row in questions.read_text(encoding="utf-8").splitlines():
            if row and not row.startswith("#"):
                tier, question, answer = row.split("|")
                answers[question.strip()] = answer.strip()

        with game_server(workdir) as port:
            leader = TestClient("leader", port)
            leader.cmd("LOGIN leader pw")
            assert leader.cmd("TEAM_CREATE Alpha").startswith("201 ")

            client = ClientProcess(port)
            try:
                client.wait_for("0. Thoat")

                client.send("2", "cli", "pw")
                client.wait_for("Dang nhap thanh cong")
                print("[PASS] 1. Login through the menu")

                assert leader.cmd("TEAM_INVITE cli").startswith("200 ")
                time.sleep(0.2)
                client.send("23")
                client.wait_for("TEAM_ACCEPT_INVITE Alpha")
                print("[PASS] 2. Push notification (210) is displayed")

                client.send("9", "Alpha")
                client.wait_for("gia nhap doi 'Alpha'")
                notes_with(leader, "cli", "Alpha")
                print("[PASS] 3. Accept invite through the menu")

                client.send("7")
                out = client.wait_for("Thach dau cho duyet")
                assert any("-> 200 TEAM_INFO" in l for l in out), out
                assert any("Thanh vien (2/3): leader, cli" in l for l in out), out
                print("[PASS] 4. Multi-line formatting of TEAM_INFO")

                client.send("14", "bronze")
                out = client.wait_for("Cau hoi:")
                question = out[-1].split("Cau hoi:", 1)[1].strip()
                client.send(answers[question])
                client.wait_for("Tra loi dung! +100 coin")
                print("[PASS] 5. Chest question/answer flow")

                client.send("5", "my team")
                client.wait_for("khong duoc chua khoang trang")
                client.send("abc")
                client.wait_for("1/3 lan nhap sai")
                print("[PASS] 6. Local validation of arguments and menu choices")

                client.send("22", "no")
                client.wait_for("Da huy lenh dau hang")
                client.send("22", "yes")
                client.wait_for("409 Doi ban hien khong trong tran dau")
                print("[PASS] 6b. Surrender menu asks for confirmation before sending")

                client.send("4")
                client.wait_for("Coins: 100")
                client.send("0")
                client.wait_for("221")
                assert client.proc.wait(timeout=5) == 0
                print("[PASS] 7. STATUS and clean QUIT")
            finally:
                if client.proc.poll() is None:
                    client.proc.kill()
                leader.close()
    print("\nALL CLIENT SMOKE TESTS PASSED!")


if __name__ == "__main__":
    run()
