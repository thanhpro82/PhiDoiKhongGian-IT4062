#!/usr/bin/env python3
"""
The CLI client (./client) as a person uses it: every menu entry, readable tables, notifications, and what happens
when the connection is lost (#4, #15, #18-#20, HW8.1).

The program runs behind pipes. A small proxy ("Cable") between it and the server records both directions and can be
cut, silenced or unplugged, so a lost connection is an exact event and not a matter of lucky timing. A scripted
server ("Wire") plays the peers that no honest server would be.
"""

from concurrent.futures import ThreadPoolExecutor
from types import SimpleNamespace
import itertools
import os
import re
import socket
import subprocess
import threading
import time

from harness import (CLIENT_BIN, FAST_CLIENT_BIN, FAST_SERVER_BIN, ROOT, CliClient, account, expect, free_port,
                     game_server, run_parts, ship, sign_in, start_server, stop, timers, workspace)

FAST = {name: value / 1000 for name, value in timers(fast=True).items()}
MENU = "= PHI DOI KHONG GIAN ="
PROMPT = "Chon chuc nang [0-39] (Enter: xem menu): "
RESTORED = "Da noi lai va khoi phuc phien cua "


def hang_up(*socks):
    for sock in socks:
        try:
            sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


class Cable:
    """The line between one client and the server. It records every text line and fails like a real network."""

    def __init__(self, port):
        self.server = port
        self.plugged = True             # False: every new connection ends at once
        self.swallow = None             # the reply that starts like this is lost together with the connection
        self.sent, self.received = [], []
        self.links = []
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            near, _ = self.listener.accept()
            try:
                far = socket.create_connection(("127.0.0.1", self.server)) if self.plugged else None
            except OSError:
                far = None              # the server is being restarted
            if not far:
                near.close()
                continue
            link = SimpleNamespace(near=near, far=far, dead=False)
            self.links.append(link)
            for source, target, record in ((near, far, self.sent), (far, near, self.received)):
                threading.Thread(target=self._pump, args=(link, source, target, record), daemon=True).start()

    def _pump(self, link, source, target, record):
        try:
            for raw in source.makefile("rb"):
                line = raw.decode().rstrip("\r\n")
                record.append(line)
                if link.dead:
                    continue
                if record is self.received and self.swallow and line.startswith(self.swallow):
                    self.swallow = None
                    break
                target.sendall(raw)
        except OSError:
            pass
        if not link.dead:
            self.cut([link])

    def cut(self, links=None, server_notices=True):
        """End connections. server_notices=False: only the client is told, the server keeps a socket that is dead."""
        for link in list(self.links if links is None else links):
            link.dead = True
            hang_up(link.near, *([link.far] if server_notices else []))
            if link in self.links:
                self.links.remove(link)

    def freeze(self):
        """Pull the cable: nothing arrives any more on either side, and nobody is told."""
        for link in self.links:
            link.dead = True
        self.links.clear()

    def say(self, text):
        self.links[0].near.sendall(text.encode())

    def commands(self, verb):
        return [line for line in self.sent if line.split(" ")[0] == verb]


def log_in(cli, name):
    cli.send("2", name, "pw")
    cli.wait_for("Dang nhap thanh cong")


def reach_prompt(cli, line, prompt):
    """Wait until the program asks for `prompt`: a notification interrupts that text and so makes it visible."""
    deadline = time.monotonic() + 10
    for n in itertools.count():
        line.say(f"210 marker-{n}.\n")
        lines = cli.wait_for(f"marker-{n}.")
        if any(prompt in line for line in lines[-2:]):
            return
        assert time.monotonic() < deadline, (prompt, lines)
        time.sleep(0.05)


def finish(cli, cable):
    """The program has been told to end: exit code 0, and no session ticket was ever on the screen."""
    while (line := cli.lines.get(timeout=10)) is not None:
        cli.transcript.append(line)
    assert cli.proc.wait(timeout=5) == 0
    tickets = {line.split()[2] for line in cable.received if line.startswith("200 SESSION ")}
    assert tickets and all(len(ticket) == 48 for ticket in tickets), tickets
    assert not any(ticket in line for ticket in tickets for line in cli.transcript), "a ticket was shown"
    cli.close()


def leave(cli, cable):
    cli.send("0")
    cli.wait_for("221 ")
    finish(cli, cable)


# --------------------------------------------------------------------------- the menu

