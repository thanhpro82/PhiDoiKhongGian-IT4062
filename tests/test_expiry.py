"""Exercise the production timers together (takes about one minute)."""
from pathlib import Path
from tempfile import TemporaryDirectory
import time

from test_battle import game_server, expect, notes_with
from test_team import TestClient


def run():
    with TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "data").mkdir()
        with game_server(root) as port:
            players = [TestClient(name, port) for name in "abcde"]
            a, b, c, d, e = players
            for p in players:
                expect(p, f"REGISTER {p.name} pass", 201)
                expect(p, f"LOGIN {p.name} pass", 200)
                if p != e:
                    expect(p, f"TEAM_CREATE {p.name}", 201)
                    expect(p, "TEAM_READY 1", 200)
            expect(c, "TEAM_INVITE e", 200)
            expect(c, "CHALLENGE_SEND d", 200)
            expect(a, "CHALLENGE_SEND b", 200)
            expect(b, "CHALLENGE_ACCEPT a", 200)
            key = expect(a, "SESSION", 200).split()[2]
            a.sock.close()
            notes_with(b, "roi mang")
            expect(b, "BATTLE_STATUS", 200)
            time.sleep(31)
            expect(b, "BATTLE_STATUS", 404)
            expect(b, "STATUS", 200, "Coins: 0")
            back = TestClient("back", port)
            expect(back, "RESUME " + key, 401)
            back.close()
            time.sleep(30)
            expect(e, "TEAM_ACCEPT_INVITE c", 404)
            expect(d, "CHALLENGE_ACCEPT c", 404)
            for p in players[1:]:
                p.close()
    print("Ticket, invitation and challenge expiry passed.")


if __name__ == "__main__":
    run()
