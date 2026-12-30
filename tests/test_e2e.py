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

from functools import partial
import select
import socket
import threading
import time
from concurrent.futures import ThreadPoolExecutor

from harness import (ANSWER_LIMIT, PASSWORD_LIMIT, ROOT, TestClient, all_at_once, expect, notes_with, run_parts, start_server, stop,
                     workspace)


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
        for command, code in (("REGISTER {} secret", 201), ("REGISTER {} secret", 409),
                              ("LOGIN {} wrong", 401), ("LOGIN {} secret", 200)):
            all_at_once(cl.values(), command, code)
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
        assert "Alpha (Leader: alpha1, 3/3, DANG RANH)" in lst and "Bravo (Leader: bravo1, 3/3, DANG RANH)" in lst, lst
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
            expect(c, "STATUS", 200, "Coins: 3200", "Armor: 500 (1/2 lop)", "PhaoLaze: 1 (10 lan ban)",
                   "TenLua: 1/4")
        print("[PASS] A4. Weapons and armor bought (laser, power, missile, basic armor)")

        expect(a1, "CHALLENGE_SEND Bravo", 200)
        notes_with(b1, "CHALLENGE", "Alpha")
        for pilot in cl.values():
            expect(pilot, "TEAM_READY 1", 200)
        expect(b1, "CHALLENGE_ACCEPT Alpha", 200)
        for c in cl.values():
            c.drain_notifications()
        print("[PASS] A5. Challenge sent and accepted")

        # Follow the server's active pilot, attacking once on each turn.
        winner = None
        rounds = 0
        while winner is None:
            rounds += 1
            assert rounds < 200, "battle did not converge"
            st = expect(a1, "BATTLE_STATUS", 200)
            name = st.split(" | TURN ")[1].split()[1]
            side, enemy_team = ("Alpha", "Bravo") if name in names_a else ("Bravo", "Alpha")
            targets = alive_ships(st, enemy_team)
            assert targets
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
        all_at_once(cl.values(), "REGISTER {} pw", 201)
        all_at_once(cl.values(), "LOGIN {} pw", 200)
        cx1, cx2, dx1, dx2 = (cl[n] for n in names)
        expect(cx1, "TEAM_CREATE Charlie", 201)
        expect(cx1, "TEAM_INVITE cx2", 200)
        expect(cx2, "TEAM_ACCEPT_INVITE Charlie", 200)
        expect(dx1, "TEAM_CREATE Delta", 201)
        expect(dx1, "TEAM_INVITE dx2", 200)
        expect(dx2, "TEAM_ACCEPT_INVITE Delta", 200)
        expect(cx1, "CHALLENGE_SEND Delta", 200)
        for pilot in (cx1, cx2, dx1, dx2):
            expect(pilot, "TEAM_READY 1", 200)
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
        assert "dx1[HP 800/1000, Armor 0]" in st, st
        same = expect(cx2, "BATTLE_STATUS", 200)
        assert same.split(" | Vu khi")[0] == st.split(" | Vu khi")[0], (same, st)
        expect(dx1, "BATTLE_PASS", 200)
        expect(cx2, "ATTACK dx1 CANNON30", 200, "HP 600/1000")
        notes_with(dx1, "BATTLE_HIT", "HP 600/1000")
        print("[PASS] B1. Abrupt disconnect: others notified, consistent state, match continues")

        # Offline ship can still be targeted, and the match is still locked
        expect(dx2, "ATTACK cx1 CANNON30", 200, "HP 800/1000")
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
        expect(back, "TEAM_INFO", 200, "Doi: Charlie", "DANG RANH", "Doi truong: cx1", "cx1, cx2")
        expect(back, "STATUS", 200, "HP: 800/1000", "Phao30mm: 1 (49 vien)")
        expect(back, "BATTLE_STATUS", 404)
        expect(back, "CHALLENGE_SEND Delta", 200)
        print("[PASS] B3. Reconnected pilot finds team & ship intact, takes over as leader, challenges again")

        # scenario_network expects dx2 to lead Delta while both pilots are away
        dx1.sock.close()
        notes_with(dx2, "'dx1' da roi mang", "'dx2' tro thanh Doi truong moi")
    finally:
        for c in cl.values():
            c.close()