def basics():
    """The entries that exist since the first version."""
    answers = {}
    for row in (ROOT / "data/questions.txt").read_text(encoding="utf-8").splitlines():
        if row and not row.startswith("#"):
            _, question, answer = row.split("|")
            answers[question.strip()] = answer.strip()
    with workspace(account("leader") + account("cli")) as root, game_server(root) as port:
        leader, = sign_in(port, "leader")
        expect(leader, "TEAM_CREATE Alpha", 201)
        cli = CliClient("localhost", port)
        cli.wait_for(MENU)
        menu = cli.wait_for("=" * 80)
        assert any("0. Thoat" in line for line in menu)
        assert len(menu) <= 18 and max(map(len, menu)) <= 80, "the menu must fit a window of 80 x 25"
        shown = sorted(int(n) for line in menu for n in re.findall(r"(\d+)\. ", line))
        assert shown == list(range(40)), shown
        cli.send("1", "cli", "pw")
        cli.wait_for("409 Tai khoan da ton tai")
        log_in(cli, "cli")
        assert not any(MENU in line for line in cli.transcript[len(menu):]), "the menu pushes results off the screen"
        cli.send("")
        cli.wait_for(MENU)
        print("[PASS] 1. A host name, the menu and the login")

        expect(leader, "TEAM_INVITE cli", 200)
        cli.wait_for("TEAM_ACCEPT_INVITE Alpha", timeout=5)     # shown while the program waits for a choice
        cli.send("23")
        cli.wait_for("1 thong bao moi")
        cli.send("23")
        cli.wait_for("Khong co thong bao moi")
        cli.send("9", "Alpha")
        cli.wait_for("gia nhap doi 'Alpha'")
        leader.wait_note("cli", "Alpha")
        cli.send("7")
        out = cli.wait_for("Thach dau cho duyet")
        assert any("-> 200 TEAM_INFO" in line for line in out), out
        assert any("Thanh vien (2/3): leader, cli" in line for line in out), out
        print("[PASS] 2. Notifications, joining a squad and replies of several lines")

        cli.send("14", "bronze")
        question = cli.wait_for("Cau hoi:")[-1].split("Cau hoi:", 1)[1].strip()
        cli.send("")                            # the server asks for an answer: the same question stays open
        cli.wait_for("400 ")
        cli.send(answers[question])
        cli.wait_for("Tra loi dung! +150 coin")
        cli.send("5", "my team")
        cli.wait_for("khong duoc chua khoang trang")
        cli.send("5", "  ")
        cli.wait_for("Khong duoc de trong")
        cli.send("22", "no")
        cli.wait_for("Da huy lenh dau hang")
        cli.send("22", "yes")
        cli.wait_for("409 Doi ban hien khong trong tran dau")
        cli.send("16", "5")
        cli.wait_for("HP")
        cli.send("4")
        cli.wait_for("Coins: 150")
        print("[PASS] 3. The quiz, checked arguments and the confirmation before a surrender")

        for wrong in ("40", "-1", "x", "1.5"):      # typing errors never cost a pilot the match
            cli.send(wrong)
            cli.wait_for("Vui long nhap so nguyen tu 0 den 39")
        cli.send("4 ")
        cli.wait_for("Coins: 150")
        cli.send("0")
        cli.wait_for("221 ")
        assert cli.proc.wait(timeout=5) == 0
        cli.close()
        print("[PASS] 4. Wrong choices are refused, however many; 0 ends the program")


