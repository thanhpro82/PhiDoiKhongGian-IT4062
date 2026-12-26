#!/usr/bin/env python3
"""
Full end-to-end scenario for Issue #4 (integration), on disposable data:

  A. Two teams of 3 players: REGISTER -> LOGIN -> build teams (invite and
     request/approve) -> open GOLD chests -> buy weapons & armor -> challenge
     -> fight until one team is fully destroyed -> repair ships.
  B. Abrupt disconnect mid-match (2 vs 2): other clients are told, the match
     keeps a consistent state, and the team that loses every pilot forfeits.
     Reconnecting pilots find their team intact and unlocked.
  C. Network robustness: byte-by-byte commands, an over-long line, many
     concurrent connections, and the server stays alive throughout.
"""

from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import threading
import time

from test_battle import expect, notes_with
from test_team import SERVER_BIN, TestClient


ROOT = Path(__file__).resolve().parents[1]


def start_server(workdir):
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    proc = subprocess.Popen([str(SERVER_BIN), str(port)], cwd=workdir,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    deadline = time.monotonic() + 3
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.5).close()
            return proc, port
        except OSError:
            if proc.poll() is not None or time.monotonic() >= deadline:
                raise
            time.sleep(0.05)


def load_answers():
    answers = {}
    for row in (ROOT / "data" / "questions.txt").read_text(encoding="utf-8").splitlines():
        if row and not row.startswith("#"):
            _tier, question, answer = row.split("|")
            answers[question.strip()] = answer.strip()
    return answers


def earn_gold(client, answers, times):
    for _ in range(times):
        resp = expect(client, "CHEST_OPEN GOLD", 200, "QUESTION|GOLD|2000|")
        question = resp.split("|", 3)[3]
        expect(client, f"CHEST_ANSWER {answers[question]}", 200, "+2000 coin")


def alive_ships(status_line, team):
    """Parse BATTLE_STATUS and return usernames of the team's ships with HP > 0."""
    seg = next(s for s in status_line.split(" | ") if s.startswith(f"Doi '{team}'"))
    ships = seg.split(": ", 1)[1].split("], ")
    alive = []
    for ship in ships:
        name, rest = ship.split("[", 1)
        if "DA BI HA" not in rest:
            alive.append(name)
    return alive


