#!/usr/bin/env python3
"""Losing and regaining a connection (#15), and signing in from many windows at once (#16)."""

from concurrent.futures import ThreadPoolExecutor
import re
import time

from harness import (FAST_SERVER_BIN, TestClient, account, expect, form_squads, game_server, no_notes, notes_with,
                     run_parts, ship, sign_in, start_match, timers, workspace)

FAST = {name: value / 1000 for name, value in timers(fast=True).items()}


def ticket(client):
    return expect(client, "SESSION", 200).split()[2]


def kinds(client):
    return [row.split()[2] for row in expect(client, "BATTLE_LOG", 200).split(" | ")[1:]]


def resume(port, key, name, retry=0.0):
    """What the clients do after a lost connection: try the ticket until the server accepts it."""
    deadline = time.monotonic() + retry
    while True:
        client = TestClient(name, port)
        reply = client.cmd("RESUME " + key)
        if reply.startswith("200 SESSION "):
            return client, reply.split()[2]
        client.close()
        assert reply.startswith("409 ") and time.monotonic() < deadline, reply      # still believed to be connected
        time.sleep(0.1)


# --------------------------------------------------------------------------- tickets

def tickets():
    with workspace(account("ann") + account("bob")) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, bob = sign_in(port, "ann", "bob")
        for bad in ("", "x" * 48, "0" * 48):
            expect(TestClient("thief", port), "RESUME " + bad, 401)
        key = ticket(ann)
        expect(ann, "RESUME " + key, 409)

        # A healthy session cannot be taken over, even with its ticket
        expect(TestClient("thief", port), "RESUME " + key, 409)
        expect(ann, "STATUS", 200)

        # The cable is pulled: no FIN arrives, only silence. A client that sends PING is known to be gone
        # after HEARTBEAT_MS x 2/5 and its owner gets the seat back although the old socket is still open.
        silent_since = time.monotonic()
        expect(ann, "PING", 200, "PONG")
        expect(TestClient("thief", port), "RESUME " + key, 409)
        back, fresh = resume(port, key, "ann", retry=FAST["HEARTBEAT_MS"])
        waited = time.monotonic() - silent_since
        assert 0.35 * FAST["HEARTBEAT_MS"] <= waited < 0.8 * FAST["HEARTBEAT_MS"], waited
        expect(back, "STATUS", 200, "User: ann")
        try:
            assert ann.recv_line(timeout=2) is None
        except (RuntimeError, OSError):
            pass        # the dead connection is closed
        no_notes(bob, "roi mang")

        # An old ticket is worthless once the new one has been used
        back.vanish()
        time.sleep(0.1)
        expect(TestClient("thief", port), "RESUME " + key, 401)

        # The reply to RESUME is lost on the way: the client only knows the ticket it sent
        lost = TestClient("ann", port)
        lost.sock.sendall(f"RESUME {fresh}\n".encode())
        time.sleep(0.2)
        lost.vanish()
        time.sleep(0.1)
        again, newest = resume(port, fresh, "ann", retry=1)
        expect(again, "STATUS", 200, "User: ann")       # the first command proves that the new ticket arrived
        again.vanish()
        time.sleep(0.1)
        expect(TestClient("thief", port), "RESUME " + fresh, 401)
        last, _ = resume(port, newest, "ann")

        # QUIT and LOGOUT give the seat up at once
        key = ticket(last)
        expect(last, "LOGOUT", 200)
        expect(last, "RESUME " + key, 401)
        key = ticket(bob)
        bob.close()
        time.sleep(0.1)
        expect(last, "RESUME " + key, 401)

        # A client that announced itself with PING and then stays silent is disconnected
        quiet, = sign_in(port, "bob")
        expect(quiet, "PING", 200)
        start = time.monotonic()
        try:
            quiet.recv_line(timeout=3 * FAST["HEARTBEAT_MS"])
            raise AssertionError("the silent client is still connected")
        except (RuntimeError, OSError) as error:
            assert not isinstance(error, TimeoutError), "the silent client is still connected"
        assert 0.8 * FAST["HEARTBEAT_MS"] < time.monotonic() - start < 2 * FAST["HEARTBEAT_MS"]
        print("[PASS] Tickets: one use, no theft from a live session, lost replies and pulled cables survive")


