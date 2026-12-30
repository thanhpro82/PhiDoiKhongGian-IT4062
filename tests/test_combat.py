#!/usr/bin/env python3
"""Combat rules of issue #18: DEFEND, turn numbers, quick fire, first mover, clock, battle log and live feed."""

import re
import time

from harness import (DETERMINISTIC, FAST_SERVER_BIN, TestClient, account, expect, form_squads, game_server, notes_with,
                     run_parts, ship, sign_in, start_match, timers, workspace)

ANY_FIRST = ("--services", "off")


def duel(port, *names, squads=("Red", "Blue")):
    """Sign in the pilots of a match and start it; the first half challenges the second half."""
    clients = sign_in(port, *names)
    half = len(clients) // 2
    sides = [(squads[0], clients[:half]), (squads[1], clients[half:])]
    form_squads(*sides)
    start_match(*sides)
    for client in clients:
        client.drain_notifications()
    return clients


def turn(client):
    """(number, pilot, milliseconds left) as the web client sees it."""
    found = re.search(r" TURN (\d+) (\S+) (\d+) MATCH", expect(client, "BATTLE_STATUS UI", 200))
    return int(found[1]), found[2], int(found[3])


def events(client, count=50):
    """Battle log as a list of field lists: [turn, ms, kind, actor, ...]."""
    head, *rows = expect(client, f"BATTLE_LOG {count}", 200).split(" | ")
    return int(head.split()[3]), [row.split() for row in rows]


# --------------------------------------------------------------------------- DEFEND

def defend():
    rows = account("ann", missiles=1) + account("bob", armor=500, layers=1, missiles=2)
    with workspace(rows) as root, game_server(root) as port:
        idle, = sign_in(port, "ann")
        expect(idle, "DEFEND", 409, "khong trong tran dau nao")
        expect(TestClient("nobody", port), "DEFEND", 401)
        idle.close()
        time.sleep(0.1)
        ann, bob = duel(port, "ann", "bob")

        expect(bob, "DEFEND", 409, "Chua toi luot")
        assert expect(ann, "BATTLE_STATUS UI", 200).endswith("SHIELDS 0 DEFEND 1")
        expect(ann, "DEFEND 1", 200, "Khien 400")
        for pilot in (ann, bob):
            notes_with(pilot, "BATTLE_DEFEND 1 ann 400")
        # The shield is visible to both, and ann may not raise another one on the next turn
        assert expect(ann, "BATTLE_STATUS UI", 200).endswith("SHIELDS 1 ann 400 DEFEND 0")
        assert expect(bob, "BATTLE_STATUS UI", 200).endswith("SHIELDS 1 ann 400 DEFEND 1")
        expect(bob, "BATTLE_STATUS", 200, "ann[HP 1000/1000, Armor 0, Khien 400]")

        expect(bob, "ATTACK ann CANNON30", 200, "Dam 200", "HP -0 -> HP 1000/1000", "Khien chan 200")
        notes_with(ann, "BATTLE_HIT", "Khien chan 200")

        # Turn 3: what is left of the shield is gone when its owner moves again
        assert expect(bob, "BATTLE_STATUS UI", 200).endswith("SHIELDS 0 DEFEND 1")
        expect(ann, "DEFEND", 409, "hai luot lien tiep")
        assert turn(ann)[:2] == (3, "ann"), "a refused DEFEND must not cost the turn"
        expect(ann, "BATTLE_PASS", 200)
        expect(bob, "DEFEND", 200)
        # 950 damage: 400 shield, 500 armor, 50 HP
        expect(ann, "ATTACK bob MISSILE", 200, "giap hap thu 500, HP -50 -> HP 950/1000, Armor 0", "Khien chan 400")
        expect(bob, "ATTACK ann MISSILE", 200, "HP -950 -> HP 50/1000")
        assert "Khien" not in expect(bob, "BATTLE_STATUS", 200)
        expect(ann, "DEFEND", 200)      # allowed again after a turn without it
        expect(bob, "ATTACK ann MISSILE", 200, "Khien chan 400", "DA BI HA", "CHIEN THANG")
        assert ship(root, "ann")["hp"] == 0 and ship(root, "bob")["coins"] == 1000
        # Damage statistics: bob took 1000 HP; ann took 500 armor + 50 HP; shields are not counted
        result = notes_with(ann, "BATTLE_RESULT 1 ")
        assert result.endswith(" A:ann:550:0 B:bob:1000:950"), result
        print("[PASS] DEFEND: 400 points before armor, until the owner's next turn, never twice in a row")


