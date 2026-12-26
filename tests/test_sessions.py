"""Authentication, lobby and reconnect integration tests over real sockets."""
import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory

from test_battle import game_server, expect, notes_with
from test_team import TestClient


def run():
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
            assert "secret" not in db.read_text() and rows[0].endswith(stats)
            hashes = [r.split()[1] for r in rows]
            assert hashes[0] != hashes[1]
            for record in hashes:
                algo, count, value = record.split("$")
                assert algo == "pbkdf2-sha256" and int(count) == 600000
                salt = bytes.fromhex(value[:32])
                assert hashlib.pbkdf2_hmac("sha256", b"secret", salt, int(count)).hex() == value[32:]
            expect(c, "REGISTER three pw", 201)
            for _ in range(5):
                expect(c, "LOGIN three wrong", 401)
            expect(c, "LOGIN three pw", 429)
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
            expect(b, "TEAM_LEAVE", 200)
            expect(a, "TEAM_INFO", 200, "1v1", "one=Online/Not ready")
            expect(b, "TEAM_CREATE B", 201)
            expect(a, "CHALLENGE_SEND B", 200)
            expect(b, "CHALLENGE_ACCEPT A", 409, "ready")
            for pilot in (a, b):
                expect(pilot, "TEAM_READY 1", 200)
            expect(b, "CHALLENGE_ACCEPT A", 200)
            old = expect(a, "SESSION", 200).split()[2]
            expect(c, "RESUME " + old, 401)
            expect(a, "ATTACK two CANNON30", 200)
            a.sock.close()
            notes_with(b, "roi mang")
            expect(b, "ATTACK one CANNON30", 200)
            fresh = expect(c, "RESUME " + old, 200).split()[2]
            assert fresh != old
            expect(c, "STATUS", 200, "Team: A", "HP: 850/", "Armor: 0", "49 vien", "Coins: 500")
            expect(c, "BATTLE_STATUS UI", 200, "one 850 0", "two 800 0", "TURN 3 two")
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
    print("Session, authentication and lobby checks passed.")


if __name__ == "__main__":
    run()