# --------------------------------------------------------------------------- matches

def match():
    turn = FAST["BATTLE_TURN_MS"]
    rows = "".join(account(n, missiles=2) for n in ("ann", "ada", "bob", "ben"))
    with workspace(rows) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, bob = sign_in(port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        keys = {"ann": ticket(ann), "bob": ticket(bob)}

        # ann drops out during her own turn: bob gets no extra shots, the turn waits for her
        ann.vanish()
        bob.wait_note("BATTLE | Phi cong 'ann'", "da roi mang")
        expect(bob, "ATTACK ann CANNON30", 409)
        ann, keys["ann"] = resume(port, keys["ann"], "ann")
        bob.wait_note("BATTLE | Phi cong 'ann'", "da ket noi lai")
        assert expect(ann, "ATTACK bob CANNON30 1", 200)
        expect(bob, "BATTLE_PASS", 200)
        assert kinds(bob)[:2] == ["OFFLINE", "ONLINE"]

        # Both are away longer than a turn: turns run out one by one, and the server does not spin
        ann.vanish()
        bob.vanish()
        time.sleep(1.5 * turn)
        ann, keys["ann"] = resume(port, keys["ann"], "ann")
        bob, keys["bob"] = resume(port, keys["bob"], "bob")
        row = expect(ann, "BATTLE_STATUS UI", 200)
        number = int(re.search(r"TURN (\d+)", row)[1])
        assert " bob 800 0 " in row and 4 <= number <= 5, row
        assert len(kinds(ann)) <= 12, kinds(ann)

        # ann stays away. Her turns time out, bob keeps shooting; the match ends while she is gone.
        ann.vanish()
        shots = 0
        deadline = time.monotonic() + 1.8
        while time.monotonic() < deadline and shots < 2:
            shots += bob.cmd("ATTACK ann MISSILE").startswith("200 ")
            time.sleep(0.02)
        assert shots == 2, "the rival must be able to win against an absent pilot"
        assert " bob 1 " not in expect(bob, "STATS", 200)
        back, _ = resume(port, keys["ann"], "ann")
        result = back.wait_note("BATTLE_RESULT 1 ")
        assert " VICTORY Blue Red Blue " in result, result
        expect(back, "BATTLE_STATUS", 404)
        assert ship(root, "bob")["coins"] == 1000
        print("[PASS] No free shots at a reconnecting pilot; the result is delivered after the return")

        # Nobody returns in time: forfeit. Both squads gone: the match is cancelled and nobody is paid.
        expect(back, "SHIP_REPAIR 1000", 403)
        for client in (back, bob):
            expect(client, "LOGOUT", 200)
        ada, ben = sign_in(port, "ada", "ben")
        form_squads(("Gold", [ada]), ("Gray", [ben]))
        start_match(("Gold", [ada]), ("Gray", [ben]))
        ticket(ada)
        ticket(ben)
        started = time.monotonic()
        ada.vanish()
        ben.vanish()
        time.sleep(FAST["RECOVERY_MS"] + 0.6)
        viewer = TestClient("viewer", port)
        newest = expect(viewer, "HISTORY 1 *", 200).split(" | ")[1].split()
        assert newest[:1] == ["2"] and newest[4:6] == ["CANCELLED", "-"], newest
        assert abs(int(newest[2]) / 1000 - FAST["RECOVERY_MS"]) < 0.5, (newest, time.monotonic() - started)
        assert ship(root, "ada")["coins"] == ship(root, "ben")["coins"] == 0
        print("[PASS] When both squads stay away the match is cancelled at the deadline")

        # ada leaves for good while ben is only cut off: the clock now waits for ben, and viewers are told
        ada, ben = sign_in(port, "ada", "ben")
        start_match(("Gold", [ada]), ("Gray", [ben]))
        key = ticket(ben)
        expect(viewer, "WATCH 1", 200)
        viewer.wait_note("FEED 3 STATE")
        ben.vanish()
        ada.wait_note("BATTLE | Phi cong 'ben'", "da roi mang")
        expect(ada, "LOGOUT", 200)
        left = int(viewer.wait_note("FEED 3 STATE").split(" TURN 1 ada ")[1].split()[0]) / 1000
        assert 0.8 * FAST["RECOVERY_MS"] < left <= FAST["RECOVERY_MS"], left
        viewer.feed.clear()
        for _ in range(5):
            expect(viewer, "SERVICES", 200)     # with every command the server looks at the match again
        assert not viewer.feed, viewer.feed     # but it tells the viewers only what has changed
        ben, _ = resume(port, key, "ben")
        ben.wait_note("BATTLE_END", "'Gold' bo cuoc", "'Gray' CHIEN THANG")
        print("[PASS] A squad that comes back after the other one left wins; viewers see the longer clock, once")


def result():
    """The cable of a pilot is pulled just before the match ends: the result went to a dead connection."""
    with workspace(account("ann") + account("bob", hp=100)) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, bob = sign_in(port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        key = ticket(bob)
        expect(bob, "PING", 200)
        expect(ann, "ATTACK bob CANNON30", 200, "CHIEN THANG")
        # Whoever takes the seat over is told, again and again until a command shows that the message arrived. PING does not
        # show it: it is sent by the clock, and may have been on its way when the line broke.
        for _ in range(2):
            bob, key = resume(port, key, "bob", retry=FAST["HEARTBEAT_MS"])
            bob.wait_note("BATTLE_RESULT 1 ", " VICTORY Red Red Blue ")
            expect(bob, "PING", 200)
            bob.vanish()
        bob = TestClient("bob", port)
        while bob.cmd("LOGIN bob pw").startswith("409 "):       # the seat is still kept
            time.sleep(0.2)
        bob.wait_note("BATTLE_RESULT 1 ")
        key = ticket(bob)
        bob.vanish()
        bob, _ = resume(port, key, "bob", retry=1)
        no_notes(bob, "BATTLE_RESULT")
        print("[PASS] A result that went to a dead connection is sent again to the next one")


def restless():
    """Whoever leaves and comes back without end neither buries the others in notices nor pushes the shots out of the log."""
    with workspace(account("ann") + account("bob")) as root, game_server(root) as port:
        ann, bob = sign_in(port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        expect(ann, "ATTACK bob CANNON30", 200)
        key, returns, start = ticket(ann), 0, time.monotonic()
        while True:
            ann.vanish()
            ann = TestClient("ann", port)
            while (reply := ann.cmd("RESUME " + key)).startswith("409 "):
                pass        # the server has not seen yet that the old connection is closed
            if not reply.startswith("200 "):
                break
            key, returns = reply.split()[2], returns + 1
        assert reply.startswith("429 ") and 15 <= returns <= 21 + 2 * (time.monotonic() - start), (reply, returns)
        seen = kinds(bob)
        assert seen[0] == "HIT" and len(seen) <= 13, seen
        time.sleep(.6)
        expect(ann, "RESUME " + key, 200)       # a second later the seat is still there
        expect(ann, "STATUS", 200, "User: ann")
        print("[PASS] Leaving and coming back without end is slowed down and does not wipe the log")


def squad():
    """2v2: the squad plays on, every turn and the leadership wait for their owner, seats expire."""
    names = ("ann", "ada", "bob", "ben")
    with workspace("".join(account(n) for n in names)) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, ada, bob, ben = sign_in(port, *names)
        red, blue = ("Red", [ann, ada]), ("Blue", [bob, ben])
        form_squads(red, blue)
        key = ticket(ann)
        # In the lobby: the squad and its leader are kept while the ticket is valid; readiness is not
        expect(ann, "TEAM_READY 1", 200)
        ann.vanish()
        ada.wait_note("LOBBY | ann offline")
        expect(ada, "TEAM_INFO", 200, "Doi truong: ann", "ann=Offline")
        ann, key = resume(port, key, "ann")
        ada.wait_note("LOBBY | ann online")
        expect(ann, "TEAM_INFO", 200, "Doi truong: ann", "ann=Online/Not ready")
        red = ("Red", [ann, ada])

        start_match(red, blue)
        ann.vanish()                    # ann holds turn 1 and her seat is kept, so the turn waits for her
        bob.wait_note("da roi mang")
        ada.wait_note("BATTLE_TIMEOUT 1 ann")
        turn = ada.wait_note("BATTLE_TURN 2 Blue ")
        assert turn.split()[4] == "bob"
        expect(bob, "BATTLE_PASS", 200)
        assert ada.wait_note("BATTLE_TURN 3 Red ").split()[4] == "ada"
        expect(ada, "ATTACK bob CANNON30", 200)
        expect(ben, "BATTLE_PASS", 200)
        # ada does not get the turns of ann: a weak pilot could pull his cable to let the strong one shoot every time.
        # While the seat is kept, the turn runs out; once it has expired (also in the middle of the turn), it is lost at once.
        assert ada.wait_note("BATTLE_TURN 5 Red ").split()[4] == "ann"
        ada.line(" 5 ann", timeout=3)
        note = ada.line("Doi truong moi")           # leadership passes on, the match goes on
        assert "ada" in note, note
        expect(bob, "BATTLE_PASS", 200)
        assert ada.wait_note("BATTLE_TURN 7 Red ").split()[4] == "ada"
        expect(ada, "BATTLE_PASS", 200)
        expect(ben, "BATTLE_PASS", 200)
        assert ada.wait_note("BATTLE_TURN 9 Red ").split()[4] == "ann"
        ada.wait_note("BATTLE_SKIP 9 ann", timeout=.5)
        assert ada.wait_note("BATTLE_TURN 10 Blue ", timeout=.1).split()[4] == "bob"
        expect(TestClient("late", port), "RESUME " + key, 401)
        ann, = sign_in(port, "ann")     # an ordinary login still brings her back into the match
        expect(ann, "BATTLE_STATUS", 200)
        expect(ann, "TEAM_INFO", 200, "Doi truong: ada")
        expect(ada, "BATTLE_SURRENDER", 200)
        notes_with(ann, "BATTLE_RESULT 1 ")
        print("[PASS] In a squad nobody gets the turns of an absent pilot; leadership waits for the ticket to expire")


# --------------------------------------------------------------------------- password checks

def crowd():
    with workspace(account("ann") + account("bob") + account("cat")) as root, game_server(root) as port:
        def check(password):
            client = TestClient("window", port)
            started = time.monotonic()
            reply = client.cmd(f"AUTH ann {password}")
            client.close()
            return reply[:3], time.monotonic() - started

        with ThreadPoolExecutor(16) as pool:
            # Five windows of one account sign in to a service at the same moment
            assert [code for code, _ in pool.map(check, ["pw"] * 5)] == ["200"] * 5
            # Sixteen guesses at once gain nothing: four are checked, then the account is locked
            codes = [code for code, _ in pool.map(check, ["wrong"] * 16)]
        assert codes.count("401") == 4 and codes.count("429") == 12, codes
        assert ship(root, "ann")["status"] == 0 and ship(root, "ann")["locked_until"] > time.time() + 50
        expect(TestClient("ann", port), "LOGIN ann pw", 429, "Thu lai sau")
        print("[PASS] Parallel guessing is limited to four attempts; parallel windows with the right password all work")

        # Connections that ask for a password check and leave must not delay honest players
        started = time.monotonic()
        expect(TestClient("cat", port), "AUTH cat pw", 200)
        usual = time.monotonic() - started
        for _ in range(60):
            ghost = TestClient("ghost", port)
            ghost.sock.sendall(b"LOGIN bob nothing\n")
            ghost.vanish()
        started = time.monotonic()
        cat, = sign_in(port, "cat")
        waited = time.monotonic() - started
        assert waited < 2 + 5 * usual, f"login took {waited:.1f}s behind abandoned requests, usually {usual:.1f}s"
        assert expect(cat, "STATUS", 200)
        print(f"[PASS] 60 abandoned logins: an honest login took {waited:.2f}s")


if __name__ == "__main__":
    run_parts(__file__, {"tickets": tickets, "match": match, "result": result, "restless": restless, "squad": squad,
                         "crowd": crowd},
              "ALL RECOVERY TESTS PASSED!")
