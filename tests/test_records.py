#!/usr/bin/env python3
"""Match history, statistics, leaderboards (#19) and results, reports, rematch (#20)."""

from concurrent.futures import ThreadPoolExecutor
from functools import cmp_to_key
import random
import subprocess
import threading
import time

from harness import (SERVER_BIN, TestClient, account, expect, form_squads, free_port, game_server, no_notes, notes_with,
                     run_parts, ship, sign_in, start_match, start_server, workspace)


def lines(root):
    return (root / "data/history.txt").read_text(encoding="ascii").splitlines()


def row(match_id, size, outcome, winner, squads, first="A", ended=1790000000, turns=9):
    """squads: two lists of (pilot, damage, hp)."""
    names = ("Red", "Blue")
    pilots = [f"{side}:{name}:{damage}:{hp}" for side, squad in zip("AB", squads) for name, damage, hp in squad]
    return " ".join([str(match_id), str(ended), "61000", f"{size}v{size}", outcome,
                     names[winner] if winner is not None else "-", *names, first, str(turns), *pilots])


# --------------------------------------------------------------------------- leaderboards

def expected_tables(matches):
    """An independent model of the rules in docs/PROTOCOL.md."""
    table = {}
    for size, outcome, winner, squads in matches:
        if outcome == "CANCELLED" or not sum(damage for squad in squads for _, damage, _ in squad):
            continue
        for side, squad in enumerate(squads):
            for name, damage, _ in squad:
                s = table.setdefault(name, {"wins": 0, "losses": 0, "damage": 0, "modes": [0, 0, 0]})
                s["damage"] += damage
                s["wins" if side == winner else "losses"] += 1
                s["modes"][size - 1] += side == winner
    return table


def sign(value):
    return (value > 0) - (value < 0)


def expected_order(table, metric):
    def rate(a, b):         # exact comparison of two fractions
        return sign(a["wins"] * (b["wins"] + b["losses"]) - b["wins"] * (a["wins"] + a["losses"]))

    def compare(x, y):
        a, b = table[x], table[y]
        wins, damage = sign(a["wins"] - b["wins"]), sign(a["damage"] - b["damage"])
        enough = sign((a["wins"] + a["losses"] >= 3) - (b["wins"] + b["losses"] >= 3))
        keys = {"WINS": [wins, rate(a, b), damage], "RATE": [enough, rate(a, b), wins, damage],
                "DAMAGE": [damage, wins, rate(a, b)]}.get(metric)
        if keys is None:
            keys = [sign(a["modes"][int(metric[0]) - 1] - b["modes"][int(metric[0]) - 1]), wins, rate(a, b), damage]
        return next((-key for key in keys if key), sign((x > y) - (x < y)))
    return sorted(table, key=cmp_to_key(compare))


