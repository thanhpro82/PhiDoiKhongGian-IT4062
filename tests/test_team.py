#!/usr/bin/env python3
"""
Automated end-to-end test suite for Team module (Issues #5 & #6).
Tests all 9 commands:
  TEAM_CREATE, TEAM_LIST, TEAM_INFO, TEAM_LEAVE,
  TEAM_INVITE, TEAM_ACCEPT_INVITE, TEAM_REQUEST, TEAM_APPROVE, TEAM_KICK
including push notifications (210) and edge cases.
"""

import os
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time

PORT = 5599
SERVER_BIN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                          "server.exe" if os.name == "nt" else "server")


class TestClient:
    def __init__(self, name: str, port: int = PORT):
        self.name = name
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
        self.buf = b""
        welcome = self.recv_line()
        assert welcome.startswith("220 "), f"[{name}] Expected 220 welcome, got: {welcome!r}"

    def recv_line(self, timeout: float = 2.0) -> str:
        self.sock.settimeout(timeout)
        while b"\n" not in self.buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise RuntimeError(f"[{self.name}] Server closed connection unexpectedly")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode("utf-8", errors="replace").rstrip("\r")

    def drain_notifications(self, wait: float = 0.08):
        notes = []
        end = time.time() + wait
        while True:
            if b"\n" in self.buf:
                line = self.recv_line(timeout=0.1)
                notes.append(line)
                continue
            rem = end - time.time()
            if rem <= 0:
                break
            r, _, _ = select.select([self.sock], [], [], rem)
            if not r:
                break
            chunk = self.sock.recv(4096)
            if not chunk:
                break
            self.buf += chunk
        return notes

    def cmd(self, text: str) -> str:
        self.sock.sendall((text + "\n").encode("utf-8"))
        while True:
            line = self.recv_line()
            if line.startswith("210 "):
                # Ignore stray push notifications when waiting for direct response
                continue
            return line

    def close(self):
        try:
            self.sock.sendall(b"QUIT\n")
        except OSError:
            pass
        self.sock.close()


def assert_code(resp: str, expected_code: str, ctx: str):
    assert resp.startswith(expected_code + " "), f"{ctx}: expected {expected_code}, got {resp!r}"