def scenario_full_match(port, answers):
    names_a = ["alpha1", "alpha2", "alpha3"]
    names_b = ["bravo1", "bravo2", "bravo3"]
    cl = {n: TestClient(n, port) for n in names_a + names_b}
    try:
        for n, c in cl.items():
            expect(c, f"REGISTER {n} secret", 201)
            expect(c, f"REGISTER {n} secret", 409)
            expect(c, f"LOGIN {n} wrong", 401)
            expect(c, f"LOGIN {n} secret", 200)
        print("[PASS] A1. 6 pilots registered and logged in")

        # Team Alpha via invitations, team Bravo via join requests
        a1, a2, a3 = (cl[n] for n in names_a)
        b1, b2, b3 = (cl[n] for n in names_b)
        expect(a1, "TEAM_CREATE Alpha", 201)
        for m in (a2, a3):
            expect(a1, f"TEAM_INVITE {m.name}", 200)
            expect(m, "TEAM_ACCEPT_INVITE Alpha", 200)
        expect(b1, "TEAM_CREATE Bravo", 201)
        for m in (b2, b3):
            expect(m, "TEAM_REQUEST Bravo", 200)
            expect(b1, f"TEAM_APPROVE {m.name}", 200)
        lst = expect(a1, "TEAM_LIST", 200)
        assert "Alpha (Leader: alpha1, 3/3, SAN SANG)" in lst and "Bravo (Leader: bravo1, 3/3, SAN SANG)" in lst, lst
        print("[PASS] A2. Two full 3-pilot teams (invite + request/approve)")

        for c in cl.values():
            earn_gold(c, answers, 3)
            expect(c, "STATUS", 200, "Coins: 6000")
        print("[PASS] A3. Every pilot earned 6000 coins from GOLD chests")

        for c in cl.values():
            expect(c, "SHOP_BUY ARMOR_BASIC", 200)
            expect(c, "SHOP_BUY LASER", 200)
            expect(c, "SHOP_BUY POWER", 200)
            expect(c, "SHOP_BUY MISSILE", 200)
            expect(c, "STATUS", 200, "Coins: 1900", "Armor: 500 (1/2 lop)", "PhaoLaze: 1 (10 lan ban)",
                   "TenLua: 1/4")
        print("[PASS] A4. Weapons and armor bought (laser, power, missile, basic armor)")

        expect(a1, "CHALLENGE_SEND Bravo", 200)
        notes_with(b1, "CHALLENGE", "Alpha")
        expect(b1, "CHALLENGE_ACCEPT Alpha", 200)
        for c in cl.values():
            c.drain_notifications()
        print("[PASS] A5. Challenge sent and accepted")

        # Fight: each side takes turns, every alive pilot shoots the first alive enemy
        winner = None
        rounds = 0
        while winner is None:
            rounds += 1
            assert rounds < 200, "battle did not converge"
            for side, enemy_team, enemies in (("Alpha", "Bravo", names_b), ("Bravo", "Alpha", names_a)):
                attackers = names_a if side == "Alpha" else names_b
                for name in attackers:
                    if winner:
                        break
                    st = cl[name].cmd("BATTLE_STATUS")
                    if not st.startswith("200 "):
                        break
                    if name not in alive_ships(st, side):
                        continue
                    targets = alive_ships(st, enemy_team)
                    if not targets:
                        break
                    for weapon in ("MISSILE", "LASER", "CANNON30"):
                        resp = cl[name].cmd(f"ATTACK {targets[0]} {weapon}")
                        if resp.startswith("200 "):
                            if "CHIEN THANG" in resp:
                                winner = side
                            break
                        assert resp.startswith("403 "), resp
                    else:
                        expect(cl[name], "SHOP_BUY AMMO30", 200)
        loser_names = names_b if winner == "Alpha" else names_a
        winner_names = names_a if winner == "Alpha" else names_b
        for c in cl.values():
            notes_with(c, "BATTLE_END", f"'{winner}' CHIEN THANG")
        print(f"[PASS] A6. Battle finished after {rounds} rounds: {winner} destroyed every enemy ship")

        assert "DANG DAU" not in expect(a1, "TEAM_LIST", 200)
        for n in loser_names:
            expect(cl[n], "STATUS", 200, "HP: 0/1000")
            expect(cl[n], "BATTLE_STATUS", 404)
        for n in names_a + names_b:
            resp = cl[n].cmd("SHIP_REPAIR 1000")
            assert resp.startswith("200 ") or "day HP" in resp, resp
        for n in winner_names:
            expect(cl[n], "STATUS", 200)
        expect(cl[loser_names[0]], "STATUS", 200, "HP: 1000/1000")
        print("[PASS] A7. Match released; ships repaired after battle")
    finally:
        for c in cl.values():
            c.close()