# --------------------------------------------------------------------------- commands and turns

def commands():
    rows = "".join([account("ann", lasers=3, charges=10, missiles=1), account("ada"),
                    account("bob"), account("ben", lasers=1, charges=10)])
    with workspace(rows) as root, game_server(root) as port:
        ann, ada, bob, ben = duel(port, "ann", "ada", "bob", "ben")

        # A double click: the second copy must not hit in the next turn or spend ammunition
        ann.sock.sendall(b"ATTACK bob CANNON30 1\nATTACK bob CANNON30 1\n")
        answers = []
        while len(answers) < 2:
            line = ann.recv_line()
            if not line.startswith("210 "):
                answers.append(line)
        assert answers[0].startswith("200 ATTACK") and answers[1].startswith("409 "), answers
        assert ship(root, "ann")["ammo30"] == 49
        expect(bob, "ATTACK ann CANNON30 1", 409, "dang la luot 2")     # late command of an older turn
        expect(bob, "BATTLE_PASS 9", 409, "dang la luot 2")
        expect(bob, "DEFEND 9", 409, "dang la luot 2")
        expect(bob, "ATTACK ann CANNON30 zero", 400, "So luot")
        expect(bob, "ATTACK ann CANNON30 0", 400, "So luot")
        assert ship(root, "bob")["ammo30"] == 50
        expect(bob, "BATTLE_PASS 2", 200)
        print("[PASS] A command carries its turn number: duplicates and late commands are refused for free")

        # Quick fire: weapon letter and ship position in any order (HW7: digits and letters are separated)
        for bad, code in (("", 400), ("C", 400), ("1", 400), ("X1", 400), ("CC1", 400), ("C12", 400), ("C-1", 400),
                          ("C3", 404), ("C0", 404)):
            expect(ada, "FIRE " + bad, code)
        expect(ada, "FIRE 2c", 200, "ban 'ben' bang CANNON30")
        expect(ben, "FIRE L1 4", 200, "ban 'ann' bang LASER (Dam 400)")
        expect(ann, "FIRE m1", 200, "ban 'bob' bang MISSILE", "DA BI HA")
        expect(ben, "FIRE C1", 200)
        expect(ada, "FIRE C1", 409, "da bi ha")
        expect(ada, "BATTLE_PASS", 200)
        expect(ben, "BATTLE_PASS", 200)
        # The decoder of homework 8.1. One blank ends the word DECODE, every other one belongs to the signal.
        for signal, answer in (("1ab23c", "200 DECODE 3 3 123abc"), ("123", "200 DECODE 3 0 123"),
                               ("aB", "200 DECODE 0 2 aB"), ("123abc#", "400 Error"), (" 1a", "400 Error"),
                               ("1a ", "400 Error"), ("1 a", "400 Error"), ("", "400 Error")):
            assert ada.cmd("DECODE " + signal) == answer, signal
        # Three laser cannons fire 400 + 2 x 100
        expect(ann, "ATTACK ben LASER", 200, "(Dam 600)")
        print("[PASS] FIRE <code>; every extra laser cannon adds 100 damage")

        expect(ben, "ATTACK ann SWORD", 400)
        expect(ben, "ATTACK ada CANNON30", 200)
        expect(ada, "BATTLE_SURRENDER", 403)
        expect(ann, "BATTLE_SURRENDER", 200)
        for pilot in (ann, bob):
            expect(pilot, "FIRE C1", 409)
            expect(pilot, "BATTLE_PASS", 409)


# --------------------------------------------------------------------------- who moves first

