"""Exercise the server timers: tickets, invitations, challenges and account locks.

By default the suite uses `server_fast`, the same sources compiled with short timers (`make server_fast`).
"--production" uses the normal binary (about one minute).
"""
import re
import sys
import time

from harness import (FAST_SERVER_BIN, ROOT, SERVER_BIN, TestClient, all_at_once, expect, game_server, notes_with,
                     timers, workspace)

DOCUMENTED = {"RECOVERY_MS": 30000, "LOBBY_TTL_MS": 60000, "BATTLE_TURN_MS": 12000, "ACCOUNT_LOCK_SECONDS": 60,
              "SEND_STALL_MS": 10000, "HEARTBEAT_MS": 10000, "UPLOAD_TICKET_MS": 300000,
              "PORTAL_IDLE_MS": 600000, "VAULT_IDLE_MS": 60000, "STP_IDLE_MS": 30000}


def run(binary, limits):
    recovery, lobby = limits["RECOVERY_MS"] / 1000, limits["LOBBY_TTL_MS"] / 1000
    with workspace() as root, game_server(root, binary=binary) as port:
        accounts = root / "data/accounts.txt"
        players = [TestClient(name, port) for name in "abcdef"]
        a, b, c, d, e, f = players
        all_at_once(players, "REGISTER {} pass", 201)
        all_at_once(players[:5], "LOGIN {} pass", 200)
        for p in (a, b, c, d):
            expect(p, f"TEAM_CREATE {p.name}", 201)
            expect(p, "TEAM_READY 1", 200)
        expect(a, "CHALLENGE_SEND b", 200)
        expect(b, "CHALLENGE_ACCEPT a", 200)

        # 4 wrong passwords lock the account; the lock ends by itself and the file says so.
        for _ in range(4):
            expect(f, "LOGIN f wrong", 401)
        locked_at = time.monotonic()
        expect(f, "LOGIN f pass", 429)

        expect(c, "TEAM_INVITE e", 200)
        expect(d, "CHALLENGE_SEND c", 200)
        expect(c, "CHALLENGE_DECLINE d", 200)
        expect(d, "CHALLENGE_SEND c", 409, "vua tu choi")
        expect(c, "CHALLENGE_SEND d", 200)
        expect(e, "TEAM_REQUEST d", 200)
        sent_at = time.monotonic()
        key = expect(a, "SESSION", 200).split()[2]
        a.sock.close()
        lost_at = time.monotonic()
        notes_with(b, "roi mang")
        expect(b, "BATTLE_STATUS", 200)

        # Nobody sends a command here: the server itself must end the match on time.
        b.sock.settimeout(recovery + 5)
        while "BATTLE_END" not in b.recv_line():
            pass
        waited = time.monotonic() - lost_at
        assert recovery - 0.2 <= waited <= recovery + 1.5, f"forfeit after {waited:.2f}s"
        expect(b, "STATUS", 200, "Coins: 0")
        back = TestClient("back", port)
        expect(back, "RESUME " + key, 401)
        back.close()

        def wait_until(moment):
            time.sleep(max(0, moment - time.monotonic()))

        for moment, check in sorted([
            (locked_at + limits["ACCOUNT_LOCK_SECONDS"] + 1.2, "lock"),
            (sent_at + lobby + 0.3, "lobby"),
        ]):
            wait_until(moment)
            if check == "lock":
                row = [r.split() for r in accounts.read_text().splitlines() if r.startswith("f ")][0]
                assert row[11:] == ["1", "0"], row
                expect(f, "LOGIN f pass", 200)
            else:
                # Both ends of an offer are told, once
                invitation, request = "Loi moi 'e' gia nhap doi 'c'", "Don cua 'e' xin gia nhap doi 'd'"
                challenge = "CHALLENGE | Loi thach dau cua doi 'c' gui doi 'd'"
                for p, *offers in ((c, invitation, challenge), (d, request, challenge), (e, invitation, request)):
                    for offer in offers:
                        p.line(f"210 {offer} da het han.")
                    p.drain_notifications()
                    assert sum("het han" in line for line in p.feed) == len(offers), p.feed
                expect(e, "TEAM_ACCEPT_INVITE c", 404)
                expect(d, "CHALLENGE_ACCEPT c", 404)
                expect(d, "TEAM_APPROVE e", 404)
                expect(d, "TEAM_INFO", 200, "Xin gia nhap: Khong co", "Thach dau cho duyet: Khong co")
                expect(d, "CHALLENGE_SEND c", 200)      # a refusal counts as long as the challenge would have waited
        for p in players[1:]:
            p.close()


def check_build():
    """server_fast shares every object file that uses no timer; a file missing from TIMED would keep real timers."""
    assert {name: timers(fast=False)[name] for name in DOCUMENTED} == DOCUMENTED
    makefile = (ROOT / "Makefile").read_text(encoding="utf-8").replace("\\\n", " ")
    timed = re.search(r"^TIMED = (.*)$", makefile, re.M)[1].split()
    uses = re.compile("|".join([*DOCUMENTED, "HEARTBEAT_SUSPECT_MS"]))
    found = [source.relative_to(ROOT).with_suffix("").as_posix() for folder in ("common", "src/server", "src/services")
             for source in sorted((ROOT / folder).glob("*.c")) if uses.search(source.read_text(encoding="utf-8"))]
    assert set(found) <= set(timed), f"TIMED in the Makefile needs: {' '.join(found)}"


if __name__ == "__main__":
    check_build()
    production = "--production" in sys.argv
    run(SERVER_BIN if production else FAST_SERVER_BIN, timers(fast=not production))
    print("Ticket, forfeit, invitation, challenge and account lock expiry passed.")