def leaderboards():
    rng = random.Random(1919)
    pilots = [f"p{i:02d}" for i in range(24)]
    matches = []
    for _ in range(400):
        size = rng.choice((1, 1, 2, 3))
        chosen = rng.sample(pilots, 2 * size)
        outcome = rng.choices(("VICTORY", "SURRENDER", "FORFEIT", "CANCELLED"), (70, 12, 12, 6))[0]
        quiet = rng.random() < 0.1      # nobody was hit: listed, but not counted
        squads = [[(name, 0 if quiet else rng.choice((0, 200, 950, 1000)), rng.choice((0, 150, 1000)))
                   for name in chosen[i * size:(i + 1) * size]] for i in range(2)]
        matches.append((size, outcome, None if outcome == "CANCELLED" else rng.randrange(2), squads))
    matches.append((1, "VICTORY", 0, [[("lucky", 1000, 1000)], [("p00", 0, 0)]]))    # one match, 100 %
    history = "".join(row(i + 1, *match) + "\n" for i, match in enumerate(matches))
    table = expected_tables(matches)

    with workspace(account("p00") + account("new")) as root:
        (root / "data/history.txt").write_text(history, encoding="ascii")
        with game_server(root) as port:
            new, = sign_in(port, "new")
            for metric in ("WINS", "RATE", "DAMAGE", "1V1", "2V2", "3V3"):
                order = expected_order(table, metric)
                want = [[str(i + 1), name, *map(str, (s["wins"], s["losses"],
                         int((1000 * s["wins"] + (s["wins"] + s["losses"]) // 2) // (s["wins"] + s["losses"])),
                         s["damage"], *s["modes"]))] for i, name in enumerate(order) for s in [table[name]]]
                head, *rows = expect(new, f"LEADERBOARD {metric.lower()} 50", 200).split(" | ")
                assert head == f"200 LEADERBOARD {metric} {len(want)}", head
                assert [r.split() for r in rows] == want, metric
                short = expect(new, f"LEADERBOARD {metric} 5", 200).split(" | ")
                assert short[1:] == rows[:5]
            ranked = expected_order(table, "WINS")
            for name in (ranked[0], ranked[-1], "p00"):
                s, position = table[name], ranked.index(name) + 1
                rate = (1000 * s["wins"] + (s["wins"] + s["losses"]) // 2) // (s["wins"] + s["losses"])
                assert expect(new, "STATS " + name, 200) == (
                    f"200 STATS | User: {name} | Matches: {s['wins'] + s['losses']} | Wins: {s['wins']} | "
                    f"Losses: {s['losses']} | WinRate: {rate // 10}.{rate % 10}% | 1v1: {s['modes'][0]} | "
                    f"2v2: {s['modes'][1]} | 3v3: {s['modes'][2]} | Damage: {s['damage']} | Rank: {position}/{len(ranked)}")
            # A pilot without matches has a profile full of zeros and no rank
            assert expect(new, "STATS", 200) == ("200 STATS | User: new | Matches: 0 | Wins: 0 | Losses: 0 | WinRate: 0.0% | "
                                                 f"1v1: 0 | 2v2: 0 | 3v3: 0 | Damage: 0 | Rank: 0/{len(ranked)}")
            expect(new, "STATS ghost", 404)
            for bad in ("LEADERBOARD ELO", "LEADERBOARD WINS 0", "LEADERBOARD WINS 51", "LEADERBOARD 5 5", "HISTORY 0",
                        "HISTORY 17", "HISTORY x"):
                expect(new, bad, 400)

            newest = [line.strip() for line in reversed(history.splitlines())]
            assert expect(new, "HISTORY 16 *", 200).split(" | ")[1:] == newest[:16]
            mine = [line for line in newest if ":p00:" in line]
            assert expect(new, "HISTORY 16 p00", 200).split(" | ")[1:] == mine[:16]
            assert expect(new, "HISTORY", 200) == "200 HISTORY 0"
            stranger = TestClient("stranger", port)
            expect(stranger, "STATS", 401)
            expect(stranger, "HISTORY", 401)
            expect(stranger, "STATS p00", 200)      # a service on the same computer may ask by name
    print("[PASS] 400 random matches: every leaderboard, profile and history equals an independent calculation")


# --------------------------------------------------------------------------- persistence

def persistence():
    squads = ([("ann", 1000, 1000)], [("bob", 200, 0)])
    with workspace(account("ann") + account("bob")) as root:
        history = root / "data/history.txt"

        def standing():
            with game_server(root) as port:
                viewer = TestClient("viewer", port)
                return expect(viewer, "STATS ann", 200).split(" | ")[2:5]

        # A copied line counts once; a line cut off by a power failure is removed; comments and garbage are skipped
        good = row(1, 1, "VICTORY", 0, squads)
        history.write_text("# comment\n" + good + "\n" + good + "\nnot a match\n" + row(2, 1, "VICTORY", 0, squads)[:40],
                           encoding="ascii")
        assert standing() == ["Matches: 1", "Wins: 1", "Losses: 0"]
        assert lines(root) == ["# comment", good, good, "not a match"]

        # The server died between saving the reward and writing the history: the row travels in accounts.txt
        rescued = row(2, 1, "VICTORY", 0, squads)
        accounts = root / "data/accounts.txt"
        table = accounts.read_text()
        accounts.write_text(table + f"#match {rescued}\n#match garbage\n", encoding="ascii")
        for _ in range(2):          # the second start finds the same row again and must not count it twice
            assert standing() == ["Matches: 2", "Wins: 2", "Losses: 0"]
            assert lines(root)[-1] == rescued and lines(root).count(rescued) == 1
        print("[PASS] Copied, cut off and rescued rows are counted exactly once across restarts")

        # New matches continue the numbering. While the history cannot be written, the match waits in memory
        # and in accounts.txt; it is written as soon as the disk works again.
        proc, port = start_server(root)
        try:
            ann, bob = sign_in(port, "ann", "bob")
            form_squads(("Red", [ann]), ("Blue", [bob]))
            parked = root / "data/history.bak"
            history.replace(parked)
            history.mkdir()
            start_match(("Red", [ann]), ("Blue", [bob]))
            for _ in range(4):
                expect(ann, "ATTACK bob CANNON30", 200)
                expect(bob, "BATTLE_PASS", 200)
            expect(ann, "ATTACK bob CANNON30", 200, "CHIEN THANG")
            assert "Wins: 3" in expect(ann, "STATS", 200)
            assert ship(root, "ann")["coins"] == 1000
            pending = [r[7:] for r in accounts.read_text().splitlines() if r.startswith("#match ")]
            assert len(pending) == 1 and pending[0].startswith("3 "), pending
            history.rmdir()
            parked.replace(history)
            deadline = time.monotonic() + 5
            while lines(root)[-1] != pending[0] and time.monotonic() < deadline:
                time.sleep(0.1)
            assert lines(root)[-1] == pending[0], lines(root)[-1]
        finally:
            proc.kill()     # like a power cut right after the match
            proc.wait()
        assert standing() == ["Matches: 3", "Wins: 3", "Losses: 0"]
        print("[PASS] A match that cannot be written yet is kept and written later, once")

        # Two servers must never write the same files
        with game_server(root):
            second = subprocess.run([str(SERVER_BIN), str(free_port()), "--services", "off"], cwd=root,
                                    capture_output=True, timeout=20)
            assert second.returncode == 1 and b"dung chung thu muc data/" in second.stderr, second
        print("[PASS] A second server on the same data directory refuses to start")


def killed():
    """kill -9 while the accounts file is being written again and again, at a different moment in every round."""
    def count_answers(client, heard):
        data = client.buf
        try:
            while chunk := client.sock.recv(65536):
                data += chunk
        except OSError:
            pass
        heard[client.name] = sum(line.startswith(b"200 ") for line in data.split(b"\n")[:-1])

    def attempt(number):
        rng, heard = random.Random(number), {}
        crowd = "".join(account(f"extra{i:03}") for i in range(252))      # a big file: every save takes a while
        with workspace("".join(account(name, coins=90000) for name in ("ann", "bob", "xan", "yen")) + crowd) as root:
            proc, port = start_server(root)
            try:
                ann, bob, xan, yen = sign_in(port, "ann", "bob", "xan", "yen")
                for n in range(1, 9):
                    for shopper in (xan, yen):
                        expect(shopper, "SHOP_BUY AMMO30", 200)
                        assert ship(root, shopper.name)["ammo30"] == 50 + 50 * n, "confirmed, but not in the file"
                form_squads(("Red", [ann]), ("Blue", [bob]))
                start_match(("Red", [ann]), ("Blue", [bob]))
                for _ in range(4):
                    expect(ann, "ATTACK bob CANNON30", 200)
                    expect(bob, "BATTLE_PASS", 200)
                listeners = [threading.Thread(target=count_answers, args=(c, heard)) for c in (ann, xan, yen)]
                for listener in listeners:
                    listener.start()
                for shopper in (xan, yen):
                    shopper.sock.sendall(b"SHOP_BUY AMMO30\n" * 200)
                time.sleep(rng.uniform(0, 0.05))
                ann.sock.sendall(b"ATTACK bob CANNON30\n")        # the last shot: a reward and a row of history
                time.sleep(rng.uniform(0, 0.03))
            finally:
                proc.kill()
                proc.wait()
            for listener in listeners:
                listener.join()
            rows = [r.split() for r in (root / "data/accounts.txt").read_text().splitlines() if not r.startswith("#")]
            assert len(rows) == 256 and all(len(r) == 13 for r in rows), "the accounts file is damaged"
            for name in ("xan", "yen"):
                bought, rest = divmod(ship(root, name)["ammo30"] - 50, 50)
                assert ship(root, name)["coins"] == 90000 - 100 * bought and rest == 0, ship(root, name)
                assert 8 + heard[name] <= bought <= 208, (heard[name], bought)  # what was confirmed is never lost
            with game_server(root) as port:
                won = "Wins: 1" in expect(TestClient("viewer", port), "STATS ann", 200)
            assert ship(root, "ann")["coins"] == 90000 + 1000 * won and len(lines(root) if won else []) == won
            assert won or not heard["ann"], "the winner had been told about the victory"
            return won

    with ThreadPoolExecutor(4) as pool:
        wins = sum(pool.map(attempt, range(12)))
    print(f"[PASS] kill -9 during saves, 12 times: no damaged file, no lost purchase, reward and history agree ({wins} wins)")


def reports():
    """Two pilots who play all day can neither push others out of HISTORY nor delete the reports of their matches."""
    with workspace("".join(map(account, ("ann", "bob", "xan", "yen")))) as root:
        # 1100 matches of xan and yen, except for number 601
        mine = row(601, 1, "VICTORY", 0, ([("ann", 1000, 1000)], [("bob", 200, 0)]))
        noise = ([("xan", 0, 1000)], [("yen", 0, 1000)])
        (root / "data/history.txt").write_text(
            "".join((mine if n == 601 else row(n, 1, "SURRENDER", 0, noise)) + "\n" for n in range(1, 1101)),
            encoding="ascii")
        folder = root / "data/battles"
        folder.mkdir()
        for number in (601, 602, 603):
            (folder / f"{number}.log").write_text("old", encoding="ascii")
        with game_server(root) as port:
            ann, bob, xan, yen = sign_in(port, "ann", "bob", "xan", "yen")
            red, blue, x, y = ("Red", [ann]), ("Blue", [bob]), ("X", [xan]), ("Y", [yen])
            form_squads(red, blue, x, y)
            for _ in range(2):
                start_match(x, y)
                expect(yen, "BATTLE_SURRENDER", 200)
            # 601 and 602 are not among the newest 500 any more, but ann and bob still see 601 in their history
            assert sorted(path.name for path in folder.glob("60?.log")) == ["601.log", "603.log"]
            assert expect(ann, "HISTORY", 200) == "200 HISTORY 1 | " + mine
            report = (folder / "1102.log").read_text(encoding="utf-8")
            assert "TRAN #1102 | 1v1 | X vs Y" in report and "doi phuong dau hang" in report, report

            for _ in range(16):         # sixteen newer matches of ann and bob
                assert (folder / "601.log").exists()
                start_match(red, blue)
                expect(bob, "BATTLE_SURRENDER", 200)
            assert not (folder / "601.log").exists() and not list(folder.glob("*.tmp"))
            shown = expect(ann, "HISTORY 16", 200).split(" | ")[1:]
            assert [line.split()[0] for line in shown] == [str(n) for n in range(1118, 1102, -1)], shown
        print("[PASS] Reports are kept for the newest 500 matches and for all that anybody still sees in HISTORY")


# --------------------------------------------------------------------------- results, rewards, rematch

def rewards():
    rows = "".join(account(n, missiles=1) for n in ("ann", "ada", "bob", "ben"))
    with workspace(rows) as root, game_server(root) as port:
        ann, ada, bob, ben = clients = sign_in(port, "ann", "ada", "bob", "ben")
        red, blue = ("Red", [ann, ada]), ("Blue", [bob, ben])
        form_squads(red, blue)

        # Surrender before the first hit: no reward, not counted, but listed
        start_match(red, blue)
        for client in clients:
            client.drain_notifications()
        expect(bob, "BATTLE_SURRENDER", 200)
        notes_with(ann, "BATTLE_END", "Khong co thuong coin", "khong tinh vao thong ke")
        assert "Matches: 0" in expect(ann, "STATS", 200)
        assert expect(ann, "HISTORY", 200).split(" | ")[1].split()[3:6] == ["2v2", "SURRENDER", "Red"]

        # Surrender after 950 + 200 damage: 575 coins for each winner; damage of the losers is recorded too
        start_match(red, blue)
        expect(ann, "ATTACK bob MISSILE", 200)
        expect(bob, "ATTACK ann CANNON30", 200)
        expect(ada, "ATTACK ben CANNON30", 200)
        for client in clients:
            client.drain_notifications()
        expect(bob, "BATTLE_SURRENDER", 200)
        for client in clients:
            note = client.wait_note("BATTLE_END", "+575 coin")
            result = client.wait_note("BATTLE_RESULT 2 ")
            assert "khong tinh" not in note
        assert result.split()[2] == "2" and result.split()[5:] == [
            "2v2", "SURRENDER", "Red", "Red", "Blue", "A", "4", "A:ann:950:800", "A:ada:200:1000", "B:bob:200:50",
            "B:ben:0:800"], result
        assert [ship(root, n)["coins"] for n in ("ann", "ada", "bob", "ben")] == [575, 575, 0, 0]
        assert lines(root)[-1] == result.removeprefix("210 BATTLE_RESULT ")
        assert "Wins: 1" in expect(ada, "STATS", 200) and "Losses: 1" in expect(ben, "STATS", 200)
        print("[PASS] A surrender pays for the damage done; an untouched match pays and counts nothing")

    # Shooting down a ship that was hardly repaired pays as little: two accounts of one person make no money
    with workspace(account("ann") + account("bob", coins=10, hp=1)) as root, game_server(root) as port:
        ann, bob = sign_in(port, "ann", "bob")
        red, blue = ("Red", [ann]), ("Blue", [bob])
        form_squads(red, blue)
        for _ in range(3):
            start_match(red, blue)
            expect(ann, "ATTACK bob CANNON30", 200, "CHIEN THANG! Thuong +1 coin")
            bob.wait_note("BATTLE_END", "+1 coin theo sat thuong")
            expect(bob, "SHIP_REPAIR 1", 200)
        assert [ship(root, name)["coins"] for name in ("ann", "bob")] == [3, 7]
        print("[PASS] A victory pays for the damage done as well: wins against a wreck are worth one coin")


def postponed():
    """The accounts file cannot be written just when a match ends: the reward is saved as soon as it works again."""
    with workspace(account("ann") + account("bob")) as root, game_server(root, ("--services", "off")) as port:
        ann, bob = sign_in(port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        if " TURN 1 bob " in expect(ann, "BATTLE_STATUS UI", 200):
            expect(bob, "BATTLE_PASS", 200)
        expect(ann, "ATTACK bob CANNON30", 200)
        blocked = root / "data/accounts.txt.tmp"
        blocked.mkdir()
        expect(bob, "BATTLE_SURRENDER", 200)
        expect(ann, "STATUS", 200, "Coins: 200")
        time.sleep(1.2)
        assert ship(root, "ann")["coins"] == 0
        blocked.rmdir()
        time.sleep(1.5)                                 # nobody sends a command
        assert ship(root, "ann")["coins"] == 200 and " SURRENDER Red " in lines(root)[-1], lines(root)
        print("[PASS] A reward that could not be saved is saved as soon as the disk works again")


def rematch():
    rows = "".join([account("ann", missiles=2), account("bob", coins=5000, missiles=1), account("cat")])
    with workspace(rows) as root, game_server(root, ("--services", "off")) as port:
        ann, bob, cat = sign_in(port, "ann", "bob", "cat")
        expect(ann, "REMATCH", 404)
        form_squads(("Red", [ann]), ("Blue", [bob]))
        expect(ann, "REMATCH", 404, "chua dau tran nao")
        start_match(("Red", [ann]), ("Blue", [bob]))
        expect(ann, "REMATCH", 409, "dang trong tran dau")
        first = "ann" if " TURN 1 ann " in expect(ann, "BATTLE_STATUS UI", 200) else "bob"
        if first == "bob":
            expect(bob, "BATTLE_PASS", 200)
        expect(ann, "ATTACK bob MISSILE", 200)
        expect(bob, "BATTLE_PASS", 200)
        expect(ann, "ATTACK bob MISSILE", 200, "CHIEN THANG")
        for client in (ann, bob):
            client.drain_notifications()

        # The loser has 0 HP. The winner may still ask at once and learns who has to repair and get ready.
        expect(ann, "REMATCH", 200, "Con cho: ann (chua san sang), bob (can sua tau).")
        notes_with(bob, "Doi 'Red' (Doi truong: ann) thach dau lai doi 'Blue'", "CHALLENGE_ACCEPT Red")
        expect(ann, "REMATCH", 409, "Ban da gui")
        expect(bob, "REMATCH", 409, "HP")               # the usual conditions still hold
        expect(bob, "TEAM_READY 1", 409, "Hay sua tau truoc")
        expect(bob, "SHIP_REPAIR 1000", 200)
        expect(bob, "REMATCH", 409, "ann (chua san sang), bob (chua san sang)")
        for client in (ann, bob):
            expect(client, "TEAM_READY 1", 200)
        expect(bob, "REMATCH", 200, "Tran #2")          # both leaders used the same command
        now_first = "ann" if " TURN 1 ann " in expect(ann, "BATTLE_STATUS UI", 200) else "bob"
        assert now_first != first, "whoever moved second moves first in the rematch"
        expect(ann, "BATTLE_SURRENDER", 200)

        # A rematch does not get around the rules of matchmaking
        expect(bob, "TEAM_INVITE cat", 200)
        expect(cat, "TEAM_ACCEPT_INVITE Blue", 200)
        expect(cat, "REMATCH", 403)
        expect(bob, "REMATCH", 409, "so phi cong bang nhau")
        expect(cat, "TEAM_LEAVE", 200)
        expect(bob, "REMATCH", 200)
        expect(ann, "CHALLENGE_DECLINE Blue", 200)
        notes_with(bob, "da tu choi")

        # The opponent is remembered by squad, not by name: a new squad called Red is not the old one
        expect(ann, "TEAM_LEAVE", 200)
        expect(cat, "TEAM_CREATE Red", 201)
        expect(bob, "REMATCH", 404, "da giai tan")
        no_notes(cat, "CHALLENGE")
        print("[PASS] REMATCH asks the last opponent, checks every rule and never reaches a namesake")


if __name__ == "__main__":
    run_parts(__file__, {"leaderboards": leaderboards, "persistence": persistence, "killed": killed,
                         "reports": reports, "rewards": rewards, "postponed": postponed, "rematch": rematch}, "ALL RECORD TESTS PASSED!")