def first_mover():
    with workspace(account("ann") + account("bob")) as root, game_server(root, ANY_FIRST) as port:
        ann, bob = sign_in(port, "ann", "bob")

        def fight(challenger, defender, hit=False):
            start_match(challenger, defender)
            mover = turn(ann)[1]
            if hit:
                expect(ann if mover == "ann" else bob, f"ATTACK {'bob' if mover == 'ann' else 'ann'} CANNON30", 200)
            expect(ann, "BATTLE_SURRENDER", 200)
            return mover

        # New squads every time: chance decides. All 20 on one side would happen once in 500 000 runs.
        sides = [("Red", [ann]), ("Blue", [bob])]
        movers = []
        for game in range(20):
            form_squads(*sides)
            movers.append(fight(*(sides if game % 2 else sides[::-1])))
            expect(ann, "TEAM_LEAVE", 200)
            expect(bob, "TEAM_LEAVE", 200)
        assert set(movers) == {"ann", "bob"}, movers

        # The same squads again: whoever moved second now moves first, no matter who sends the challenge
        form_squads(*sides)
        movers = [fight(*(sides if game % 3 else sides[::-1]), hit=True) for game in range(7)]
        assert all(a != b for a, b in zip(movers, movers[1:])), movers
        # A match without a hit does not count. If it changed the order, whoever moves second would surrender at once.
        movers = [fight(*(sides if game % 3 else sides[::-1])) for game in range(4)]
        assert movers == [fight(*sides, hit=True)] * 4 and fight(*sides) != movers[0], movers
        print("[PASS] The first mover is drawn at random and alternates in a rematch, but not after a match without a hit")

    for option, expected in (("challenger", "ann"), ("defender", "bob")):
        with workspace(account("ann") + account("bob")) as root, \
                game_server(root, (*ANY_FIRST, "--first-turn", option)) as port:
            ann, bob = duel(port, "ann", "bob")
            assert turn(ann)[1] == expected
    print("[PASS] --first-turn challenger|defender fixes it for demonstrations")

    with workspace(account("ann") + account("bob")) as root, \
            game_server(root, (*DETERMINISTIC, "--turn-seconds", "60")) as port:
        ann, bob = duel(port, "ann", "bob")
        status = expect(ann, "BATTLE_STATUS UI", 200).split()
        assert 59000 < int(status[status.index("TURN") + 3]) <= 60000 == int(status[status.index("MATCH") + 2]), status
        expect(ann, "BATTLE_PASS", 200)
        assert bob.wait_note("BATTLE_TURN 2") == "210 BATTLE_TURN 2 Blue bob 60000"
    print("[PASS] --turn-seconds gives a presenter more time")


# --------------------------------------------------------------------------- clock and log

def clock():
    turn_ms = timers(fast=True)["BATTLE_TURN_MS"]
    with workspace(account("ann") + account("bob")) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, bob = duel(port, "ann", "bob")
        # Nobody acts: the server ends each turn itself and tells both squads the same thing
        seen = {pilot.name: [] for pilot in (ann, bob)}
        started = time.monotonic()
        for pilot in (ann, bob):
            while len(seen[pilot.name]) < 6:
                seen[pilot.name].append(pilot.wait_note("BATTLE_T"))
        assert seen["ann"] == seen["bob"], seen
        assert "210 BATTLE_TIMEOUT 2 bob" in seen["ann"] and f"210 BATTLE_TURN 3 Red ann {turn_ms}" in seen["ann"], seen
        elapsed = (time.monotonic() - started) * 1000
        assert 1.5 * turn_ms < elapsed < 3.7 * turn_ms, elapsed

        # The remaining time comes from the server's clock, so clients can correct their countdown
        number, pilot, left = turn(ann)
        time.sleep(0.3)
        later = turn(bob)
        assert later[:2] == (number, pilot) and 200 <= left - later[2] <= 500, (left, later)
        # A command that arrives after the deadline is refused
        waiting = ann if pilot == "ann" else bob
        time.sleep(later[2] / 1000 + 0.05)
        expect(waiting, f"ATTACK {'bob' if pilot == 'ann' else 'ann'} CANNON30 {number}", 409)
        kinds = [row[2] for row in events(ann)[1]]
        assert kinds.count("TIMEOUT") >= 3 and set(kinds) == {"TIMEOUT"}, kinds
        print("[PASS] Expired turns end by themselves; the remaining time is the server's")