def battle():
    """The entries for a match and for results; every table shows the server's own numbers."""
    os.environ["TZ"] = "ICT-7"      # Vietnam, in the form that both C libraries understand
    ships = dict(armor=500, layers=1, lasers=1, charges=5, missiles=1)
    with workspace(account("ann", **ships) + account("bob", **ships)) as root, game_server(root) as port:
        bob, = sign_in(port, "bob")
        expect(bob, "TEAM_CREATE Blue", 201)
        expect(bob, "TEAM_READY 1", 200)
        cable = Cable(port)
        ann = CliClient("127.0.0.1", cable.port)
        ann.send("31", "")
        ann.wait_for("401 ")
        log_in(ann, "ann")
        ann.send("5", "Red", "25", "17", "Blue")
        bob.wait_note("CHALLENGE", "Red")
        expect(bob, "CHALLENGE_ACCEPT Red", 200)
        ann.wait_for("[CHIEN DAU] Tran #1: Doi 'Red' vs Doi 'Blue' bat dau!")
        ann.wait_for("[LUOT 1] DEN LUOT BAN (12 giay)")

        ann.send("30", "1l")
        ann.wait_for("bang LASER (Dam 400)")
        ann.wait_for("[LUOT 2] bob (doi Blue)")
        expect(bob, "ATTACK ann LASER", 200)
        ann.wait_for("[LUOT 3] DEN LUOT BAN")
        ann.send("27")
        ann.wait_for("Khien 400 diem da bat")
        expect(bob, "ATTACK ann CANNON30", 200)
        ann.wait_for("Khien chan 200")
        ann.wait_for("[LUOT 5] DEN LUOT BAN")
        ann.send("27")
        ann.wait_for("409 Khong the phong thu hai luot lien tiep")
        ann.send("24")
        ann.wait_for("200 Da bo qua luot.")
        expect(bob, "BATTLE_PASS", 200)
        ann.wait_for("[LUOT 6] bob bo qua luot")
        ann.wait_for("[LUOT 7] DEN LUOT BAN")
        ann.send("21", "bob", "missile")
        ann.wait_for("bang MISSILE (Dam 950)")
        acts = [line for line in cable.sent if line.split()[0] in ("FIRE", "DEFEND", "BATTLE_PASS", "ATTACK")]
        assert acts == ["FIRE 1l 1", "DEFEND 3", "DEFEND 5", "BATTLE_PASS 5", "ATTACK bob missile 7"], acts
        print("[PASS] 1. Quick fire (HW8.1), defend, pass and attack; each carries the number of its turn")

        def table(*inputs, title):
            ann.send(*inputs)
            ann.wait_for(title)
            return [line.split() for line in ann.wait_for(" Phi cong: ann")[:-2]]

        def clock(ms):
            return f"{ms // 60000}:{ms // 1000 % 60:02}.{ms // 100 % 10}"

        head, *shown = table("28", title="NHAT KY TRAN #1")
        assert head[0] == "Luot" and len(shown) == 7, shown
        words = {"DEFEND": ["phong", "thu"], "PASS": ["bo", "qua"]}
        for row, line in zip(expect(bob, "BATTLE_LOG", 200).split(" | ")[1:], shown, strict=True):
            turn, ms, kind, actor, *rest = row.split()
            wanted = [turn, clock(int(ms)), actor]
            if kind == "HIT":
                target, weapon, *numbers, hp, armor = rest
                wanted += [weapon, target, *numbers, f"{hp}/{armor}"]
            else:
                wanted += words[kind]
            assert line == wanted, (line, row)
        ann.send("20")
        ann.wait_for("ann[HP 1000/1000, Armor 100]")
        ann.wait_for("bob[HP 150/1000, Armor 0]")

        expect(bob, "BATTLE_SURRENDER", 200)
        ann.wait_for("[KET THUC TRAN] Tran #1 ket thuc: Doi 'Blue' dau hang")
        ann.wait_for("[KET QUA] Tran #1 (1v1): Red thang Blue (dau hang)")
        ann.wait_for("Sat thuong")
        assert ann.wait_for(" ann ")[-1].split() == ["Red", "ann", "1350", "1000"]
        assert ann.wait_for(" bob ")[-1].split() == ["Blue", "bob", "400", "150"]

        _, line = table("31", "", title="THONG KE CUA ann")
        stats = dict(part.split(": ") for part in expect(bob, "STATS ann", 200).split(" | ")[1:])
        assert line == [stats[key] for key in ("Matches", "Wins", "Losses", "WinRate", "1v1", "2v2", "3v3", "Damage",
                                               "Rank")], (line, stats)
        _, first, second = table("32", "damage", title="BANG XEP HANG THEO DAMAGE")
        ranks = [row.split() for row in expect(bob, "LEADERBOARD DAMAGE", 200).split(" | ")[1:]]
        for line, row in ((first, ranks[0]), (second, ranks[1])):
            row[4] = f"{int(row[4]) / 10:.1f}%"
            assert line == row, (line, row)
        _, line, red, blue = table("33", "*", title="LICH SU: 1 TRAN GAN NHAT")
        number, ended, ms, *_, turns, _, _ = expect(bob, "HISTORY 1", 200).split(" | ")[1].split()
        local = time.strftime("%d/%m/%Y %H:%M", time.gmtime(int(ended) + 7 * 3600)).split()
        assert line == [number, *local, clock(int(ms)), "1v1", turns, *"Red thang Blue (dau hang)".split()], line
        assert " ".join(red) == "Red: ann gay 1350, con HP 1000", red
        assert " ".join(blue) == "Blue: bob gay 400, con HP 150", blue
        ann.send("32", "nonsense", "31", "nobody")
        ann.wait_for("400 Cu phap: LEADERBOARD")
        ann.wait_for("404 Khong tim thay phi cong")
        print("[PASS] 2. Battle log, result, statistics, leaderboard and history as tables, in local time")

        ann.send("29")
        ann.wait_for("200 Da gui loi moi thach dau toi doi 'Blue'")
        bob.wait_note("CHALLENGE", "Red")
        leave(ann, cable)
        print("[PASS] 3. A rematch is one choice")