def scenario_disconnect(port):
    names = ["cx1", "cx2", "dx1", "dx2"]
    cl = {n: TestClient(n, port) for n in names}
    try:
        for n, c in cl.items():
            expect(c, f"REGISTER {n} pw", 201)
            expect(c, f"LOGIN {n} pw", 200)
        cx1, cx2, dx1, dx2 = (cl[n] for n in names)
        expect(cx1, "TEAM_CREATE Charlie", 201)
        expect(cx1, "TEAM_INVITE cx2", 200)
        expect(cx2, "TEAM_ACCEPT_INVITE Charlie", 200)
        expect(dx1, "TEAM_CREATE Delta", 201)
        expect(dx1, "TEAM_INVITE dx2", 200)
        expect(dx2, "TEAM_ACCEPT_INVITE Delta", 200)
        expect(cx1, "CHALLENGE_SEND Delta", 200)
        expect(dx1, "CHALLENGE_ACCEPT Charlie", 200)
        expect(cx1, "ATTACK dx1 CANNON30", 200)
        for c in cl.values():
            c.drain_notifications()

        # Abrupt disconnect (no QUIT) of one Charlie pilot
        cx1.sock.close()
        for c in (cx2, dx1, dx2):
            notes_with(c, "roi mang", "cx1")
        st = expect(dx2, "BATTLE_STATUS", 200, "Doi 'Charlie' (con 2/2 tau)")
        assert "cx1[HP 1000/1000, Armor 0, offline]" in st, st
        assert "dx1[HP 990/1000, Armor 0]" in st, st
        same = expect(cx2, "BATTLE_STATUS", 200)
        assert same.split(" | Vu khi")[0] == st.split(" | Vu khi")[0], (same, st)
        expect(cx2, "ATTACK dx1 CANNON30", 200, "HP 980/1000")
        notes_with(dx1, "BATTLE_HIT", "HP 980/1000")
        print("[PASS] B1. Abrupt disconnect: others notified, consistent state, match continues")

        # Offline ship can still be targeted, and the match is still locked
        expect(dx1, "ATTACK cx1 CANNON30", 200, "HP 990/1000")
        expect(cx2, "TEAM_LEAVE", 409)

        # Last Charlie pilot drops -> forfeit
        cx2.sock.close()
        for c in (dx1, dx2):
            notes_with(c, "BATTLE_END", "'Charlie' bo cuoc", "'Delta' CHIEN THANG")
        expect(dx1, "BATTLE_STATUS", 404)
        print("[PASS] B2. Whole team disconnected -> forfeit, match released")

        # Reconnect: account, team and ship state are intact
        back = TestClient("cx1-again", port)
        cl["cx1-again"] = back
        expect(back, "LOGIN cx1 pw", 200)
        # cx1 dropped while cx2 was online -> cx2 led; cx2 then dropped too. Logging back in
        # while the leader (cx2) is offline hands leadership to cx1.
        expect(back, "TEAM_INFO", 200, "Doi: Charlie", "SAN SANG", "Doi truong: cx1", "cx1, cx2")
        expect(back, "STATUS", 200, "HP: 990/1000", "Phao30mm: 1 (49 vien)")
        expect(back, "BATTLE_STATUS", 404)
        expect(back, "CHALLENGE_SEND Delta", 200)
        print("[PASS] B3. Reconnected pilot finds team & ship intact, takes over as leader, challenges again")
    finally:
        for c in cl.values():
            c.close()


def scenario_network(port, proc):
    # Byte-by-byte command
    c = TestClient("slow", port)
    for ch in b"LOGIN dx1 pw\n":
        c.sock.sendall(bytes([ch]))
        time.sleep(0.002)
    assert c.recv_line().startswith("200 ")
    # dx1 logs back in while Delta's leader (dx2) is offline -> dx1 takes over (210 push)
    notes_with(c, "dang ngoai tuyen", "'dx1' tro thanh Doi truong moi")
    # Two commands in one packet
    c.sock.sendall(b"STATUS\r\nTEAM_INFO\n")
    first = c.recv_line()
    assert first.startswith("200 STATUS"), first
    assert c.recv_line().startswith("200 TEAM_INFO")
    # Over-long line (bigger than the server buffer) must not crash the server
    c.sock.sendall(b"X" * 5000 + b"\n")
    deadline = time.monotonic() + 2
    while time.monotonic() < deadline:
        c.drain_notifications(0.1)
    expect(c, "STATUS", 200, "User: dx1")
    print("[PASS] C1. Fragmented input, pipelined commands and over-long lines")

    # Many concurrent connections
    crowd = [TestClient(f"c{i}", port) for i in range(60)]
    for i, cc in enumerate(crowd):
        expect(cc, "TEAM_LIST", 401)
    for cc in crowd[::2]:
        cc.sock.close()
    for cc in crowd[1::2]:
        expect(cc, f"REGISTER crowd{id(cc) % 100000} pw", 201)
        cc.close()
    expect(c, "TEAM_LIST", 200)
    c.close()
    assert proc.poll() is None, "server crashed"
    print("[PASS] C2. 60 concurrent connections, half dropped abruptly; server alive")


