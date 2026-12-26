"""Play a two-on-two match against the C server with disposable data."""
from contextlib import ExitStack
from pathlib import Path
import shutil
import tempfile

from test_economy import ROOT, connect, expect
from test_team import SERVER_BIN, TestClient


def run():
    with tempfile.TemporaryDirectory() as folder, ExitStack() as stack:
        workdir = Path(folder)
        data = workdir / "data"
        data.mkdir()
        shutil.copyfile(ROOT / "data" / "questions.txt", data / "questions.txt")
        accounts = data / "accounts.txt"
        accounts.write_text(
            "a p 0 1000 0 1 1 1 1 2 0\n"
            "b p 0 1000 0 1 50 0 0 0 0\n"
            "c p 1000 400 500 1 50 0 0 0 1\n"
            "d p 0 100 0 1 50 0 0 0 0\n", encoding="ascii")
        a = stack.enter_context(connect(Path(SERVER_BIN), workdir))
        port = a.sock.getpeername()[1]
        b, c, d = [TestClient(name, port) for name in "bcd"]
        for client in (b, c, d):
            stack.callback(client.close)
        for cmd in ("CHALLENGE_SEND Foo", "CHALLENGE_ACCEPT Foo",
                    "CHALLENGE_DECLINE Foo", "BATTLE_STATUS", "ATTACK c LASER"):
            expect(a, cmd, 401)
        for pilot, client in zip("abcd", (a, b, c, d)):
            expect(client, f"LOGIN {pilot} p", 200)
        for leader, mate, name in [(a, b, "Nova"), (c, d, "Wave")]:
            expect(leader, f"TEAM_CREATE {name}", 201)
            expect(leader, f"TEAM_INVITE {mate.name}", 200)
            expect(mate, "TEAM_LIST UI", 200, "1 0 1 0 0")
            expect(mate, f"TEAM_ACCEPT_INVITE {name}", 200)

        expect(b, "CHALLENGE_SEND Wave", 403)
        expect(a, "CHALLENGE_SEND Nova", 400)
        expect(a, "CHALLENGE_SEND Wave", 200)
        expect(a, "CHALLENGE_SEND Wave", 409)
        expect(d, "CHALLENGE_ACCEPT Nova", 403)
        expect(c, "CHALLENGE_DECLINE Nova", 200)
        expect(c, "CHALLENGE_ACCEPT Nova", 404)
        expect(a, "CHALLENGE_SEND Wave", 200)
        expect(c, "CHALLENGE_ACCEPT Nova", 200)
        assert any("BATTLE_START" in note for note in b.drain_notifications())
        expect(b, "TEAM_LEAVE", 409)
        expect(a, "ATTACK b MISSILE", 404)
        expect(a, "ATTACK c UNKNOWN", 400)
        expect(b, "ATTACK c LASER", 403)
        expect(a, "ATTACK c CANNON30", 200)
        expect(a, "ATTACK c CANNON30", 403)
        expect(b, "BATTLE_STATUS", 200, "Wave 2 c 400 490 d 100 0")
        # Failed writes must restore both ships before a retry.
        block = data / "accounts.txt.tmp"
        block.mkdir()
        before = accounts.read_bytes()
        expect(a, "ATTACK c LASER", 500)
        assert accounts.read_bytes() == before
        expect(a, "BATTLE_STATUS", 200, "c 400 490")
        block.rmdir()
        expect(a, "ATTACK c LASER", 200)
        expect(a, "ATTACK c MISSILE", 200)
        expect(c, "STATUS", 200, "HP: 0/1000 | Armor: 0 (0/2 lop)")
        expect(c, "SHIP_REPAIR 100", 409)
        expect(c, "ATTACK a CANNON30", 409)
        expect(a, "ATTACK c MISSILE", 409)
        expect(a, "ATTACK d MISSILE", 200)
        notes = d.drain_notifications()
        assert any("BATTLE_END Nova defeated Wave" in note for note in notes)
        for client in (a, b, c, d):
            expect(client, "BATTLE_STATUS", 409)
        expect(c, "SHIP_REPAIR 100", 200)
        assert "a p 0 1000 0 1 0 1 0 0 0" in accounts.read_text()
        expect(c, "CHALLENGE_SEND Nova", 200)
        expect(a, "CHALLENGE_ACCEPT Wave", 200)
        print("Battle end-to-end tests passed.")


if __name__ == "__main__":
    run()