def services():
    """The entries that open another service, and the decoder of homework 8.1."""
    entries = {"34": "PORTAL", "35": "OBSERVER", "36": "VAULT", "38": "BEACON", "39": "ARCHIVE"}
    with workspace() as root, game_server(root) as port:
        cli = CliClient("127.0.0.1", port)
        for entry, name in entries.items():
            cli.send(entry)
            cli.wait_for(f"Dich vu {name} hien khong chay tren server nay")
        print("[PASS] 1. A service that is not running is reported")

        cli.send("37", "1ab23c")
        cli.wait_for("Chu so : 123")
        cli.wait_for("Chu cai: abc")
        long = "9x" * 1000
        cli.send("123", "abc", "123abc#", "1 2", long, "")
        out = cli.wait_for(" Chua dang nhap")
        answers = [line.split("Xau can giai ma: ")[-1].strip() for line in out if "Chu " in line or "Error" in line]
        assert answers == ["Chu so : 123", "Chu cai: abc", *["[!] Error: xau chi duoc gom chu so va chu cai."] * 2,
                           "Chu so : " + "9" * 1000, "Chu cai: " + "x" * 1000], answers
        cli.send("0")
        cli.wait_for("221 ")
        cli.close()
        print("[PASS] 2. The decoder splits every example of the homework until an empty line")

    with workspace() as root, game_server(root, options=("--services", "random")) as port:
        for entry in entries:       # each menu gets the end of the input as its first answer and must return
            done = subprocess.run([str(CLIENT_BIN), "127.0.0.1", str(port)], input=f"{entry}\n", capture_output=True,
                                  text=True, timeout=30)
            assert done.returncode == 0 and "221 " in done.stdout, (entry, done)
            assert "hien khong chay" not in done.stdout, (entry, done.stdout)
        print("[PASS] 3. Every running service is found through SERVICES and its menu returns")


# --------------------------------------------------------------------------- lost connections

def reconnect():
    """A login survives a lost connection wherever the program is waiting for its user."""
    with workspace(account("ann", coins=1000)) as root, game_server(root) as port:
        cable = Cable(port)
        ann = CliClient("127.0.0.1", cable.port)
        ann.wait_for("0. Thoat")
        cable.cut()
        ann.wait_for("Mat ket noi voi server")
        ann.wait_for("Da noi lai voi server.")
        log_in(ann, "ann")
        # The server watches the silence of a connection only after its first PING, so each one starts with it
        assert cable.sent[:2] == ["PING", "PING"] and not cable.commands("RESUME"), cable.sent
        ann.send("5", "Red")
        ann.wait_for("201 Tao doi 'Red'")
        cable.cut()
        ann.wait_for("Cho cua ann duoc giu 30 giay")
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("Team: Red")
        print("[PASS] 1. At the menu: a guest is connected again, a pilot gets the seat and the squad back")

        ann.send("8")
        reach_prompt(ann, cable, "Username muon moi: ")
        cable.cut()
        ann.wait_for(RESTORED + "ann")
        ann.send("nobody")
        ann.wait_for("404 ")
        assert cable.commands("TEAM_INVITE") == ["TEAM_INVITE nobody"]
        ann.send("14", "BRONZE")
        ann.wait_for("Cau hoi:")
        cable.cut()
        ann.wait_for(RESTORED + "ann")
        ann.send("A")
        ann.wait_for("Cau hoi nay da bi huy vi mat ket noi")
        assert not cable.commands("CHEST_ANSWER")
        ann.send("37")
        ann.wait_for("De trong de quay lai menu")
        cable.cut(cable.links[:1])      # the game connection; the decoder has its own
        ann.wait_for(RESTORED + "ann")
        ann.send("1ab23c", "")
        ann.wait_for("Chu so : 123")
        print("[PASS] 2. The same in the middle of a question, of the quiz and of another menu")

        ann.send("4")
        ann.wait_for("TenLua: 0/4")     # the server has just heard from her
        asked = len(cable.commands("RESUME"))
        cable.cut(server_notices=False)
        ann.wait_for("Server da tra loi nhung chua tra lai cho cua ann")
        ann.wait_for(RESTORED + "ann", timeout=10)
        asked = len(cable.commands("RESUME")) - asked
        assert 2 <= asked <= 6, asked
        print("[PASS] 3. While the server believes in the old connection it is asked again about every second")

        cable.plugged = False
        cable.cut()
        ann.wait_for("Mat ket noi voi server")
        ann.send("16", "5")
        ann.wait_for("Chua gui lenh SHIP_REPAIR vi dang mat ket noi")
        cable.plugged = True
        ann.wait_for(RESTORED + "ann")
        assert not cable.commands("SHIP_REPAIR")
        cable.swallow = "200 Da mua"
        ann.send("15", "AMMO30")
        ann.wait_for("Khong ro server da thuc hien lenh SHOP_BUY hay chua. Lenh KHONG duoc gui lai")
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("Coins: 900")
        ann.send("4")
        ann.wait_for("Coins: 900")
        assert cable.commands("SHOP_BUY") == ["SHOP_BUY AMMO30"]
        assert (ship(root, "ann")["coins"], ship(root, "ann")["ammo30"]) == (900, 100)
        print("[PASS] 4. A command is never sent twice: neither one typed too late nor one whose answer was lost")

        cable.plugged = False
        cable.cut()
        ann.wait_for("nhap 0 o menu chinh de thoi cho")
        ann.send("0")
        ann.wait_for("Da thoi cho")
        asked = len(cable.commands("RESUME"))
        cable.plugged = True
        ann.wait_for("Da noi lai voi server.")
        log_in(ann, "ann")
        assert len(cable.commands("RESUME")) == asked
        leave(ann, cable)
        print("[PASS] 5. The pilot can stop waiting for the seat and sign in again; no ticket was ever shown")