def scenario_hardening(port, proc):
    # D1. Input validation on REGISTER (persisted file must stay parseable)
    c = TestClient("val", port)
    expect(c, "REGISTER " + "u" * 32 + " pw", 400)
    expect(c, "REGISTER longpw " + "P" * 40, 400)
    expect(c, "REGISTER #hash pw", 400)
    expect(c, "REGISTER bad|name pw", 400)
    expect(c, "REGISTER ok_name-1.x pw", 201)
    print("[PASS] D1. REGISTER rejects over-long / unsafe usernames and passwords")

    # D2. Over-long line: rejected as a whole, its tail is NOT executed as a command
    c.sock.sendall(b"X" * 2047)
    time.sleep(0.2)
    c.sock.sendall(b"LOGIN ok_name-1.x pw\n")
    first = c.recv_line()
    assert first.startswith("400 ") and "qua dai" in first, first
    expect(c, "STATUS", 401)  # the LOGIN tail of the long line was not executed
    # NUL byte inside a line does not wedge the session
    c.sock.sendall(b"STATUS\x00\n")
    assert c.recv_line().startswith("400 "), "NUL line should be rejected"
    expect(c, "LOGIN ok_name-1.x pw", 200)
    # A command of exactly 2046 bytes is accepted with both LF and CRLF endings
    for ending in (b"\n", b"\r\n"):
        c.sock.sendall(b"STATUS".ljust(2046, b" ") + ending)
        line = c.recv_line()
        assert line.startswith("200 STATUS"), (ending, line)
    print("[PASS] D2. Over-long line fully discarded; NUL rejected; 2046-byte LF/CRLF lines accepted")

    # D3. Leadership goes to an ONLINE member (on TEAM_LEAVE and on disconnect)
    lead, off, on = (TestClient(n, port) for n in ("lead", "off", "on"))
    for cc, n in ((lead, "lead1"), (off, "off1"), (on, "on1")):
        expect(cc, f"REGISTER {n} pw", 201)
        expect(cc, f"LOGIN {n} pw", 200)
    expect(lead, "TEAM_CREATE Echo", 201)
    for cc, n in ((off, "off1"), (on, "on1")):
        expect(lead, f"TEAM_INVITE {n}", 200)
        expect(cc, "TEAM_ACCEPT_INVITE Echo", 200)
    off.sock.close()
    time.sleep(0.2)
    expect(lead, "TEAM_LEAVE", 200, "'on1'")
    expect(on, "TEAM_INFO", 200, "Doi truong: on1")
    expect(on, "TEAM_INVITE ok_name-1.x", 200)
    # on1 (leader) disconnects while off1 is back online -> off1 becomes leader
    off2 = TestClient("off2", port)
    expect(off2, "LOGIN off1 pw", 200)
    on.sock.close()
    notes_with(off2, "roi mang", "'off1' tro thanh Doi truong moi")
    expect(off2, "TEAM_INVITE lead1", 200)
    # Whole team offline: the last leader (off1) keeps the title; the first member to log
    # back in while the leader is still offline takes over.
    off2.sock.close()
    time.sleep(0.2)
    on2 = TestClient("on2", port)
    expect(on2, "LOGIN on1 pw", 200)
    expect(on2, "TEAM_INFO", 200, "Doi truong: on1")
    expect(on2, "TEAM_INVITE ok_name-1.x", 409)  # already invited earlier -> 409, not 403
    on2.close()
    print("[PASS] D3. Leadership handed to an online member (leave, disconnect, re-login)")

    # D4. TEAM_LIST is complete even with many long-named teams
    crowd = []
    for i in range(45):
        cc = TestClient(f"t{i}", port)
        name = f"cap{i:02d}" + "x" * 26
        expect(cc, f"REGISTER {name} pw", 201)
        expect(cc, f"LOGIN {name} pw", 200)
        expect(cc, f"TEAM_CREATE team{i:02d}" + "y" * 25, 201)
        crowd.append(cc)
    lst = expect(c, "TEAM_LIST", 200)
    count = int(lst.split("(", 1)[1].split(" ", 1)[0])
    entries = lst.split(" | ")[1:]
    assert count == len(entries) >= 45, (count, len(entries))
    assert entries[-1].endswith(")"), entries[-1]
    for cc in crowd:
        cc.close()
    print(f"[PASS] D4. TEAM_LIST lists all {count} teams ({len(lst)} bytes)")

    # D5. A client that never reads cannot freeze the server
    stall = socket.socket()
    stall.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    stall.connect(("127.0.0.1", port))
    stall.setblocking(False)
    payload = b"TEAM_LIST\n" * 2000
    deadline = time.monotonic() + 8
    sent = 0
    while time.monotonic() < deadline:
        try:
            sent += stall.send(payload)
        except BlockingIOError:
            time.sleep(0.05)
        except OSError:
            break  # server already dropped the stalled client
    t0 = time.monotonic()
    probe = TestClient("after-stall", port)  # must get its 220 welcome promptly
    expect(probe, "TEAM_LIST", 401)
    assert time.monotonic() - t0 < 3, "server was frozen by a non-reading client"
    stall.close()
    probe.close()

    # D6. A client that reads slowly (trickle) cannot add seconds of latency for others
    slow = socket.socket()
    slow.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    slow.connect(("127.0.0.1", port))
    stop = threading.Event()

    def trickle():
        slow.settimeout(0.05)
        while not stop.is_set():
            try:
                slow.sendall(b"X\n" * 1023)
            except OSError:
                return
            end = time.monotonic() + 0.3
            while time.monotonic() < end and not stop.is_set():
                try:
                    if not slow.recv(4096):
                        return
                except socket.timeout:
                    pass
                except OSError:
                    return
                time.sleep(0.3)

    worker = threading.Thread(target=trickle, daemon=True)
    worker.start()
    time.sleep(1.0)
    latencies = []
    for _ in range(6):
        t0 = time.monotonic()
        expect(c, "STATUS", 200)
        latencies.append(time.monotonic() - t0)
        time.sleep(0.3)
    stop.set()
    worker.join(timeout=5)
    slow.close()
    assert max(latencies) < 1.5, f"slow reader delayed other players: {latencies}"
    print(f"[PASS] D5a. Slow-reading client: max latency for others {max(latencies)*1000:.0f} ms")

    for cc in (c, lead):
        cc.close()
    assert proc.poll() is None, "server crashed"
    print(f"[PASS] D5b. Non-reading client ({sent // 1024} KB pushed) dropped; server stays responsive")


def run():
    answers = load_answers()
    with tempfile.TemporaryDirectory() as tmp:
        workdir = Path(tmp)
        (workdir / "data").mkdir()
        shutil.copyfile(ROOT / "data" / "questions.txt", workdir / "data" / "questions.txt")
        proc, port = start_server(workdir)
        try:
            scenario_full_match(port, answers)
            scenario_disconnect(port)
            scenario_network(port, proc)
            scenario_hardening(port, proc)
            assert proc.poll() is None, "server crashed"
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
    print("\nALL END-TO-END INTEGRATION TESTS PASSED!")


if __name__ == "__main__":
    run()
