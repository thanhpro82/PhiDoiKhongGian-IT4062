#!/usr/bin/env python3
"""Exercise issues #7 and #8 over TCP with disposable account data."""

from contextlib import contextmanager
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from test_team import SERVER_BIN, TestClient


ROOT = Path(__file__).resolve().parents[1]
REWARDS = {"BRONZE": 150, "SILVER": 500, "GOLD": 2000}


@contextmanager
def connect(binary, workdir):
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]

    with subprocess.Popen(
        [str(binary), str(port)], cwd=workdir, stdout=subprocess.DEVNULL
    ) as process:
        try:
            deadline = time.monotonic() + 8
            while True:
                try:
                    client = TestClient("economy", port)
                    break
                except (ConnectionRefusedError, TimeoutError):
                    if process.poll() is not None or time.monotonic() >= deadline:
                        raise
                    time.sleep(0.05)
            try:
                yield client
            finally:
                client.close()
        finally:
            process.terminate()


def expect(client, command, code, message=""):
    response = client.cmd(command)
    assert response.startswith(f"{code} ") and message in response, (command, response)
    return response


def run(binary):
    with tempfile.TemporaryDirectory() as temporary:
        workdir = Path(temporary)
        data = workdir / "data"
        data.mkdir()
        accounts = data / "accounts.txt"
        accounts.write_text("buyer pass 20000 900 0 1 50 0 0 0 0\n"
                            "poor pass 99 800 0 1 50 0 0 0 0\n", encoding="ascii")
        questions = data / "questions.txt"
        shutil.copyfile(ROOT / "data" / "questions.txt", questions)
        answers = {}
        for row in questions.read_text(encoding="utf-8").splitlines():
            if not row or row.startswith("#"):
                continue
            tier, question, answer = row.split("|")
            answers[tier, question] = answer

        def open_chest(client, tier):
            response = expect(client, f"CHEST_OPEN {tier.lower()}", 200)
            header, actual_tier, reward, question = response.split("|", 3)
            assert (header, actual_tier, reward) == ("200 QUESTION", tier, str(REWARDS[tier]))
            return answers[tier, question]

        with connect(binary, workdir) as client:
            for command in ("CHEST_OPEN GOLD", "CHEST_ANSWER B", "SHOP_BUY AMMO30", "SHIP_REPAIR 1"):
                expect(client, command, 401)
            expect(client, "LOGIN buyer pass", 200, "Coins: 20000")
            expect(client, "CHEST_OPEN UNKNOWN", 400)
            coins = 20000
            for tier, reward in REWARDS.items():
                expect(client, "CHEST_ANSWER A", 409)
                open_chest(client, tier)
                expect(client, "CHEST_ANSWER wrong answer", 200, "Tra loi sai")
                expect(client, "CHEST_ANSWER A", 409)
                expect(client, "STATUS", 200, f"Coins: {coins} |")
                answer = open_chest(client, tier)
                # No reroll: a chest with an unanswered question blocks opening another one
                expect(client, "CHEST_OPEN BRONZE", 409, "chua tra loi")
                expect(client, "CHEST_ANSWER", 400)
                expect(client, f"CHEST_ANSWER\t{answer.swapcase()}  ", 200, f"+{reward} coin")
                expect(client, f"CHEST_ANSWER {answer}", 409)
                coins += reward
                expect(client, "STATUS", 200, f"Coins: {coins} |")

            # Every question in a tier is visited once before a new cycle;
            # signing out must not clear the account's history.
            seen = []
            total = sum(t == "GOLD" for t, q in answers)
            for i in range(total * 2):
                line = expect(client, "CHEST_OPEN GOLD", 200)
                question = line.split("|", 3)[3]
                if seen:
                    assert question != seen[-1], "Consecutive duplicate"
                seen.append(question)
                expect(client, "CHEST_ANSWER wrong answer", 200)
                if i == 2:
                    expect(client, "LOGOUT", 200)
                    expect(client, "LOGIN buyer pass", 200)
            assert len(set(seen[total-2:2*total-2])) == total, seen

            # Block the temporary save file to check rollback and a safe retry.
            blocked_save = data / "accounts.txt.tmp"
            blocked_save.mkdir()
            before = accounts.read_bytes()
            answer = open_chest(client, "BRONZE")
            expect(client, f"CHEST_ANSWER {answer}", 500)
            expect(client, "SHOP_BUY AMMO30", 500)
            expect(client, "SHIP_REPAIR 10", 500)
            assert accounts.read_bytes() == before
            expect(client, "STATUS", 200, "Coins: 22650 | HP: 900/1000")
            expect(client, "STATUS", 200, "Phao30mm: 1 (50 vien)")
            blocked_save.rmdir()
            expect(client, f"CHEST_ANSWER {answer}", 200, "+150 coin")

            expect(client, "SHOP_BUY POWER", 409)
            expect(client, "SHOP_BUY UNKNOWN", 400)
            for item, quantity, cost in (
                ("AMMO30", 1, 100), ("LASER", 3, 900), ("POWER", 1, 100),
                ("MISSILE", 4, 1500), ("ARMOR_BASIC", 1, 1000),
                ("ARMOR_REINFORCED", 1, 2000),
            ):
                for _ in range(quantity):
                    expect(client, f"SHOP_BUY {item}", 200, f"gia {cost} coin")
            for item in ("LASER", "MISSILE", "ARMOR_BASIC", "ARMOR_REINFORCED"):
                expect(client, f"SHOP_BUY {item}", 409)
            for amount in ("0", "-1", "12hp", "9999999999999999", "12 34"):
                expect(client, f"SHIP_REPAIR {amount}", 400)
            expect(client, "SHIP_REPAIR 30", 200, "Da sua 30 HP voi gia 30 coin")
            expect(client, "SHIP_REPAIR 5000", 200, "Da sua 70 HP voi gia 70 coin")
            expect(client, "SHIP_REPAIR 1", 409)
            expect(client, "LOGOUT", 200)
            expect(client, "LOGIN poor pass", 200)
            expect(client, "SHOP_BUY AMMO30", 403)
            expect(client, "SHIP_REPAIR 100", 403)
            expect(client, "STATUS", 200, "Coins: 99 | HP: 800/1000")

        with connect(binary, workdir) as client:
            expect(client, "LOGIN buyer pass", 200, "Coins: 10800")
            expect(client, "STATUS", 200, "HP: 1000/1000 | Armor: 2000 (2/2 lop)")
            expect(client, "STATUS", 200, "Phao30mm: 1 (100 vien) | PhaoLaze: 3 (10 lan ban) | TenLua: 4/4")
            expect(client, "CHEST_ANSWER A", 409)

    print("Economy end-to-end tests passed.")


if __name__ == "__main__":
    run(Path(sys.argv[1] if len(sys.argv) > 1 else SERVER_BIN).resolve())