def match():
    """Back in a match: hull, armor, ammunition and turn are the server's, not remembered values."""
    ships = dict(armor=500, layers=1, lasers=1, charges=5, missiles=2)
    with workspace(account("ann", **ships) + account("bob", **ships)) as root, game_server(root) as port:
        bob, = sign_in(port, "bob")
        expect(bob, "TEAM_CREATE Blue", 201)
        expect(bob, "TEAM_READY 1", 200)
        cable = Cable(port)
        ann = CliClient("127.0.0.1", cable.port)
        log_in(ann, "ann")
        ann.send("5", "Red", "25", "17", "Blue")
        bob.wait_note("CHALLENGE", "Red")
        expect(bob, "CHALLENGE_ACCEPT Red", 200)

        def check_state():
            """What the program shows after its return must be what the server tells the opponent."""
            lines = ann.wait_for("Vu khi cua ban")
            text = "\n".join(lines)
            red, one, a, a_hp, a_armor, blue, two, b, b_hp, b_armor, _, turn, pilot = \
                expect(bob, "BATTLE_STATUS UI", 200).split()[2:15]
            ammo = ship(root, "ann")
            for wanted in (f"HP: {a_hp}/1000", f"Armor: {a_armor} (", f"{a}[HP {a_hp}/1000, Armor {a_armor}]",
                           f"{b}[HP {b_hp}/1000, Armor {b_armor}]", f"TURN {turn} {pilot}",
                           f"Phao30mm 1 ({ammo['ammo30']} vien), PhaoLaze 1 ({ammo['laser_charges']} lan ban), "
                           f"TenLua {ammo['missiles']}"):
                assert wanted in text, (wanted, lines)
            return int(turn), pilot

        ann.wait_for("[LUOT 1] DEN LUOT BAN")
        ann.send("21", "bob", "cannon30")
        ann.wait_for("CANNON30 con lai: 49")
        cable.plugged = False
        cable.cut()
        bob.wait_note("'ann'", "da roi mang")
        expect(bob, "ATTACK ann LASER", 200)            # the opponent is not frozen
        cable.plugged = True
        ann.wait_for(RESTORED + "ann")
        bob.wait_note("'ann'", "da ket noi lai")
        assert check_state() == (3, "ann")
        assert (ship(root, "ann")["armor"], ship(root, "ann")["ammo30"]) == (100, 49)
        print("[PASS] 1. After an attack that she missed, the pilot sees the same match as her opponent")

        ann.send("30", "L1")
        ann.wait_for("LASER con lai: 4")
        assert cable.commands("FIRE") == ["FIRE L1 3"]
        cable.cut()                                     # now in the opponent's turn
        ann.wait_for(RESTORED + "ann")
        assert check_state() == (4, "bob")
        expect(bob, "ATTACK ann MISSILE", 200)
        ann.wait_for("[LUOT 5] DEN LUOT BAN")
        print("[PASS] 2. The turn number is right again and the match goes on")

        cable.plugged = False
        cable.cut()
        bob.wait_note("'ann'", "da roi mang")
        expect(bob, "BATTLE_SURRENDER", 200)
        cable.plugged = True
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("[KET QUA] Tran #1 (1v1): Red thang Blue (dau hang)")
        ann.wait_for("Coins: 600")
        leave(ann, cable)
        print("[PASS] 3. A result that was missed is shown after the return")


def silence():
    """The cable is pulled: no FIN, no RST, only silence. Short timers (HEARTBEAT_MS is 2 s instead of 10 s)."""
    with workspace(account("ann", coins=1000) + account("bob")) as root, \
            game_server(root, binary=FAST_SERVER_BIN) as port:
        cable = Cable(port)
        ann = CliClient("127.0.0.1", cable.port, binary=FAST_CLIENT_BIN)
        log_in(ann, "ann")
        ann.send("5", "Red")
        ann.wait_for("201 ")
        time.sleep(1.5 * FAST["HEARTBEAT_MS"])          # alone at the prompt: only PING keeps the line alive
        assert len(cable.commands("PING")) >= 3 and not cable.commands("RESUME")
        assert not any("PONG" in line or "Mat ket noi" in line for line in ann.transcript)
        cable.freeze()
        started = time.monotonic()
        ann.wait_for("Mat ket noi voi server: khong co tra loi trong 2 giay")
        waited = time.monotonic() - started
        assert 0.7 * FAST["HEARTBEAT_MS"] < waited < 2.5 * FAST["HEARTBEAT_MS"], waited
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("Team: Red")
        print(f"[PASS] 1. Silence is noticed after {waited:.1f} s and the seat is taken back")

        cable.freeze()
        ann.send("15", "AMMO30")
        ann.wait_for("Khong ro server da thuc hien lenh SHOP_BUY hay chua")
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("Coins: 1000")                     # the purchase never reached the server
        assert cable.commands("SHOP_BUY") == ["SHOP_BUY AMMO30"]
        print("[PASS] 2. A purchase that vanished on the way is reported and not repeated")

        # The match ends while the server still talks to the dead connection: the result is asked for afterwards
        bob, = sign_in(port, "bob")
        expect(bob, "TEAM_CREATE Blue", 201)
        expect(bob, "TEAM_READY 1", 200)
        ann.send("25", "17", "Blue")
        bob.wait_note("CHALLENGE", "Red")
        expect(bob, "CHALLENGE_ACCEPT Red", 200)
        ann.wait_for("[LUOT 1] DEN LUOT BAN")
        ann.send("21", "bob", "cannon30")
        ann.wait_for("CANNON30 con lai: 49")
        cable.freeze()
        expect(bob, "BATTLE_SURRENDER", 200)
        ann.wait_for(RESTORED + "ann")
        ann.wait_for("Red thang Blue (dau hang)")
        leave(ann, cable)
        print("[PASS] 3. A result that was sent into the dead line is shown too")


