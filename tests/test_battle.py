#!/usr/bin/env python3
"""
End-to-end tests for the Challenge & Battle module (Issues #9 and #10).

Covers CHALLENGE_SEND, CHALLENGE_ACCEPT, CHALLENGE_DECLINE, BATTLE_STATUS,
ATTACK and BATTLE_SURRENDER (plus the victory coin reward) over real TCP connections, using a disposable copy of the data files so
the repository's data/accounts.txt is never modified.
"""

from contextlib import contextmanager
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

from test_team import SERVER_BIN, TestClient


ROOT = Path(__file__).resolve().parents[1]

# username password coins hp armor cannon30_cnt ammo30 laser_cnt laser_charges missiles armor_layers
ACCOUNTS = """\
r1 pw 5000 1000 0 1 50 1 10 4 0
r2 pw 0 1000 0 1 0 0 0 0 0
b1 pw 0 1000 500 1 50 0 0 0 1
b2 pw 0 15 0 1 50 0 0 0 0
g1 pw 0 1000 0 1 50 0 0 0 0
d1 pw 0 0 0 1 50 0 0 0 0
lone pw 0 1000 0 1 50 0 0 0 0
"""


@contextmanager
def game_server(workdir):
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    proc = subprocess.Popen([str(SERVER_BIN), str(port)], cwd=workdir,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        deadline = time.monotonic() + 15
        while True:
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.5).close()
                break
            except OSError:
                if proc.poll() is not None or time.monotonic() >= deadline:
                    raise
                time.sleep(0.05)
        yield port
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()


def expect(client, command, code, *fragments):
    resp = client.cmd(command)
    assert resp.startswith(f"{code} "), f"[{client.name}] {command!r}: expected {code}, got {resp!r}"
    for frag in fragments:
        assert frag in resp, f"[{client.name}] {command!r}: {frag!r} not in {resp!r}"
    return resp


def notes_with(client, *fragments, prefix="210 "):
    notes = client.drain_notifications(wait=0.25)
    match = [n for n in notes if n.startswith(prefix) and all(f in n for f in fragments)]
    assert match, f"[{client.name}] no notification with {fragments!r}; got {notes!r}"
    return match


def no_notes(client, *fragments):
    notes = client.drain_notifications(wait=0.15)
    bad = [n for n in notes if all(f in n for f in fragments)]
    assert not bad, f"[{client.name}] unexpected notification {bad!r}"


def read_ship(workdir, username):
    for row in (workdir / "data" / "accounts.txt").read_text().splitlines():
        parts = row.split()
        if parts and parts[0] == username:
            keys = ["coins", "hp", "armor", "cannon30", "ammo30", "laser", "laser_charges",
                    "missiles", "armor_layers"]
            return dict(zip(keys, map(int, parts[2:])))
    raise KeyError(username)


def run():
    with tempfile.TemporaryDirectory() as tmp:
        workdir = Path(tmp)
        (workdir / "data").mkdir()
        (workdir / "data" / "accounts.txt").write_text(ACCOUNTS, encoding="ascii")
        shutil.copyfile(ROOT / "data" / "questions.txt", workdir / "data" / "questions.txt")

        with game_server(workdir) as port:
            names = ["r1", "r2", "b1", "b2", "g1", "d1", "lone"]
            c = {n: TestClient(n, port) for n in names}
            try:
                scenario(c, workdir, port)
            finally:
                for cl in c.values():
                    cl.close()
            matchmaking(port)
    print("\nALL BATTLE END-TO-END TESTS PASSED!")


