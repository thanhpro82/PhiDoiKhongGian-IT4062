#!/usr/bin/env python3
"""Exercise issues #7 and #8 over TCP with disposable account data."""

from contextlib import contextmanager
from pathlib import Path
import os
import re
import shutil
import signal
import sys
import tempfile

from harness import (DETERMINISTIC, ROOT, SERVER_BIN, TestClient, account, expect, game_server, sign_in, start_server,
                     stop, workspace)


REWARDS = {"BRONZE": 150, "SILVER": 500, "GOLD": 2000}


@contextmanager
def connect(binary, workdir):
    with game_server(workdir, DETERMINISTIC, binary) as port:
        client = TestClient("economy", port)
        try:
            yield client
        finally:
            client.close()


def question_bank():
    """The sums in data/questions.txt are worked out again, so that no chest wants a wrong answer."""
    rows = [row.split("|") for row in (ROOT / "data/questions.txt").read_text(encoding="utf-8").splitlines()
            if row and not row.startswith("#")]
    assert len({question for _, question, _ in rows}) == len(rows), "a question stands there twice"
    sums = 0
    for _, question, answer in rows:
        if task := re.fullmatch(r"([\d +-]+) = \?(?: \((A\. .+)\))?", question):
            value = str(sum(map(int, task[1].replace("+ ", "").replace("- ", "-").split())))
            if task[2]:
                options = dict(option.split(". ") for option in task[2].split(" / "))
                assert list(options.values()).count(value) == 1, question
                answer = options[answer]
            assert answer == value, f"{question} The answer is {value}, not {answer}"
            sums += 1
    print(f"{len(rows)} questions, {sums} sums worked out again: every answer is right.")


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
            # What the interfaces show before a purchase: name -> cost, amount, damage per shot
            listed = {name: tuple(map(int, numbers)) for name, *numbers in
                      (entry.split() for entry in expect(client, "SHOP_LIST", 200).split(" | ")[1:])}
            assert listed == {
                "AMMO30": (100, 50, 200), "LASER": (900, 1, 400), "POWER": (100, 10, 400), "MISSILE": (800, 1, 950),
                "ARMOR_BASIC": (1000, 500, 0), "ARMOR_REINFORCED": (2500, 1500, 0), "REPAIR": (1, 1, 0),
                "LASER_EXTRA": (0, 0, 100), "DEFEND": (0, 400, 0), "CANNON_SLOTS": (0, 4, 0), "REWARD_WIN": (1000,),
                **{"REWARD_" + tier: (reward,) for tier, reward in REWARDS.items()}}, listed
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
                ("MISSILE", 4, 800), ("ARMOR_BASIC", 1, 1000),
                ("ARMOR_REINFORCED", 1, 2500),
            ):
                assert listed[item][0] == cost, item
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
            expect(client, "LOGIN buyer pass", 200, "Coins: 13100")
            expect(client, "STATUS", 200, "HP: 1000/1000 | Armor: 2000 (2/2 lop)")
            expect(client, "STATUS", 200, "Phao30mm: 1 (100 vien) | PhaoLaze: 3 (10 lan ban) | TenLua: 4/4")
            expect(client, "CHEST_ANSWER A", 409)

    print("Economy end-to-end tests passed.")


def fair(binary):
    """Every purchase rewrites the accounts file: a pilot who buys without pause must not keep the others waiting."""
    with workspace(account("buyer", coins=100000) + account("other", coins=100000)) as workdir:
        proc, port = start_server(workdir, DETERMINISTIC, binary)
        try:
            pilots = sign_in(port, "buyer", "other")
            for buyer, other in (pilots, pilots[::-1]):     # in one of the two rounds the buyer is served first
                proc.send_signal(signal.SIGSTOP)            # all requests are waiting when the server goes on
                os.waitpid(proc.pid, os.WUNTRACED)          # it has really stopped
                buyer.sock.sendall(b"SHOP_BUY AMMO30\n" * 32)
                other.sock.sendall(b"STATUS\n" * 32)
                proc.send_signal(signal.SIGCONT)
                for client in (buyer, other):
                    for _ in range(32):
                        assert client.recv_line(timeout=10).startswith("200 ")
        finally:
            proc.send_signal(signal.SIGCONT)
            stop(proc)
        log = re.findall(r"^\[CMD .* (SHOP_BUY|STATUS)$", (workdir / "server.log").read_text(), re.M)
        served = "".join("$" if command == "SHOP_BUY" else "." for command in log)
        assert served.count("$") == served.count(".") == 64, served
        for part in (served[:64], served[64:]):
            assert "$$." not in part, f"purchases ($) kept another pilot (.) waiting: {part}"
    print("One purchase per round: other pilots are served in between.")


if __name__ == "__main__":
    chosen = Path(sys.argv[1] if len(sys.argv) > 1 else SERVER_BIN).resolve()
    question_bank()
    run(chosen)
    if os.name != "nt":
        fair(chosen)