def log():
    with workspace(account("ann", missiles=2) + account("bob", armor=100, layers=1)) as root, game_server(root) as port:
        ann, bob = duel(port, "ann", "bob")
        lone, = [TestClient("lone", port)]
        expect(lone, "BATTLE_LOG", 401)
        expect(ann, "ATTACK bob CANNON30", 200)
        expect(bob, "DEFEND", 200)
        expect(ann, "ATTACK bob CANNON30", 200)
        expect(bob, "BATTLE_PASS", 200)
        total, rows = events(ann)
        assert total == 4 and [r[0] for r in rows] == ["1", "2", "3", "4"], rows
        times = [int(r[1]) for r in rows]
        assert times == sorted(times) and 0 <= times[-1] < 5000, times
        # HIT: target weapon damage shield armor_lost hp_lost hp armor
        assert rows[0][2:] == ["HIT", "ann", "bob", "CANNON30", "200", "0", "100", "100", "900", "0"], rows[0]
        assert rows[1][2:] == ["DEFEND", "bob", "400"]
        assert rows[2][2:] == ["HIT", "ann", "bob", "CANNON30", "200", "200", "0", "0", "900", "0"], rows[2]
        assert rows[3][2:] == ["PASS", "bob"]
        assert events(bob, 2) == (4, rows[2:])
        for bad in ("0", "51", "x", "-1"):
            expect(ann, "BATTLE_LOG " + bad, 400)

        # The log is a ring: 600 more turns keep the newest 512 events, numbered over the whole match
        for _ in range(300):
            ann.cmd("BATTLE_PASS")
            bob.cmd("BATTLE_PASS")
        ann.drain_notifications()
        bob.drain_notifications()
        total, rows = events(ann)
        assert total == 604 and len(rows) == 50 and rows[-1][0] == "604", (total, rows[-1])
        expect(ann, "ATTACK bob MISSILE", 200, "CHIEN THANG")
        # Still readable after the match, by both squads
        assert events(ann) == events(bob) and events(ann)[0] == 605
        report = (root / "data/battles/1.log").read_text(encoding="utf-8")
        for fragment in ("TRAN #1 | 1v1 | Red vs Blue", "Di truoc: Red", "Ket qua : Red THANG (ha toan bo",
                         "Dien bien (605 su kien, 93 su kien dau da luoc bo)", "ann ban bob bang MISSILE", "DA BI HA"):
            assert fragment in report, (fragment, report[:600])
        assert report.count(" Luot ") == 512
        print("[PASS] BATTLE_LOG records every turn, keeps the newest 512 events and ends in data/battles/1.log")


# --------------------------------------------------------------------------- live feed

def feed():
    with workspace("".join(account(n, ammo=99) for n in ("ann", "bob", "cat", "dan", "eve"))) as root, \
            game_server(root) as port:
        ann, bob = duel(port, "ann", "bob")
        local = TestClient("service", port)     # services on the same computer need no account
        for bad in ("", "2", "on"):
            expect(local, "WATCH " + bad, 400)
        expect(local, "WATCH 1", 200, "WATCH 1 1")
        state = local.wait_note("FEED 1 STATE")
        # The snapshot has the same fields as the status that the pilots see, without their private last field
        def fields(line, start):
            return re.sub(r"(TURN \d+ \S+) \d+", r"\1", line.split(start, 1)[1])
        status = expect(ann, "BATTLE_STATUS UI", 200)
        assert fields(state, "STATE") == fields(status, "BATTLE_STATUS").removesuffix(" DEFEND 1"), (state, status)

        expect(ann, "ATTACK bob CANNON30", 200)
        assert local.wait_note("FEED 1 LOG").split()[6:] == ["HIT", "ann", "bob", "CANNON30", "200", "0", "0", "200",
                                                             "800", "0"]
        assert local.wait_note("FEED 1 TURN") == "210 FEED 1 TURN 2 bob 12000"

        eve, = sign_in(port, "eve")
        expect(eve, "WATCH 1", 200)
        eve.wait_note("FEED 1 STATE", "bob 800 0")
        others = duel(port, "cat", "dan", squads=("Green", "Gold"))
        for viewer in (local, eve):             # a second match starts while they watch
            viewer.wait_note("FEED 2 STATE Green 1 cat 1000 0 Gold 1 dan 1000 0 TURN 1 cat ")
        expect(eve, "WATCH 0", 200, "WATCH 0 2")
        eve.drain_notifications()
        expect(bob, "BATTLE_SURRENDER", 200)
        result = local.wait_note("FEED 1 RESULT 1 ")
        assert result.split(" RESULT ")[1] == ann.wait_note("BATTLE_RESULT 1 ").split(" BATTLE_RESULT ")[1]
        assert not eve.drain_notifications(0.2)
        expect(others[1], "BATTLE_SURRENDER", 200)
        print("[PASS] WATCH sends a snapshot of each match, then every turn, event and result")


if __name__ == "__main__":
    run_parts(__file__, {"defend": defend, "commands": commands, "first-mover": first_mover, "clock": clock,
                         "log": log, "feed": feed}, "ALL COMBAT TESTS PASSED!")