def scenario_network(port, proc):
    # Byte-by-byte command
    c = TestClient("slow", port)
    for ch in b"LOGIN dx1 pw\n":
        c.sock.sendall(bytes([ch]))
        time.sleep(0.002)
    assert c.recv_line(PASSWORD_LIMIT).startswith("200 ")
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
    # No more input is not a goodbye: what was asked before is still carried out and answered
    half = TestClient("half", port)
    half.sock.sendall(b"REGISTER half pw\nLOGIN half pw\n" + b"SERVICES\n" * 70 + b"STATUS\nQUIT\n")
    half.sock.shutdown(socket.SHUT_WR)
    answers = [half.recv_line(PASSWORD_LIMIT)[:3] for _ in range(74)]
    assert answers == ["201"] + ["200"] * 72 + ["221"], answers
    print("[PASS] C1. Fragmented input, pipelined commands, over-long lines, a client that closes its sending side")

    # Many concurrent connections
    crowd = [TestClient(f"c{i}", port) for i in range(60)]
    for i, cc in enumerate(crowd):
        expect(cc, "TEAM_LIST", 401)
    for cc in crowd[::2]:
        cc.sock.close()

    def register(cc):
        expect(cc, f"REGISTER crowd-{cc.name} pw", 201)
        cc.close()

    with ThreadPoolExecutor(30) as pool:     # all of them at the same moment
        list(pool.map(register, crowd[1::2]))
    expect(c, "TEAM_LIST", 200)
    c.close()
    assert proc.poll() is None, "server crashed"
    print("[PASS] C2. 60 concurrent connections, half dropped abruptly; server alive")


def scenario_full(port, proc):
    # C3. All 128 places are taken: a new guest gets the place of the oldest guest that is not on this computer
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.connect(("192.0.2.1", 9))         # nothing is sent: this only asks which address would be used
        except OSError:
            return print("[SKIP] C3. This computer has no network address")
        outside = probe.getsockname()[0]

    def dial(address):
        sock = socket.create_connection((address, port), ANSWER_LIMIT)
        try:
            return sock, sock.recv(100)
        except ConnectionError:
            return sock, b""

    crowd = [dial("127.0.0.1") for _ in range(120)] + [dial(outside) for _ in range(8)]
    assert all(hello.startswith(b"220 ") for _, hello in crowd)
    assert dial(outside)[1].startswith(b"220 "), "a full server turned a new guest away"
    gone = [i for i, (sock, _) in enumerate(crowd) if select.select([sock], [], [], 0.01)[0]]
    assert gone == [120], gone
    services = [dial("127.0.0.1") for _ in range(8)]        # they push the other guests out and are never pushed out
    assert all(hello.startswith(b"220 ") for _, hello in services) and dial("127.0.0.1")[1] == b""
    print("[PASS] C3. A full server gives the place of the oldest guest away")


def scenario_hardening(port, proc):
    # D1. Input validation on REGISTER (persisted file must stay parseable)
    c = TestClient("val", port)
    expect(c, "REGISTER " + "u" * 32 + " pw", 400)
    expect(c, "REGISTER longpw " + "P" * 40, 400)
    expect(c, "REGISTER #hash pw", 400)
    expect(c, "REGISTER bad|name pw", 400)
    expect(c, "REGISTER spacy my secret", 400, "khong chua khoang trang")       # not silently cut to "my"
    expect(c, "LOGIN spacy my", 401)
    expect(c, "S3cret-in-the-wrong-place", 400)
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
    # A command may take 2047 bytes, a carriage return included
    for command, answer in ((b"STATUS".ljust(2047), "200 STATUS"), (b"STATUS".ljust(2046) + b"\r", "200 STATUS"),
                            (b"STATUS".ljust(2048), "400 Dong lenh qua dai")):
        c.sock.sendall(command + b"\n")
        line = c.recv_line()
        assert line.startswith(answer), (len(command), line)
    print("[PASS] D2. Over-long line fully discarded; NUL rejected; lines of 2047 bytes accepted")

    # D3. Leadership goes to an ONLINE member (on TEAM_LEAVE and on disconnect)
    lead, off, on = squad = [TestClient(n, port) for n in ("lead1", "off1", "on1")]
    all_at_once(squad, "REGISTER {} pw", 201)
    all_at_once(squad, "LOGIN {} pw", 200)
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

    for cc in (c, lead):
        cc.close()


def signed_in(port, name):
    client = TestClient(name, port)
    expect(client, f"REGISTER {name} pw", 201)
    expect(client, f"LOGIN {name} pw", 200)
    return client


