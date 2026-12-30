"""Authentication, lobby and reconnect integration tests over real sockets."""
import hashlib
from pathlib import Path
import re
import socket
import subprocess
from tempfile import TemporaryDirectory
import time

from harness import (FAST_SERVER_BIN, SERVER_BIN, TestClient, account, expect, free_port, game_server, notes_with,
                     run_parts, sign_in, timers, workspace)


def lobby():
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "data").mkdir()
        db = root / "data/accounts.txt"
        stats = "500 1000 50 1 50 1 10 2 1"
        db.write_text(f"one secret {stats}\n", encoding="ascii")
        with game_server(root) as port:
            a, b, c = [TestClient(n, port) for n in ("one", "two", "three")]
            expect(a, "LOGIN one secret", 200)
            expect(b, "LOGIN one secret", 409)
            expect(b, "REGISTER two secret", 201)
            expect(b, "LOGIN two secret", 200)
            rows = db.read_text().splitlines()[1:]
            assert "secret" not in db.read_text() and rows[0].endswith(stats + " 1 0"), rows[0]
            hashes = [r.split()[1] for r in rows]
            assert hashes[0] != hashes[1]
            for record in hashes:
                algo, count, value = record.split("$")
                assert algo == "pbkdf2-sha256" and int(count) == 600000
                salt = bytes.fromhex(value[:32])
                assert hashlib.pbkdf2_hmac("sha256", b"secret", salt, int(count)).hex() == value[32:]
            expect(c, "REGISTER three pw", 201)
            for _ in range(4):      # more than 3 wrong passwords in a row
                expect(c, "LOGIN three wrong", 401)
            expect(c, "LOGIN three pw", 429, "bi khoa")
            locked = [r.split() for r in db.read_text().splitlines() if r.startswith("three ")][0]
            assert locked[11] == "0" and int(locked[12]) > 0, locked
            expect(a, "TEAM_CREATE A", 201)
            expect(a, "TEAM_READY 1", 200)
            expect(a, "TEAM_INVITE two", 200)
            expect(b, "TEAM_ACCEPT_INVITE A", 200)
            expect(b, "TEAM_INFO", 200, "2v2", "one=Online/Not ready")
            expect(a, "TEAM_READY 1", 200)
            notes_with(b, "LOBBY", "one Ready")
            expect(a, "TEAM_READY 0", 200)
            notes_with(b, "one Not ready")
            expect(a, "TEAM_READY 1", 200)
            expect(a, "TEAM_KICK two", 200)
            expect(a, "TEAM_INFO", 200, "one=Online/Not ready")
            expect(a, "TEAM_READY 1", 200)
            expect(b, "TEAM_REQUEST A", 200)
            expect(a, "TEAM_APPROVE two", 200)
            expect(a, "TEAM_INFO", 200, "one=Online/Not ready")
            expect(a, "TEAM_READY 1", 200)
            expect(b, "TEAM_LEAVE", 200)
            expect(a, "TEAM_INFO", 200, "1v1", "one=Online/Not ready")
            expect(b, "TEAM_CREATE B", 201)
            expect(a, "CHALLENGE_SEND B", 200)
            expect(b, "CHALLENGE_ACCEPT A", 409, "san sang")
            for pilot in (a, b):
                expect(pilot, "TEAM_READY 1", 200)
            expect(b, "CHALLENGE_ACCEPT A", 200)
            old = expect(a, "SESSION", 200).split()[2]
            expect(c, "RESUME " + old, 409)      # a ticket cannot take a healthy session away
            expect(a, "ATTACK two CANNON30", 200)
            a.sock.close()
            notes_with(b, "roi mang")
            expect(b, "ATTACK one CANNON30", 200)
            fresh = expect(c, "RESUME " + old, 200).split()[2]
            assert fresh != old
            expect(c, "STATUS", 200, "Team: A", "HP: 850/", "Armor: 0", "49 vien", "Coins: 500")
            # The rival did not get free shots meanwhile: turn 3 was kept for the returning pilot
            expect(c, "BATTLE_STATUS UI", 200, "one 850 0", "two 800 0", "TURN 3 one")
            c.sock.close()
            notes_with(b, "roi mang")
            d = TestClient("back", port)
            expect(d, "RESUME " + old, 401)
            expect(d, "RESUME " + fresh, 200)
            current = expect(d, "SESSION", 200).split()[2]
            expect(d, "LOGOUT", 200)
            expect(d, "RESUME " + current, 401)
            expect(b, "BATTLE_STATUS", 404)
            d.close()
            b.close()
        with game_server(root) as port:
            a = TestClient("restart", port)
            expect(a, "LOGIN one secret", 200)
            expect(a, "STATUS", 200, "HP: 850/", "49 vien")
            a.close()