def limit():
    """The seat is kept for RECOVERY_MS (30 s, here 2 s). Then the program says so and is a guest again."""
    with workspace(account("ann") + account("bob")) as root:
        proc, port = start_server(root, binary=FAST_SERVER_BIN)
        try:
            bob, = sign_in(port, "bob")
            expect(bob, "TEAM_CREATE Blue", 201)
            expect(bob, "TEAM_READY 1", 200)
            cable = Cable(port)
            ann = CliClient("127.0.0.1", cable.port, binary=FAST_CLIENT_BIN)
            log_in(ann, "ann")
            ann.send("5", "Red", "25", "17", "Blue")
            bob.wait_note("CHALLENGE", "Red")
            expect(bob, "CHALLENGE_ACCEPT Red", 200)
            ann.wait_for("[LUOT 1] DEN LUOT BAN")
            cable.plugged = False
            cable.cut()
            bob.wait_note("BATTLE_RESULT 1 ", " FORFEIT Blue ", timeout=FAST["RECOVERY_MS"] + 5)
            cable.plugged = True
            ann.wait_for("Server khong con giu cho cua ann. Hay dang nhap lai (menu 2).")
            ann.wait_for("Da noi lai voi server.")
            ann.send("4")
            ann.wait_for("401 ")
            log_in(ann, "ann")
            ann.wait_for("Blue thang Red (bo cuoc)")
            ann.send("4")
            ann.wait_for("User: ann")   # answered after the request for the new ticket
            print("[PASS] 1. Too late: the match is lost, the menu says why and an ordinary login works")

            cable.plugged = False
            stop(proc)                  # tickets live in the memory of the server only
            ann.wait_for("Mat ket noi voi server")
            proc, cable.server = start_server(root, binary=FAST_SERVER_BIN)
            asked = len(cable.commands("RESUME"))
            cable.plugged = True
            ann.wait_for("Server khong con giu cho cua ann")
            assert len(cable.commands("RESUME")) == asked + 1, "401 is final: there is nothing to wait for"
            log_in(ann, "ann")
            leave(ann, cable)
            print("[PASS] 2. A restarted server does not know the ticket: the program gives up at once")
        finally:
            stop(proc)


# --------------------------------------------------------------------------- strange peers

class Wire:
    """One accepted connection of a scripted server: the test decides what goes over it, byte by byte."""

    def __init__(self, listener, greeting="220 ready\n"):
        listener.settimeout(20)
        self.sock, _ = listener.accept()
        self.sock.settimeout(20)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.file = self.sock.makefile("rb")
        self.say(greeting)

    def say(self, *pieces):
        for piece in pieces:
            self.sock.sendall(piece.encode())
            if len(pieces) > 1:
                time.sleep(0.01)

    def hear(self, with_ping=False):
        """The next command. PING is answered here unless the test wants to see it."""
        while (line := self.file.readline().decode().rstrip("\n")) == "PING" and not with_ping:
            self.say("200 PONG\n")
        return line