def matchmaking(port):
    names = ["ma1", "ma2", "ma3", "mb1", "mb2", "mb3"]
    c = {n: TestClient(n, port) for n in names}
    try:
        for n, client in c.items():
            expect(client, f"REGISTER {n} pw", 201)
            expect(client, f"LOGIN {n} pw", 200)
        a, b = c["ma1"], c["mb1"]
        expect(a, "TEAM_CREATE MatchA", 201)
        expect(b, "TEAM_CREATE MatchB", 201)

        def join(leader, member, team):
            expect(leader, f"TEAM_INVITE {member}", 200)
            expect(c[member], f"TEAM_ACCEPT_INVITE {team}", 200)

        def reject_mismatch():
            expect(a, "CHALLENGE_SEND MatchB", 409, "Squad sizes must match")
            expect(b, "CHALLENGE_SEND MatchA", 409, "Squad sizes must match")

        def start_and_finish(size):
            expect(b, "CHALLENGE_ACCEPT MatchA", 409, "ready")
            for side in "ab":
                for number in range(1, size + 1):
                    expect(c[f"m{side}{number}"], "TEAM_READY 1", 200)
            expect(b, "CHALLENGE_ACCEPT MatchA", 200)
            expect(a, "BATTLE_STATUS UI", 200, f"MatchA {size}", f"MatchB {size}")
            expect(b, "BATTLE_SURRENDER", 200)
            expect(a, "BATTLE_STATUS", 404)

        expect(a, "CHALLENGE_SEND MatchB", 200)
        start_and_finish(1)
        # Challenge becomes invalid when the roster changes before acceptance.
        expect(a, "CHALLENGE_SEND MatchB", 200)
        join(b, "mb2", "MatchB")
        reject_mismatch()  # 1v2 and 2v1
        expect(b, "CHALLENGE_ACCEPT MatchA", 409, "Squad sizes must match")
        expect(a, "BATTLE_STATUS", 404)
        join(b, "mb3", "MatchB")
        reject_mismatch()  # 1v3 and 3v1
        expect(b, "CHALLENGE_ACCEPT MatchA", 409, "Squad sizes must match")
        join(a, "ma2", "MatchA")
        reject_mismatch()  # 2v3 and 3v2
        expect(c["mb3"], "TEAM_LEAVE", 200)
        start_and_finish(2)
        join(a, "ma3", "MatchA")
        join(b, "mb3", "MatchB")
        expect(a, "CHALLENGE_SEND MatchB", 200)
        expect(c["mb3"], "LOGOUT", 200)
        expect(b, "CHALLENGE_ACCEPT MatchA", 409, "All pilots")
        expect(c["mb3"], "LOGIN mb3 pw", 200)
        start_and_finish(3)
        print("[PASS] 21. 1v1, 2v2, 3v3 accepted; all unequal sizes, stale rosters and offline starting pilots rejected")
    finally:
        for client in c.values():
            client.close()