def homework_accounts():
    """A file with rows "UserID Password Status" (HW5.1) is accepted as it is and upgraded in place."""
    with workspace("ann pw 1\nbob pw 0\n") as root:
        db = root / "data/accounts.txt"
        with game_server(root) as port:
            ann, bob = TestClient("ann", port), TestClient("bob", port)
            expect(ann, "LOGIN ann pw", 200, "Coins: 0")
            expect(ann, "STATUS", 200, "HP: 1000/1000 | Armor: 0 (0/2 lop)", "Phao30mm: 1 (50 vien)")
            expect(bob, "LOGIN bob pw", 429, "bi khoa")
        rows = {fields[0]: fields for fields in map(str.split, db.read_text().splitlines()[1:])}
        assert {name: len(fields) for name, fields in rows.items()} == {"ann": 13, "bob": 13}, rows
        assert all(fields[1].startswith("pbkdf2-sha256$") for fields in rows.values()), rows
        assert rows["ann"][11:] == ["1", "0"] and rows["bob"][11:] == ["0", "0"], rows
        # Status 0 without a time stays locked until somebody edits the file
        with game_server(root) as port:
            expect(TestClient("bob", port), "LOGIN bob pw", 429, "bi khoa")
        db.write_text(db.read_text().replace(" ".join(rows["bob"]), " ".join(rows["bob"][:11] + ["1", "0"])))
        with game_server(root) as port:
            expect(TestClient("bob", port), "LOGIN bob pw", 200)

        # A row of the full format that lost its end is damage, not homework format: nothing is guessed or rewritten
        broken = db.read_text().replace(" ".join(rows["ann"]), " ".join(rows["ann"][:2] + ["1"]))
        db.write_text(broken)
        refused = subprocess.run([str(SERVER_BIN), str(free_port()), "--services", "off"], cwd=root, capture_output=True,
                                 timeout=20)
        assert refused.returncode == 1 and b"Dong 2 cua data/accounts.txt" in refused.stderr, refused
        assert db.read_text() == broken


def own_address():
    """This computer's address in the local network; None without a network. Connecting a UDP socket sends nothing."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.connect(("192.0.2.1", 9))
            return probe.getsockname()[0]
        except OSError:
            return None


def questions_of_services():
    """AUTH and TICKET_CHECK serve PORTAL, OBSERVER and ARCHIVE on the same machine, and nobody else."""
    rows = account("ann") + account("bob") + account("cat")
    with workspace(rows) as root, game_server(root, binary=FAST_SERVER_BIN) as port:
        ann, bob = sign_in(port, "ann", "bob")
        service = TestClient("service", port)
        expect(service, "AUTH ann pw", 200, "AUTH ann")
        expect(service, "STATUS", 401)          # a question, not a login
        expect(service, "AUTH ann", 400)
        expect(service, "AUTH nobody pw", 401)

        # Wrong passwords count together, wherever they are typed; open sessions are not affected
        for _ in range(2):
            expect(service, "AUTH bob wrong", 401)
            expect(TestClient("guess", port), "LOGIN bob wrong", 401)
        expect(service, "AUTH bob pw", 429, "bi khoa")
        expect(bob, "STATUS", 200, "User: bob")

        expect(service, "TICKET", 401)
        first = expect(ann, "TICKET", 200).split()[2]
        assert re.fullmatch("[0-9a-f]{48}", first), first
        expect(service, "TICKET_CHECK " + first, 200, "TICKET_CHECK ann")
        second = expect(ann, "TICKET", 200).split()[2]
        issued = time.monotonic()
        expect(service, "TICKET_CHECK " + first, 404)
        expect(service, "TICKET_CHECK " + second, 200, "TICKET_CHECK ann")
        session = expect(ann, "SESSION", 200).split()[2]
        for wrong in ("", "0" * 48, second[:-1], second + "0", session):
            expect(service, "TICKET_CHECK " + wrong, 404)
        expect(TestClient("thief", port), "RESUME " + second, 401)
        time.sleep(max(0, issued + timers(fast=True)["UPLOAD_TICKET_MS"] / 1000 + 0.2 - time.monotonic()))
        expect(service, "TICKET_CHECK " + second, 404)

        # Whoever leaves on purpose takes the ticket along
        for goodbye, code in (("LOGOUT", 200), ("QUIT", 221)):
            cat, = sign_in(port, "cat")
            ticket = expect(cat, "TICKET", 200).split()[2]
            expect(service, "TICKET_CHECK " + ticket, 200, "TICKET_CHECK cat")
            expect(cat, goodbye, code)
            expect(service, "TICKET_CHECK " + ticket, 404)
            cat.vanish()

        address = own_address()
        if address:
            outsider = TestClient("outsider", port, address)
            for command in ("AUTH ann pw", "TICKET_CHECK " + second):
                expect(outsider, command, 403)
            for command in ("STATS ann", "LEADERBOARD", "WATCH 1"):
                expect(outsider, command, 401)
        else:
            print("no network: requests from another address not checked")


if __name__ == "__main__":
    run_parts(__file__, {"lobby": lobby, "homework_accounts": homework_accounts,
                         "questions_of_services": questions_of_services},
              "Session, authentication and lobby checks passed.")