def run_tests():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    # Chay server tren ban sao tam cua data/ va cong ngau nhien de khong dung toi du lieu repo
    workdir = tempfile.mkdtemp(prefix="pdkg_team_")
    shutil.copytree(os.path.join(repo_root, "data"), os.path.join(workdir, "data"))
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    proc = subprocess.Popen(
        [SERVER_BIN, str(port)],
        cwd=workdir,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    for _ in range(200):
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.1).close()
            break
        except OSError:
            time.sleep(0.05)
    assert proc.poll() is None, "Server failed to start!"

    clients = []
    try:
        c1 = TestClient("pilot1", port)
        c2 = TestClient("pilot2", port)
        c3 = TestClient("pilot3", port)
        c4 = TestClient("pilot4", port)
        clients = [c1, c2, c3, c4]

        # 1. Unauthenticated checks (401)
        for unauth_cmd in [
            "TEAM_CREATE Alpha",
            "TEAM_LIST",
            "TEAM_INFO",
            "TEAM_INVITE pilot2",
            "TEAM_ACCEPT_INVITE Alpha",
            "TEAM_REQUEST Alpha",
            "TEAM_APPROVE pilot2",
            "TEAM_KICK pilot2",
            "TEAM_LEAVE",
        ]:
            assert_code(c1.cmd(unauth_cmd), "401", f"Unauth {unauth_cmd}")
        print("[PASS] 1. Unauthenticated 401 checks")

        # Login 4 pilots
        for c, user in [(c1, "pilot1"), (c2, "pilot2"), (c3, "pilot3"), (c4, "pilot4")]:
            assert_code(c.cmd(f"LOGIN {user} 123456"), "200", f"Login {user}")

        # 2. Empty TEAM_LIST & TEAM_INFO / TEAM_LEAVE without team
        resp = c1.cmd("TEAM_LIST")
        assert_code(resp, "200", "Empty TEAM_LIST")
        assert "chua co doi" in resp, resp
        assert_code(c1.cmd("TEAM_INFO"), "404", "TEAM_INFO without team")
        assert_code(c1.cmd("TEAM_LEAVE"), "404", "TEAM_LEAVE without team")
        print("[PASS] 2. Empty TEAM_LIST & no-team 404 checks")

        # 3. TEAM_CREATE validation & lifecycle
        assert_code(c1.cmd("TEAM_CREATE"), "400", "TEAM_CREATE missing arg")
        assert_code(c1.cmd("TEAM_CREATE " + "A" * 35), "400", "TEAM_CREATE too long")
        assert_code(c1.cmd("TEAM_CREATE Alpha"), "201", "TEAM_CREATE Alpha")
        assert_code(c1.cmd("TEAM_CREATE Beta"), "409", "TEAM_CREATE while already in team")
        assert_code(c2.cmd("TEAM_CREATE Alpha"), "409", "TEAM_CREATE duplicate name")

        lst = c1.cmd("TEAM_LIST")
        assert_code(lst, "200", "TEAM_LIST with Alpha")
        assert "Alpha (Leader: pilot1, 1/3, SAN SANG)" in lst, lst

        info = c1.cmd("TEAM_INFO")
        assert_code(info, "200", "TEAM_INFO Alpha")
        assert "Doi: Alpha" in info and "Doi truong: pilot1" in info and "Thanh vien (1/3): pilot1" in info, info
        print("[PASS] 3. TEAM_CREATE, TEAM_LIST, TEAM_INFO checks")

        # 4. TEAM_INVITE & TEAM_ACCEPT_INVITE + 210 push notifications
        assert_code(c1.cmd("TEAM_INVITE"), "400", "TEAM_INVITE missing arg")
        assert_code(c1.cmd("TEAM_INVITE pilot1"), "400", "TEAM_INVITE self")
        assert_code(c1.cmd("TEAM_INVITE nobody999"), "404", "TEAM_INVITE nonexistent")
        assert_code(c1.cmd("TEAM_INVITE pilot2"), "200", "TEAM_INVITE pilot2")
        assert_code(c1.cmd("TEAM_INVITE pilot2"), "409", "TEAM_INVITE duplicate")

        notes_p2 = c2.drain_notifications()
        assert any(n.startswith("210 ") and "Alpha" in n and "pilot1" in n for n in notes_p2), notes_p2

        assert_code(c3.cmd("TEAM_ACCEPT_INVITE Alpha"), "404", "Accept without invite")
        assert_code(c2.cmd("TEAM_REQUEST Alpha"), "200", "p2 also requests Alpha to test cleanup")
        c1.drain_notifications()

        assert_code(c2.cmd("TEAM_ACCEPT_INVITE Alpha"), "200", "p2 accepts invite")
        notes_p1 = c1.drain_notifications()
        assert any(n.startswith("210 ") and "pilot2" in n and "Alpha" in n for n in notes_p1), notes_p1

        info = c1.cmd("TEAM_INFO")
        assert "Thanh vien (2/3): pilot1, pilot2" in info, info
        assert "Loi moi da gui: Khong co" in info, info
        assert "Xin gia nhap: Khong co" in info, info
        print("[PASS] 4. TEAM_INVITE, TEAM_ACCEPT_INVITE & 210 push checks")

        # 5. Non-leader permission checks (403)
        assert_code(c2.cmd("TEAM_INVITE pilot3"), "403", "Non-leader TEAM_INVITE")
        assert_code(c2.cmd("TEAM_APPROVE pilot3"), "403", "Non-leader TEAM_APPROVE")
        assert_code(c2.cmd("TEAM_KICK pilot1"), "403", "Non-leader TEAM_KICK")
        print("[PASS] 5. Non-leader 403 permission checks")

        # 6. TEAM_REQUEST & TEAM_APPROVE + 3-member cap
        assert_code(c3.cmd("TEAM_REQUEST NoSuchTeam"), "404", "Request nonexistent team")
        assert_code(c3.cmd("TEAM_REQUEST Alpha"), "200", "p3 requests Alpha")
        assert_code(c3.cmd("TEAM_REQUEST Alpha"), "409", "p3 duplicate request")

        notes_p1 = c1.drain_notifications()
        assert any(n.startswith("210 ") and "pilot3" in n and "TEAM_APPROVE pilot3" in n for n in notes_p1), notes_p1

        assert_code(c1.cmd("TEAM_APPROVE pilot4"), "404", "Approve non-requested user")
        assert_code(c1.cmd("TEAM_APPROVE pilot3"), "200", "Approve pilot3")

        notes_p3 = c3.drain_notifications()
        assert any(n.startswith("210 ") and "Alpha" in n for n in notes_p3), notes_p3
        notes_p2 = c2.drain_notifications()
        assert any(n.startswith("210 ") and "pilot3" in n for n in notes_p2), notes_p2

        # Team full (3/3)
        assert_code(c1.cmd("TEAM_INVITE pilot4"), "409", "Invite when team full")
        assert_code(c4.cmd("TEAM_REQUEST Alpha"), "409", "Request when team full")
        print("[PASS] 6. TEAM_REQUEST, TEAM_APPROVE & 3/3 full cap checks")

        # 7. TEAM_KICK & edge cases
        assert_code(c1.cmd("TEAM_KICK pilot1"), "400", "Leader self-kick")
        assert_code(c1.cmd("TEAM_KICK pilot4"), "404", "Kick non-member")
        assert_code(c1.cmd("TEAM_KICK pilot3"), "200", "Kick pilot3")

        notes_p3 = c3.drain_notifications()
        assert any(n.startswith("210 ") and "xoa khoi doi" in n for n in notes_p3), notes_p3
        notes_p2 = c2.drain_notifications()
        assert any(n.startswith("210 ") and "pilot3" in n for n in notes_p2), notes_p2
        assert_code(c3.cmd("TEAM_INFO"), "404", "Kicked user TEAM_INFO -> 404")
        print("[PASS] 7. TEAM_KICK & 210 notification checks")

        # 8. Cross-team pending invite/request cleanup on join
        assert_code(c3.cmd("TEAM_CREATE Beta"), "201", "p3 creates Beta")
        assert_code(c1.cmd("TEAM_INVITE pilot4"), "200", "Alpha invites p4")
        assert_code(c3.cmd("TEAM_INVITE pilot4"), "200", "Beta invites p4")
        assert_code(c4.cmd("TEAM_REQUEST Beta"), "200", "p4 requests Beta")
        c4.drain_notifications()
        c3.drain_notifications()

        assert_code(c4.cmd("TEAM_ACCEPT_INVITE Alpha"), "200", "p4 joins Alpha")
        c1.drain_notifications()
        c2.drain_notifications()

        beta_info = c3.cmd("TEAM_INFO")
        assert "Loi moi da gui: Khong co" in beta_info, beta_info
        assert "Xin gia nhap: Khong co" in beta_info, beta_info
        print("[PASS] 8. Cross-team pending invite/request cleanup checks")

        # 9. TEAM_LEAVE: normal member, leader transfer, and disband
        assert_code(c4.cmd("TEAM_LEAVE"), "200", "p4 leaves Alpha")
        assert any("pilot4" in n for n in c1.drain_notifications())
        assert any("pilot4" in n for n in c2.drain_notifications())

        resp = c1.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Leader p1 leaves Alpha")
        assert "pilot2" in resp, resp
        notes_p2 = c2.drain_notifications()
        assert any(n.startswith("210 ") and "pilot2" in n and "Doi truong moi" in n for n in notes_p2), notes_p2

        # Verify pilot2 is now leader and can invite
        assert_code(c2.cmd("TEAM_INVITE pilot4"), "200", "New leader p2 invites p4")
        c4.drain_notifications()

        # Last member leaves -> disband
        resp = c2.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Last member p2 leaves Alpha")
        assert "giai tan" in resp, resp

        lst = c3.cmd("TEAM_LIST")
        assert "Alpha" not in lst and "Beta" in lst, lst

        resp = c3.cmd("TEAM_LEAVE")
        assert_code(resp, "200", "Last member p3 leaves Beta")
        assert "giai tan" in resp, resp

        lst = c1.cmd("TEAM_LIST")
        assert "chua co doi" in lst, lst
        print("[PASS] 9. TEAM_LEAVE (member leave, leader transfer, disband) checks")

        print("\nALL TEAM END-TO-END TESTS PASSED!")
    finally:
        for c in clients:
            c.close()
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=3)
        shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    run_tests()