def scenario(c, workdir, port):
    r1, r2, b1, b2, g1, d1, lone = (c[n] for n in ["r1", "r2", "b1", "b2", "g1", "d1", "lone"])

    # 1. Unauthenticated
    for cmd in ["CHALLENGE_SEND Blue", "CHALLENGE_ACCEPT Red", "CHALLENGE_DECLINE Red",
                "BATTLE_STATUS", "ATTACK b1 CANNON30", "BATTLE_SURRENDER", "BATTLE_PASS"]:
        expect(r1, cmd, 401)
    print("[PASS] 1. Unauthenticated 401 checks")

    for name, cl in c.items():
        expect(cl, f"LOGIN {name} pw", 200)

    # Build teams: Red(r1, r2), Blue(b1, b2), Green(g1), Dead(d1)
    expect(r1, "TEAM_CREATE Red", 201)
    expect(r1, "TEAM_INVITE r2", 200)
    expect(r2, "TEAM_ACCEPT_INVITE Red", 200)
    expect(b1, "TEAM_CREATE Blue", 201)
    expect(b1, "TEAM_INVITE b2", 200)
    expect(b2, "TEAM_ACCEPT_INVITE Blue", 200)
    expect(g1, "TEAM_CREATE Green", 201)
    expect(d1, "TEAM_CREATE Dead", 201)
    for cl in c.values():
        cl.drain_notifications()

    # 2. CHALLENGE_SEND validation
    expect(r1, "CHALLENGE_SEND", 400)
    expect(lone, "CHALLENGE_SEND Blue", 404)
    expect(r2, "CHALLENGE_SEND Blue", 403)
    expect(r1, "CHALLENGE_SEND Nowhere", 404)
    expect(r1, "CHALLENGE_SEND Red", 400)
    expect(r1, "CHALLENGE_SEND Dead", 409, "khong con phi thuyen")
    expect(d1, "CHALLENGE_SEND Red", 409, "khong con phi thuyen")
    print("[PASS] 2. CHALLENGE_SEND validation (400/403/404/409)")

    # 3. No match yet
    expect(r1, "BATTLE_STATUS", 404)
    expect(lone, "BATTLE_STATUS", 404)
    expect(r1, "ATTACK b1 CANNON30", 409)
    expect(r1, "BATTLE_SURRENDER", 409)
    expect(lone, "BATTLE_SURRENDER", 404)
    print("[PASS] 3. BATTLE_STATUS / ATTACK / BATTLE_SURRENDER outside a match")

    # Green temporarily forms a two-pilot squad to exercise equal-size invite conflicts.
    expect(r1, "CHALLENGE_SEND Green", 409, "Squad sizes must match")
    expect(g1, "CHALLENGE_SEND Red", 409, "Squad sizes must match")
    expect(g1, "TEAM_INVITE lone", 200)
    expect(lone, "TEAM_ACCEPT_INVITE Green", 200)
    # 4. Sending a challenge + 210 push to the whole target team
    expect(r1, "CHALLENGE_SEND Blue", 200)
    notes_with(b1, "CHALLENGE", "Red", "CHALLENGE_ACCEPT Red")
    notes_with(b2, "CHALLENGE", "Red")
    expect(r1, "CHALLENGE_SEND Blue", 409, "truoc do")
    expect(g1, "CHALLENGE_SEND Blue", 409, "loi moi thach dau khac")
    expect(b1, "CHALLENGE_SEND Red", 409, "CHALLENGE_ACCEPT Red")
    assert "Thach dau cho duyet: Red" in expect(b1, "TEAM_INFO", 200)
    print("[PASS] 4. CHALLENGE_SEND + 210 push + duplicate/conflict checks")

    # 5. CHALLENGE_DECLINE
    expect(g1, "CHALLENGE_SEND Red", 200)
    notes_with(r1, "CHALLENGE", "Green")
    expect(r2, "CHALLENGE_DECLINE Green", 403)
    expect(r1, "CHALLENGE_DECLINE Blue", 404)
    expect(r1, "CHALLENGE_DECLINE", 400)
    expect(r1, "CHALLENGE_DECLINE Green", 200)
    notes_with(g1, "tu choi", "Red")
    expect(r1, "CHALLENGE_DECLINE Green", 404)
    print("[PASS] 5. CHALLENGE_DECLINE + 210 notice to challenger leader")

    expect(lone, "TEAM_LEAVE", 200)

    # 6. CHALLENGE_ACCEPT validation and match start
    expect(b1, "CHALLENGE_ACCEPT Green", 404)
    expect(b2, "CHALLENGE_ACCEPT Red", 403)
    expect(b1, "CHALLENGE_ACCEPT", 400)
    for pilot in (r1, r2, b1, b2):
        expect(pilot, "TEAM_READY 1", 200)
    expect(b1, "CHALLENGE_ACCEPT Red", 200, "Tran #0")
    for cl in (r1, r2, b2):
        notes_with(cl, "BATTLE_START", "Red", "Blue")
    lst = expect(g1, "TEAM_LIST", 200)
    assert "DANG DAU" in lst and "Green (Leader: g1, 1/3, SAN SANG)" in lst, lst
    assert "Thach dau cho duyet: Khong co" in expect(b1, "TEAM_INFO", 200)
    expect(b2, "TEAM_LEAVE", 409)
    expect(r1, "TEAM_KICK r2", 409)
    expect(g1, "CHALLENGE_SEND Red", 409, "dang trong tran")
    expect(r1, "CHALLENGE_SEND Green", 409)
    expect(b1, "CHALLENGE_ACCEPT Red", 409)
    print("[PASS] 6. CHALLENGE_ACCEPT creates match, locks both teams")

    # 7. BATTLE_STATUS
    st = expect(r2, "BATTLE_STATUS", 200, "Tran #0", "Doi 'Red' (con 2/2 tau)", "Doi 'Blue' (con 2/2 tau)")
    assert "b1[HP 1000/1000, Armor 500]" in st and "b2[HP 15/1000, Armor 0]" in st, st
    assert "Vu khi cua ban" in st, st
    expect(g1, "BATTLE_STATUS", 404)
    print("[PASS] 7. BATTLE_STATUS shows HP/Armor of both teams")

    # 8. ATTACK validation
    expect(r1, "ATTACK", 400)
    expect(r1, "ATTACK b1", 400)
    expect(r1, "ATTACK b1 BANANA", 400)
    expect(r1, "ATTACK r2 CANNON30", 400, "cung doi")
    expect(r1, "ATTACK r1 CANNON30", 400)
    expect(r1, "ATTACK g1 CANNON30", 404)
    expect(r1, "ATTACK ghost CANNON30", 404)
    expect(r2, "ATTACK b1 CANNON30", 409, "Wait for your turn")
    expect(b1, "BATTLE_PASS", 409, "Wait for your turn")
    expect(g1, "ATTACK b1 CANNON30", 409)
    print("[PASS] 8. ATTACK validation (syntax, teammates, outsiders, ammo)")

    # 9. Armor absorbs damage point for point
    accounts = workdir / "data" / "accounts.txt"
    blocked_path = accounts.with_suffix(".txt.tmp")
    before = accounts.read_bytes()
    blocked_path.mkdir()
    try:
        expect(r1, "ATTACK b1 CANNON30", 500)
        assert accounts.read_bytes() == before
        expect(r1, "BATTLE_STATUS", 200, "b1[HP 1000/1000, Armor 500]", "Phao30mm 1 (50 vien)")
    finally:
        blocked_path.rmdir()
    resp = expect(r1, "ATTACK b1 cannon30", 200, "Dam 200", "giap hap thu 200", "HP -0",
                  "HP 1000/1000, Armor 300", "CANNON30 con lai: 49")
    for cl in (r2, b1, b2):
        notes_with(cl, "BATTLE_HIT", "'r1'", "'b1'", "CANNON30")
    no_notes(r1, "BATTLE_HIT")

    expect(r1, "ATTACK b1 MISSILE", 409, "Wait for your turn")
    expect(b1, "BATTLE_PASS", 200)
    expect(r2, "ATTACK b1 CANNON30", 403, "Het dan")
    expect(r2, "ATTACK b1 LASER", 403, "khong co phao laze")
    expect(r2, "ATTACK b1 MISSILE", 403, "Het ten lua")
    expect(r2, "BATTLE_PASS", 200)
    expect(b2, "BATTLE_PASS", 200)
    expect(r1, "ATTACK b1 MISSILE", 200, "Dam 950", "giap hap thu 300", "HP -650",
           "HP 350/1000, Armor 0", "MISSILE con lai: 3")
    notes_with(b1, "BATTLE_HIT", "MISSILE", "HP 350/1000")
    print("[PASS] 9. CANNON30/MISSILE damage + Armor absorption + 210 broadcast")

    # 10. Destroying a ship (HP clamps at 0)
    expect(b1, "BATTLE_PASS", 200)
    expect(r2, "BATTLE_PASS", 200)
    expect(b2, "BATTLE_PASS", 200)
    expect(r1, "ATTACK b2 LASER", 200, "Dam 400", "HP -15", "HP 0/1000", "DA BI HA", "LASER con lai: 9")
    notes_with(b2, "BATTLE_HIT", "DA BI HA")
    expect(b2, "ATTACK r1 CANNON30", 403, "da bi ha")
    expect(r1, "ATTACK b2 CANNON30", 409, "Wait for your turn")
    st = expect(b1, "BATTLE_STATUS", 200, "Doi 'Blue' (con 1/2 tau)")
    assert "b2[HP 0/1000, Armor 0, DA BI HA]" in st, st
    print("[PASS] 10. Ship destruction, HP floor 0, dead ships cannot fire / be hit")

    # 10b. No healing mid-match: a destroyed ship must stay out of the fight
    expect(b2, "SHIP_REPAIR 1000", 409, "trong tran dau")
    expect(b1, "SHIP_REPAIR 10", 409, "trong tran dau")
    expect(r1, "SHOP_BUY ARMOR_BASIC", 409, "trong tran dau")
    expect(r1, "SHOP_BUY BANANA", 400)
    expect(r1, "SHOP_BUY AMMO30", 200)  # resupplying ammo is still allowed
    expect(b2, "ATTACK r1 CANNON30", 403, "da bi ha")
    print("[PASS] 10b. SHIP_REPAIR / armor purchase blocked during a match, ammo allowed")

    # 11. Counter-attack from the other team
    expect(b1, "ATTACK r1 CANNON30", 200, "HP 800/1000")
    notes_with(r1, "BATTLE_HIT", "'b1'", "HP 800/1000")
    expect(b2, "BATTLE_SURRENDER", 403, "Doi truong")  # only the leader may surrender
    expect(g1, "BATTLE_SURRENDER", 409)                # Green is not in a match
    print("[PASS] 11. Counter-attack; BATTLE_SURRENDER is leader-only")

    # 12. Victory: last enemy ship destroyed -> match ends and unlocks both teams
    expect(r2, "BATTLE_PASS", 200)
    expect(b1, "BATTLE_PASS", 200)
    expect(r1, "ATTACK b2 CANNON30", 409, "da bi ha")
    resp = expect(r1, "ATTACK b1 MISSILE", 200, "HP 0/1000", "CHIEN THANG", "Thuong +1000 coin",
                  "So du: 5900")
    for cl in (r1, r2, b1, b2):
        notes_with(cl, "BATTLE_END", "Tran #0", "'Red' CHIEN THANG", "+1000 coin")
    lst = expect(g1, "TEAM_LIST", 200)
    assert "DANG DAU" not in lst, lst
    expect(r1, "BATTLE_STATUS", 404)
    expect(b1, "ATTACK r1 CANNON30", 409)
    expect(r1, "CHALLENGE_SEND Blue", 409, "khong con phi thuyen")
    print("[PASS] 12. Victory detection, BATTLE_END broadcast, match released")

    # 13. Persistence of ship state after every shot
    r1s, b1s, b2s = read_ship(workdir, "r1"), read_ship(workdir, "b1"), read_ship(workdir, "b2")
    assert (r1s["hp"], r1s["ammo30"], r1s["laser_charges"], r1s["missiles"]) == (800, 99, 9, 2), r1s
    assert (b1s["hp"], b1s["armor"], b1s["armor_layers"], b1s["ammo30"]) == (0, 0, 0, 49), b1s
    assert b2s["hp"] == 0, b2s
    # Victory reward: +1000 for EVERY member of the winning team (r1: 5000 - 100 ammo + 1000)
    assert r1s["coins"] == 5900 and read_ship(workdir, "r2")["coins"] == 1000, r1s
    assert b1s["coins"] == 0 and b2s["coins"] == 0, (b1s, b2s)
    print("[PASS] 13. Ship state + victory reward persisted to accounts.txt")

    # 14. Match slot reuse + repair + armor re-purchase after depletion
    expect(r1, "TEAM_KICK r2", 200)  # Change to 1v1 after the 2v2 battle.
    expect(r1, "CHALLENGE_SEND Green", 200)
    g1.drain_notifications()
    for pilot in (r1, g1):
        expect(pilot, "TEAM_READY 1", 200)
    expect(g1, "CHALLENGE_ACCEPT Red", 200, "Tran #0")
    expect(r1, "ATTACK g1 MISSILE", 200, "HP 50/1000")
    expect(g1, "BATTLE_PASS", 200)
    expect(r1, "ATTACK g1 MISSILE", 200, "HP 0/1000", "CHIEN THANG", "So du: 6900")
    notes_with(g1, "BATTLE_END", "'Red' CHIEN THANG")
    assert read_ship(workdir, "g1")["coins"] == 0
    expect(b1, "SHIP_REPAIR 1000", 403)  # b1 has 0 coins
    expect(r1, "SHIP_REPAIR 200", 200, "HP: 1000/1000")
    print("[PASS] 14. Match slot reused after release, post-battle repair")

    # 15. Team can leave/kick again once the match has ended
    expect(b2, "TEAM_LEAVE", 200)
    print("[PASS] 15. Team lifecycle unlocked after match")
    for cl in c.values():
        cl.drain_notifications()

    # 16. A disbanded challenger's invite is cancelled, even if the name is reused
    expect(lone, "TEAM_CREATE Ghost", 201)
    expect(lone, "CHALLENGE_SEND Red", 200)
    notes_with(r1, "CHALLENGE", "Ghost")
    expect(lone, "TEAM_LEAVE", 200, "giai tan")
    notes_with(r1, "CHALLENGE", "Ghost", "bi huy")
    assert "Thach dau cho duyet: Khong co" in expect(r1, "TEAM_INFO", 200)
    expect(r2, "TEAM_CREATE Ghost", 201)
    expect(r1, "CHALLENGE_ACCEPT Ghost", 404)
    print("[PASS] 16. Challenge from a disbanded team is cancelled (no name reuse hijack)")

    # 17. Cannot accept a challenge from a team with nobody online
    expect(r2, "CHALLENGE_SEND Red", 200)
    r1.drain_notifications()
    expect(r2, "LOGOUT", 200)
    expect(r1, "CHALLENGE_ACCEPT Ghost", 409, "truc tuyen")
    expect(r2, "LOGIN r2 pw", 200)
    for pilot in (r1, r2):
        expect(pilot, "TEAM_READY 1", 200)
    expect(r1, "CHALLENGE_ACCEPT Ghost", 200)
    r2.drain_notifications()
    print("[PASS] 17. CHALLENGE_ACCEPT requires an online challenger")

    # 18. Abrupt disconnect of a team's last online pilot -> forfeit, match released
    r2.sock.close()
    notes_with(r1, "BATTLE_END", "Ghost", "bo cuoc", "'Red' CHIEN THANG")
    expect(r1, "BATTLE_STATUS", 404)
    assert "DANG DAU" not in expect(r1, "TEAM_LIST", 200)
    print("[PASS] 18. Abrupt disconnect -> forfeit, both teams unlocked")

    # 19. LOGOUT mid-match also counts as leaving: the remaining team wins
    r2b = TestClient("r2b", port)
    c["r2b"] = r2b
    expect(r2b, "LOGIN r2 pw", 200)
    expect(r2b, "CHALLENGE_SEND Red", 200)
    r1.drain_notifications()
    for pilot in (r1, r2b):
        expect(pilot, "TEAM_READY 1", 200)
    expect(r1, "CHALLENGE_ACCEPT Ghost", 200)
    r2b.drain_notifications()
    expect(r1, "LOGOUT", 200)
    notes_with(r2b, "BATTLE_END", "'Red' bo cuoc", "'Ghost' CHIEN THANG")
    expect(r2b, "BATTLE_STATUS", 404)
    print("[PASS] 19. LOGOUT mid-match -> forfeit")

    # 19b. Winning by forfeit pays no reward (prevents coin farming with a throwaway team)
    assert read_ship(workdir, "r1")["coins"] == 6700, read_ship(workdir, "r1")
    assert read_ship(workdir, "r2")["coins"] == 1000, read_ship(workdir, "r2")
    print("[PASS] 19b. No victory reward when the opponent forfeits")

    # 20. BATTLE_SURRENDER: leader gives up, opponent wins immediately, no reward
    expect(r1, "LOGIN r1 pw", 200)
    expect(r1, "CHALLENGE_SEND Ghost", 200)
    notes_with(r2b, "CHALLENGE", "Red")
    for pilot in (r1, r2b):
        expect(pilot, "TEAM_READY 1", 200)
    expect(r2b, "CHALLENGE_ACCEPT Red", 200)
    notes_with(r1, "BATTLE_START", "Ghost")
    expect(r1, "BATTLE_SURRENDER", 200, "dau hang")
    notes_with(r1, "BATTLE_END", "'Red' dau hang", "'Ghost' CHIEN THANG")
    notes_with(r2b, "BATTLE_END", "'Red' dau hang", "'Ghost' CHIEN THANG", "khong duoc thuong")
    expect(r1, "BATTLE_STATUS", 404)
    expect(r1, "BATTLE_SURRENDER", 409)
    expect(r2b, "ATTACK r1 CANNON30", 409)
    assert "DANG DAU" not in expect(r1, "TEAM_LIST", 200)
    assert read_ship(workdir, "r2")["coins"] == 1000, read_ship(workdir, "r2")
    assert read_ship(workdir, "r1")["coins"] == 6700, read_ship(workdir, "r1")
    print("[PASS] 20. BATTLE_SURRENDER ends the match, opponent wins without reward")


if __name__ == "__main__":
    run()