def strange():
    """Replies in odd pieces, late input, hostile bytes, silence: a scripted server."""
    listener = socket.create_server(("127.0.0.1", 0))
    cli = CliClient("127.0.0.1", listener.getsockname()[1])
    assert Wire(listener, "SSH-2.0-OpenSSH_9.6\r\n").hear(with_ping=True) == ""
    cli.wait_for("Ket noi that bai")
    assert cli.proc.wait(timeout=5) == 1
    cli = CliClient("127.0.0.1", listener.getsockname()[1])
    wire = Wire(listener)
    cli.wait_for("0. Thoat")
    cli.send("4")
    assert wire.hear() == "STATUS"
    wire.say(*"200 STATUS | Coins: 1\n")
    cli.wait_for("Coins: 1")
    cli.send("4")
    assert wire.hear() == "STATUS"
    wire.say("210 BATTLE_PASS 3 eve\n200 STATUS | Coins: 2\n210 BATTLE_DEFEND 4 eve 400\n")
    cli.wait_for("[LUOT 3] eve bo qua luot")
    cli.wait_for("Coins: 2")
    cli.wait_for("[LUOT 4] eve bat khien 400 diem")
    assert wire.hear(with_ping=True) == "PING"          # nothing was typed for two seconds
    cli.send("4")
    assert wire.hear() == "STATUS"
    wire.say("200 PONG\n200 STATUS | Coins: 3\n")
    cli.wait_for("Coins: 3")
    assert not any("PONG" in line for line in cli.transcript)
    print("[PASS] 1. Single bytes, glued lines and a late PONG: every answer reaches its own command")

    cli.send("2", "ann", "pw")
    assert wire.hear() == "LOGIN ann pw"
    wire.say("200 ok\n")
    assert (wire.hear(), wire.hear()) == ("SESSION", "BATTLE_STATUS")
    wire.say("200 SESSION secret\n404 no match\n210 BATTLE_TURN 5 Red ann 12000\n")
    cli.wait_for("[LUOT 5] DEN LUOT BAN")
    cli.send("21", "bob")
    for _ in range(2):                                  # she thinks about the weapon until her turn is over
        reach_prompt(cli, wire, "MISSILE): ")           # and every notice shows the question again
    wire.say("210 BATTLE_TURN 6 Blue bob 12000\n210 BATTLE_TURN 7 Red ann 12000\n")
    cli.wait_for("[LUOT 7] DEN LUOT BAN")
    cli.send("laser")
    assert wire.hear() == "ATTACK bob laser 5"
    wire.say("409 Luot da thay doi\n210 BATTLE_TURN 8 Blue bob 12000\n")
    cli.wait_for("[LUOT 8] bob")
    cli.send("30")
    reach_prompt(cli, wire, "(vi du L1): ")             # prepared in the opponent's turn: good for the next one
    wire.say("210 BATTLE_TURN 9 Red ann 12000\n")
    cli.wait_for("[LUOT 9] DEN LUOT BAN")
    cli.send("C1")
    assert wire.hear() == "FIRE C1 9"
    wire.say("200 ok\n")
    print("[PASS] 2. An input that comes too late cannot act in the next turn")

    wire.say("210 \x1b[2J\x07boom \x9b1m R\u1ed3ng\n")     # U+009B is a control character too; a name may be UTF-8
    cli.wait_for("?[2J?boom ??1m R\u1ed3ng")
    cli.send("37")
    decoder = Wire(listener)
    cli.send("1ab23c")
    assert decoder.hear() == "DECODE 1ab23c"
    decoder.say("200 DEC", "ODE 3 3", " ", "1", "23a", "bc", "\n")
    cli.wait_for("Chu so : 123")
    cli.wait_for("Chu cai: abc")
    cli.send("1")
    assert decoder.hear() == "DECODE 1"
    decoder.say("200 DECODE 99999 1 1\n")
    cli.wait_for("Mat ket noi voi bo giai ma")
    print("[PASS] 3. Control characters are not shown; the decoder reads pieces and refuses absurd lengths")

    cli.send("4")
    assert wire.hear() == "STATUS"
    cli.wait_for("Dang cho server tra loi...", timeout=5)
    wire.say("x" * 20000)                               # longer than any line of the protocol
    cli.wait_for("Khong ro server da thuc hien lenh STATUS")
    # Another program has taken the port meanwhile: it must not be told the ticket
    assert Wire(listener, "SSH-2.0-OpenSSH_9.6\r\n").hear(with_ping=True) == ""
    wire = Wire(listener)
    assert (wire.hear(with_ping=True), wire.hear()) == ("PING", "RESUME secret")
    wire.say("200 PONG\n200 SESSION secret2\n")
    assert (wire.hear(), wire.hear()) == ("STATUS", "BATTLE_STATUS")
    wire.say("200 STATUS | Coins: 4\n404 no match\n")
    cli.wait_for("Coins: 4")
    # She was in a match before (turn 9) and is in none now: the program asks how it ended
    assert wire.hear() == "HISTORY 1"
    wire.say("200 HISTORY 0\n")
    cli.wait_for("Chua co tran dau nao")
    started = time.monotonic()
    cli.send("0")
    assert wire.hear() == "QUIT"                        # and never answers
    assert cli.proc.wait(timeout=10) == 0
    assert time.monotonic() - started < 5
    assert not any("secret" in line for line in cli.transcript)
    cli.close()
    print("[PASS] 4. A peer that floods or falls silent costs the connection, not the program")