def scenario_crowd(port, proc):
    # D4. TEAM_LIST is complete even when all 64 places are taken by long-named teams. The accounts are
    # created through parallel connections: the server hashes passwords on worker threads.
    squads = [f"team{i:02d}" + "y" * 25 for i in range(64)]

    def founder(squad):
        client = signed_in(port, "cap" + squad[4:])
        expect(client, f"TEAM_CREATE {squad}", 201)
        return client

    with ThreadPoolExecutor(8) as pool:
        crowd = list(pool.map(founder, squads))
    c = signed_in(port, "viewer")
    lst = expect(c, "TEAM_LIST", 200)
    count = int(lst.split("(", 1)[1].split(" ", 1)[0])
    entries = lst.split(" | ")[1:]
    assert count == len(entries) == 64, (count, len(entries))
    assert entries[-1].endswith(")"), entries[-1]
    print(f"[PASS] D4. TEAM_LIST lists all {count} teams ({len(lst)} bytes)")

    # A squad gives up its place only when nobody of it is online or may still come back
    expect(c, "TEAM_CREATE Late", 409)
    expect(crowd[0], "SESSION", 200)
    crowd[0].vanish()               # may come back for 30 seconds
    for leaver in crowd[1:3]:
        expect(leaver, "QUIT", 221)
        leaver.close()
    deadline = time.monotonic() + 3
    while not c.cmd("TEAM_CREATE Late").startswith("201 "):
        assert time.monotonic() < deadline, "the place of an abandoned squad was not reused"
    names = [entry.split(" ")[0] for entry in expect(c, "TEAM_LIST", 200).split(" | ")[1:]]
    lost, = set(squads) - set(names)
    assert lost in squads[1:3] and len(names) == 64 and "Late" in names, (lost, names)
    back = TestClient("cap" + lost[4:], port)
    expect(back, f"LOGIN {back.name} pw", 200)
    expect(back, "TEAM_INFO", 404)
    for cc in crowd + [c, back]:
        cc.close()
    print("[PASS] D4b. When all places are taken, the oldest abandoned squad makes room")


def scenario_stall(port, proc):
    c = signed_in(port, "probe")

    # D5. A client that never reads cannot freeze the server
    stall = socket.socket()
    stall.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    stall.connect(("127.0.0.1", port))
    stall.setblocking(False)
    payload = b"TEAM_LIST\n" * 2000
    deadline = time.monotonic() + 25    # SEND_STALL_MS is 10 s
    sent, dropped = 0, False
    while not dropped and time.monotonic() < deadline:
        try:
            sent += stall.send(payload)
        except BlockingIOError:
            time.sleep(0.05)
        except OSError:
            dropped = True      # reset by the server
    assert dropped, "a client that never reads kept its connection"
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
    enough = threading.Event()

    def trickle():
        slow.settimeout(0.05)
        while not enough.is_set():
            try:
                slow.sendall(b"X\n" * 1023)
            except OSError:
                return
            end = time.monotonic() + 0.3
            while time.monotonic() < end and not enough.is_set():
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
    enough.set()
    worker.join(timeout=5)
    slow.close()
    assert max(latencies) < 1.5, f"slow reader delayed other players: {latencies}"
    print(f"[PASS] D5a. Slow-reading client: max latency for others {max(latencies)*1000:.0f} ms")

    c.close()
    assert proc.poll() is None, "server crashed"
    print(f"[PASS] D5b. Non-reading client ({sent // 1024} KB pushed) dropped; server stays responsive")


def part_full_match(port, proc):
    scenario_full_match(port, load_answers())


def part_network(port, proc):
    scenario_disconnect(port)       # leaves the pilots that scenario_network logs back in
    scenario_network(port, proc)


PARTS = {"full-match": part_full_match, "network": part_network, "hardening": scenario_hardening, "full": scenario_full,
         "crowd": scenario_crowd, "stall": scenario_stall}


def run_part(name):
    with workspace() as workdir:
        proc, port = start_server(workdir)
        try:
            PARTS[name](port, proc)
            assert proc.poll() is None, "server crashed"
        finally:
            stop(proc)


if __name__ == "__main__":
    run_parts(__file__, {name: partial(run_part, name) for name in PARTS}, "ALL END-TO-END INTEGRATION TESTS PASSED!")