def slow():
    """What takes longer than a heartbeat: a password in a long queue, a large file at VAULT."""
    listener = socket.create_server(("127.0.0.1", 0))
    cli = CliClient("127.0.0.1", listener.getsockname()[1], binary=FAST_CLIENT_BIN)
    wire = Wire(listener)
    cli.send("1", "ann", "pw")
    assert wire.hear() == "REGISTER ann pw"
    time.sleep(1.5 * FAST["HEARTBEAT_MS"])      # the server answers nothing else while the password waits
    wire.say("201 welcome\n")
    cli.wait_for("201 welcome", timeout=5)
    with workspace() as root, socket.create_server(("127.0.0.1", 0)) as vault:
        (root / "plan").write_text("attack at dawn")
        cli.send("36")
        assert wire.hear() == "SERVICES"
        wire.say(f"200 SERVICES VAULT {vault.getsockname()[1]} PLAYERS 0 MATCHES 0\n")
        cli.send("1", "3", root / "plan", "")
        peer, _ = vault.accept()                # and never answers
        peer.recv(1)
        for _ in range(3):
            assert wire.hear(with_ping=True) == "PING"      # the game connection is still looked after
            wire.say("200 PONG\n")
        cli.close()
    print("[PASS] A password in a long queue and a slow VAULT do not cost the game connection")


# --------------------------------------------------------------------------- start and end of the program

def edges():
    """Wrong arguments, no server, and the end of the input at every prompt."""
    makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
    timed = re.search(r"^CLIENT_TIMED = (.*)$", makefile, re.M)[1].split()
    names = re.compile(r"\b(?:" + "|".join([*timers(fast=False), "HEARTBEAT_SUSPECT_MS"]) + r")\b")
    for source in (ROOT / "src/client").glob("*.c"):
        assert not names.search(source.read_text(encoding="utf-8")) or f"src/client/{source.stem}" in timed, \
            f"CLIENT_TIMED in the Makefile needs {source.stem}: client_fast would keep its real timers"

    # No NO_COLOR here: a pipe must be enough to switch the colours off
    env = {key: value for key, value in os.environ.items() if key != "NO_COLOR"}

    def run(*args, text=""):
        done = subprocess.run([str(CLIENT_BIN), *map(str, args)], input=text, capture_output=True, text=True,
                              timeout=60, env=env)
        assert "\033" not in done.stdout, done.stdout
        return done.returncode, done.stdout + done.stderr

    wrong = [(), ("127.0.0.1",), ("127.0.0.1", "0"), ("127.0.0.1", "65536"), ("127.0.0.1", "55x"),
             ("127.0.0.1", "5500", "more"), ("--service", "NOPE", "127.0.0.1", "5500"), ("--find", "0"),
             ("--find", "5504", "more")]
    failing = [((("x" * 70) + ".invalid", "5500"), "Khong tim thay may chu"),
               (("127.0.0.1", free_port()), "Ket noi that bai")]
    prompts = {
        (): PROMPT, ("1",): "Username: ", ("1", "x"): "Password: ", ("2",): "Username: ", ("2", "x"): "Password: ",
        ("5",): "Ten doi muon tao: ", ("8",): "Username muon moi: ", ("9",): "chap nhan loi moi: ",
        ("10",): "xin gia nhap: ", ("11",): "Username can phe duyet: ", ("12",): "Username can xoa khoi doi: ",
        ("14",): "GOLD=2000c): ", ("15",): "Vat pham: ", ("16",): "(1 coin / 1 HP): ", ("17",): "muon thach dau: ",
        ("18",): "da gui thach dau: ", ("19",): "muon tu choi: ", ("21",): "Username muc tieu: ",
        ("21", "x"): "MISSILE): ", ("22",): "(go YES de xac nhan): ", ("30",): "(vi du L1): ",
        ("31",): "chinh ban): ", ("32",): "WINS): ", ("33",): "moi tran): ",
        ("2", "ann", "pw", "14", "BRONZE"): "Nhap cau tra loi cua ban: ",
    }
    with workspace(account("ann")) as root, game_server(root) as port, ThreadPoolExecutor(8) as pool:
        for args, (code, output) in zip(wrong, pool.map(lambda args: run(*args), wrong)):
            assert code == 1 and "Cu phap khoi dong" in output, (args, code, output)
        for (args, message), (code, output) in zip(failing, pool.map(lambda case: run(*case[0]), failing)):
            assert code == 1 and message in output, (args, code, output)
        print("[PASS] 1. Wrong arguments, an unknown host and a closed port are refused with a reason")

        ends = pool.map(lambda path: run("127.0.0.1", port, text="".join(line + "\n" for line in path)), prompts)
        for (path, prompt), (code, output) in zip(prompts.items(), ends):
            # The goodbye directly after the prompt proves that the input ended exactly there
            assert code == 0 and prompt + "-> 221 " in output, (path, code, output[-300:])
        code, output = run("127.0.0.1", port, text="37\n")
        assert code == 0 and "Xau can giai ma: " in output and "-> 221 " in output, output
        print(f"[PASS] 2. The input may end at each of {len(prompts) + 1} prompts: goodbye and exit code 0")


if __name__ == "__main__":
    assert CLIENT_BIN.exists() and FAST_CLIENT_BIN.exists(), "build first: make all server_fast"
    run_parts(__file__, {part.__name__: part for part in (basics, battle, services, reconnect, match, silence, limit,
                                                          strange, slow, edges)}, "ALL CLIENT TESTS PASSED!")
