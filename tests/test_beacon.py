#!/usr/bin/env python3
"""BEACON: names and addresses over UDP, and finding game servers on the LAN.

Nothing here needs the Internet. On Linux the parts about DNS and about several computers run in a private
namespace with its own DNS server; where namespaces are not allowed they are skipped.
"""

from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, suppress
from pathlib import Path
from statistics import median
import ctypes
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

from harness import (EXE, ROOT, SERVER_BIN, SLOWDOWN, CliClient, account, form_squads, free_port, game_server, run_parts,
                     service_port, sign_in, start_match, start_service, stop, workspace)

PATIENCE = 10.0         # ASKER_PATIENCE_MS in beacon.c, the sum of WAIT_MS in beacon_menu.c
CARD_LIFE = 1.05        # a little more than CARD_LIFE_MS
NOT_FOUND = "Not found information"
BAD_ADDRESS = "IP Address is invalid"

# Without a reachable DNS server the lookups of this file must not take longer than those of BEACON
os.environ["RES_OPTIONS"] = "timeout:1 attempts:1"


class Asker:
    """Somebody else's client: one UDP socket and plain datagrams."""

    def __init__(self, port, machine="127.0.0.1"):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((machine, 0))
        self.sock.connect(("127.0.0.1", port))

    def send(self, question):
        self.sock.send(question if isinstance(question, bytes) else question.encode())

    def receive(self, timeout=1.5 * PATIENCE):
        self.sock.settimeout(timeout)
        return self.sock.recv(4096).decode()

    def ask(self, question):
        self.send(question)
        return self.receive()

    def ask_all(self, questions):
        """Send all numbered questions at once and repeat the unanswered ones; returns answers by number."""
        answers = {}
        for _ in range(5):
            for number, question in questions.items():
                if number not in answers:
                    self.send(f"#{number} {question}")
            try:
                while len(answers) < len(questions):
                    tag, answer = self.receive(timeout=1.0 * SLOWDOWN).split(" ", 1)
                    answers[int(tag[1:])] = answer
            except TimeoutError:
                pass
        return answers


def ask_from_many(port, questions, machines=25):
    """Like ask_all(), but divided among several computers: of one computer only MAX_PER_ADDRESS questions may wait."""
    def part(i):
        return Asker(port, f"127.0.0.{2 + i}").ask_all({n: text for n, text in questions.items() if n % machines == i})
    with ThreadPoolExecutor(machines) as pool:
        return {n: answer for answers in pool.map(part, range(machines)) for n, answer in answers.items()}


@contextmanager
def beacon(**where):
    """One BEACON alone, reachable only from this machine: (process, port)."""
    proc, port = start_service("BEACON", "--local", **where)
    try:
        yield proc, port
        assert proc.poll() is None, f"BEACON died: {proc.returncode}"
    finally:
        stop(proc)


# --------------------------------------------------------------------------- names and addresses

def forward(name):
    """What the resolver of this machine says, in the words of BEACON."""
    try:
        addresses = list(dict.fromkeys(socket.gethostbyname_ex(name.encode())[2]))
    except OSError:
        return NOT_FOUND
    return "\n".join([f"Official IP: {addresses[0]}", "Alias IP:", *addresses[1:]])


def reverse(address):
    try:
        name, aliases, _ = socket.gethostbyaddr(address)
    except OSError:
        return NOT_FOUND
    return "\n".join([f"Official name: {name}", "Alias name:", *aliases])


def names():
    with beacon() as (_, port), ThreadPoolExecutor() as pool:
        me = Asker(port)
        local = forward("localhost")
        assert local.startswith("Official IP: 127.0.0.1\nAlias IP:"), local
        cases = [(forward, name) for name in ("localhost", socket.gethostname(), "aznsc.invalid", "a..invalid",
                                              "x" * 64 + ".invalid")]
        cases += [(reverse, address) for address in ("127.0.0.1", "192.0.2.1")]
        truth = [pool.submit(resolver, question) for resolver, question in cases]
        for (_, question), expected in zip(cases, truth):
            assert me.ask(question) == expected.result(), question
        print("[PASS] Names and addresses, with and without an answer, as the resolver of this machine knows them")

        for text in ("259.12.34.12", "1.2.3", "1.2.3.4.5", "1..2.3", "1.2.3.", ".1.2.3", "1.2.3.4444", "0001.2.3.4",
                     "127.1", "2130706433", "..."):
            assert me.ask(text) == BAD_ADDRESS, text
        print("[PASS] Digits and dots that are not a.b.c.d with groups up to 255 are invalid addresses")

        for tag in ("#0 ", "#17 ", "#4294967295 "):
            assert me.ask(tag + "localhost") == tag + local
            assert me.ask(tag + "1.2.3") == tag + BAD_ADDRESS
        for end, echoed in (("\n", "\n"), ("\r\n", "\n"), (" ", ""), ("\0", ""), ("\n" + "\0" * 900, "\n")):
            assert me.ask("localhost" + end) == local + echoed, repr(end)
        assert me.ask("#3 localhost\n") == f"#3 {local}\n"
        print("[PASS] The number and the line end of a question come back; a whole C buffer is accepted")

        # The service must stay silent: otherwise a forged sender could make two services answer each other for ever
        answers = [NOT_FOUND, BAD_ADDRESS, local, "#7 " + NOT_FOUND, "Official name: x\nAlias name:",
                   "SPACE-SQUADRON 5500 0 0"]
        noise = ["", "\n", "  \r\n", "\0", "#", "#5", "#5 ", "# localhost", "#x localhost", "#5localhost",
                 "#-1 localhost", "#12345678901 localhost", "#1 #2 localhost", "hello world", "loc\x01alhost",
                 "l\u00f6calhost", "%n%s", "x" * 256, "x" * 1024, "x" * 1025, "y" * 8000, "\0" * 1400]
        for text in answers + noise:
            me.send(text)
            assert me.ask("1.2.3") == BAD_ADDRESS, text
        assert me.ask("x" * 255) == NOT_FOUND
        print("[PASS] Everything else is ignored, above all the answers of the service itself")


# --------------------------------------------------------------------------- load

def effort(proc):
    """A number that grows whenever the process does anything at all."""
    if os.name == "nt":
        cycles = ctypes.c_ulonglong()
        assert ctypes.windll.kernel32.QueryProcessCycleTime(ctypes.c_void_p(int(proc._handle)), ctypes.byref(cycles))
        return cycles.value
    return sum(map(int, re.findall(r"ctxt_switches:\s+(\d+)", Path(f"/proc/{proc.pid}/status").read_text())))


def load():
    with beacon() as (proc, port):
        me = Asker(port)
        truth = {"127.0.0.1": reverse("127.0.0.1"), "259.0.0.1": BAD_ADDRESS}
        questions = {i: ("127.0.0.1", "259.0.0.1")[i % 2] for i in range(200)}
        answers = ask_from_many(port, questions)
        assert answers == {i: truth[question] for i, question in questions.items()}
        print("[PASS] 200 questions in one burst: every one gets its own answer")

        for _ in range(20):
            me.send("1.2.3")
        assert [me.receive() for _ in range(20)] == [BAD_ADDRESS] * 20
        for _ in range(1000):       # goes to sleep and is woken up again each time
            assert me.ask("1.2.3") == BAD_ADDRESS
        print("[PASS] 1000 questions one after another: no wake-up is lost")

        def flood(text):
            crowd, end = Asker(port), time.monotonic() + 1.0
            while time.monotonic() < end:
                for _ in range(50):
                    try:
                        crowd.send(text)
                    except OSError:         # its own buffers are full of answers
                        pass
        with ThreadPoolExecutor() as pool:
            for text in (b"\xff" * 100, b"259.1.1.1", b"DISCOVER", b"#1 1.1.1.1.1"):
                pool.submit(flood, text)
            time.sleep(0.2)
            assert me.ask_all({1: "1.2.3", 2: "localhost"}) == {1: BAD_ADDRESS, 2: forward("localhost")}
        assert me.ask_all({3: "localhost"})[3] == forward("localhost")
        print("[PASS] Still answering during and after a flood from four sides")

        for _ in range(3):          # work left over from the flood may still be going on
            before = effort(proc)
            time.sleep(0.7)
            if effort(proc) == before:
                break
        assert effort(proc) == before, "BEACON works while nobody asks"
        print("[PASS] Not a single wake-up while nobody asks")


# --------------------------------------------------------------------------- the numbers of DISCOVER

class FakeGame:
    """Speaks just enough of the game protocol; counts the questions and can refuse to answer."""

    def __init__(self, port=0):
        self.port, self.listener = port, None
        self.asked, self.players, self.hangs = 0, 3, False
        self.stop()
        self.start()

    def start(self):
        self.listener.listen()
        threading.Thread(target=self._accept, args=(self.listener,), daemon=True).start()

    def stop(self):
        """Refuse connections, but keep the port so that no other program can take it."""
        if self.listener:
            try:
                self.listener.shutdown(socket.SHUT_RDWR)    # Linux: wakes up accept()
            except OSError:
                pass
            self.listener.close()
        self.listener = socket.socket()
        if os.name != "nt":
            self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind(("127.0.0.1", self.port))
        self.port = self.listener.getsockname()[1]

    def _accept(self, listener):
        while True:
            try:
                conn, _ = listener.accept()
            except OSError:
                return
            threading.Thread(target=self._answer, args=(conn,), daemon=True).start()

    def _answer(self, conn):
        self.asked += 1
        with conn, suppress(OSError):       # BEACON hangs up as soon as it knows enough
            if not self.hangs:
                conn.sendall(b"220 hello\n")
                assert conn.recv(100) == b"SERVICES\n"
                conn.sendall(b"210 NEWS\n200 SERVICES BEACON 1 PLAYERS %d MATCHES 1\n" % self.players)
            conn.recv(1)

    def card(self, players=None, matches=1):
        return f"SPACE-SQUADRON {self.port} {self.players if players is None else players} {matches}"


def asking_the_game():
    game = FakeGame()
    unknown = game.card("-", "-")
    with beacon(game_port=game.port) as (_, port):
        me = Asker(port)
        assert me.ask("localhost") == forward("localhost") and game.asked == 0
        assert me.ask("DISCOVER") == game.card() and game.asked == 1, game.asked
        print("[PASS] The game is asked when somebody asks, and already the first answer has its numbers")

        end = time.monotonic() + 2.3
        while time.monotonic() < end:
            assert me.ask("#5 DISCOVER\n") == f"#5 {game.card()}\n"
        assert 2 <= game.asked <= 4, game.asked
        print(f"[PASS] A crowd that keeps asking for 2.3 s costs the game {game.asked - 1} more questions")

        game.players = 128
        time.sleep(CARD_LIFE)
        assert me.ask("DISCOVER") == game.card(128)
        game.hangs = True
        time.sleep(CARD_LIFE)
        start = time.monotonic()
        assert me.ask("DISCOVER") == unknown
        assert time.monotonic() - start < 1.0 + SLOWDOWN, "waited too long for a game that hangs"
        assert me.ask("1.2.3") == BAD_ADDRESS
        game.stop()
        time.sleep(CARD_LIFE)
        assert me.ask("DISCOVER") == unknown
        game.hangs = False
        game.start()
        time.sleep(CARD_LIFE)
        assert me.ask("DISCOVER") == game.card()
        print("[PASS] A game that hangs, stops or comes back: '-' instead of numbers, then numbers again")


def real_game():
    with workspace(account("ann") + account("bob")) as root:
        with game_server(root, ("--services", "random", "--first-turn", "challenger")) as port:
            beacon_port = service_port(port, "BEACON")
            me = Asker(beacon_port)

            def seen(players, matches):
                for _ in range(5):      # "- -": the game of a busy computer took too long to answer, BEACON asks it again
                    time.sleep(CARD_LIFE)
                    if not (reply := me.ask("DISCOVER")).endswith(" - -"):
                        break
                assert reply == f"SPACE-SQUADRON {port} {players} {matches}", reply
            seen(0, 0)
            ann, bob = sign_in(port, "ann", "bob")
            seen(2, 0)
            squads = ("Red", [ann]), ("Blue", [bob])
            form_squads(*squads)
            start_match(*squads)
            seen(2, 1)
            bob.close()
            seen(1, 0)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("0.0.0.0", beacon_port))
    print("[PASS] The numbers follow a real game, and BEACON gives its port back when the game stops")


# --------------------------------------------------------------------------- slow lookups

def discover_during(port, card, slow):
    """DISCOVER must be answered at once while the names in `slow` are looked up. Returns the first name's answer."""
    asker, finder = Asker(port), Asker(port)
    assert finder.ask("DISCOVER") == card
    for name in slow:
        asker.send(name)
    delays, end = [], time.monotonic() + 2.0
    while time.monotonic() < end:
        start = time.monotonic()
        for _ in range(3):          # often a single SIGIO for three datagrams
            finder.send("DISCOVER")
        for _ in range(3):
            assert finder.receive() == card
        delays.append(time.monotonic() - start)
        time.sleep(0.01)
    usual, worst = median(delays), max(delays)
    if "TSAN_OPTIONS" in os.environ:
        print("[SKIP] Speed of DISCOVER: ThreadSanitizer holds a signal back until the interrupted library call ends")
    else:
        assert usual < 0.05 * SLOWDOWN and worst < 0.9, (usual, worst)
        print(f"[PASS] DISCOVER during slow lookups: {1000 * usual:.1f} ms, at most {1000 * worst:.0f} ms")
    return asker.receive()


HOSTS = "127.0.0.1 localhost\n10.1.1.5 ship.test bridge.test engine.test\n"
MANY = [f"100.100.100.{i}" for i in range(101, 141)]
A, PTR = 1, 12


class FakeDns:
    """Answers from a small table: after a while for late.test and steady.test, never for names that start with "slow"."""

    RECORDS = {
        ("one.test", A): ["10.1.1.1"],
        ("twin.test", A): ["10.1.1.1", "10.1.1.2", "10.1.1.1", "10.1.1.3"],
        ("many.test", A): MANY,
        ("late.test", A): ["10.1.1.4"],
        ("steady.test", A): ["10.1.1.6"],
        ("1.1.1.10.in-addr.arpa", PTR): ["one.test"],
        ("2.1.1.10.in-addr.arpa", PTR): ["evil\x1b[31m\nAlias IP:"],
        ("3.1.1.10.in-addr.arpa", PTR): [".".join(["n" * 60] * 4)],
    }

    def __init__(self):
        self.asked = []
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 53))
        threading.Thread(target=self._serve, daemon=True).start()

    @staticmethod
    def _encode(value, kind):
        if kind == A:
            return socket.inet_aton(value)
        return b"".join(bytes([len(label)]) + label.encode() for label in value.split(".")) + b"\0"

    def _serve(self):
        while True:
            query, sender = self.sock.recvfrom(512)
            at, labels = 12, []
            while query[at]:
                labels.append(query[at + 1:at + 1 + query[at]].decode())
                at += 1 + query[at]
            name, kind = ".".join(labels), struct.unpack(">H", query[at + 1:at + 3])[0]
            self.asked.append(name)
            if name.startswith("slow"):
                continue
            time.sleep({"late.test": 0.3, "steady.test": 0.05}.get(name, 0))
            data = [self._encode(value, kind) for value in self.RECORDS.get((name, kind), [])]
            header = query[:2] + struct.pack(">HHHHH", 0x8180 if data else 0x8183, 1, len(data), 0, 0)
            rows = [b"\xc0\x0c" + struct.pack(">HHIH", kind, 1, 60, len(row)) + row for row in data]
            self.sock.sendto(header + query[12:at + 5] + b"".join(rows), sender)


def own_dns():
    """Inside a private namespace: this computer now asks only FakeDns and only knows HOSTS."""
    subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
    with tempfile.TemporaryDirectory() as folder:
        for name, text in (("resolv.conf", "nameserver 127.0.0.1\n"), ("hosts", HOSTS),
                           ("nsswitch.conf", "hosts: files dns\n")):
            path = Path(folder) / name
            path.write_text(text)
            subprocess.run(["mount", "--bind", path, f"/etc/{name}"], check=True)
    return FakeDns()


def dns_inside():
    dns, game = own_dns(), FakeGame()
    with beacon(game_port=game.port) as (_, port):
        me = Asker(port)
        assert me.ask("one.test") == "Official IP: 10.1.1.1\nAlias IP:"
        assert me.ask("twin.test") == "Official IP: 10.1.1.1\nAlias IP:\n10.1.1.2\n10.1.1.3"
        assert me.ask("10.1.1.1") == "Official name: one.test\nAlias name:"
        assert me.ask("10.1.1.5") == "Official name: ship.test\nAlias name:\nbridge.test\nengine.test"
        print("[PASS] Every address once, official name and aliases")

        reply = me.ask("#4294967295 many.test\n")
        shown = reply.split("\n")
        assert len(reply) <= 512 and shown[-2:] == ["...", ""], reply
        assert shown[:-2] == [f"#4294967295 Official IP: {MANY[0]}", "Alias IP:", *MANY[1:len(shown) - 3]], reply
        assert len(shown) > 25, "the list is cut too early"
        assert me.ask("10.1.1.2") == NOT_FOUND
        assert me.ask("10.1.1.3") == f"Official name: {'.'.join(['n' * 60] * 4)}\nAlias name:"
        print("[PASS] A long list is cut to one datagram and says so; a name with control characters is no name")

        for _ in range(3):
            dns.asked.clear()
            clock = time.time() - time.monotonic()
            answer = discover_during(port, game.card(), ["late.test", "slow1.test", "slow2.test", "slow3.test"])
            if abs(time.time() - time.monotonic() - clock) < 0.1:
                break       # glibc waits by the system clock; WSL sets that clock now and then and so ends a lookup early
        assert answer == "Official IP: 10.1.1.4\nAlias IP:", answer
        print("[PASS] A lookup that is interrupted by many signals still finds its answer")

        for _ in range(6):
            me.send("#9 slow9.test")
            time.sleep(0.02)
        assert me.receive() == "#9 " + NOT_FOUND
        assert me.ask("#10 one.test") == "#10 Official IP: 10.1.1.1\nAlias IP:"
        assert dns.asked.count("slow9.test") == dns.asked.count("slow1.test") > 0, dns.asked
        print("[PASS] A question repeated while it waits is looked up once and answered once")

        # One computer that asks for 200 names at once gets some answers; another one does not wait for all of them
        greedy, start = Asker(port, "127.0.0.2"), time.monotonic()
        for i in range(200):
            greedy.send(f"#{i} steady.test")
        assert me.ask("one.test") == "Official IP: 10.1.1.1\nAlias IP:"
        waited = time.monotonic() - start
        assert waited < 32 * 0.05 + 2.5 * SLOWDOWN, waited
        print(f"[PASS] 200 names from one computer (0.05 s each) keep another computer waiting for {waited:.1f} s, not 10")

        me.send("slow10.test")
        answers = ask_from_many(port, {i: "1.2.3" for i in range(300)})
        assert len(answers) == 300 and set(answers.values()) == {BAD_ADDRESS}
        print("[PASS] More questions than the queue holds: the lost ones succeed when repeated")


def forgotten_inside():
    own_dns()
    with beacon() as (_, port):
        start, crowds, me = time.monotonic(), [Asker(port, f"127.0.0.{i}") for i in (2, 3)], Asker(port)
        for i in range(20):         # 20 seconds of work
            crowds[i % 2].send(f"slow{i}.test")
        time.sleep(2)
        assert me.ask("localhost") == "Official IP: 127.0.0.1\nAlias IP:"
        waited = time.monotonic() - start
        assert PATIENCE - 1 < waited < PATIENCE + 3, waited
    print(f"[PASS] Questions older than {PATIENCE:.0f} s are forgotten: 20 slow names block the queue for "
          f"{waited:.0f} s, not 20")


def private(part, *arguments):
    """Run a part of this file as root of a new network, mount and user namespace."""
    if not shutil.which("unshare") or subprocess.run(["unshare", "-Urnm", "ip", "link", "set", "lo", "up"],
                                                     stderr=subprocess.DEVNULL).returncode:
        print(f"[SKIP] {part}: needs Linux with user namespaces and iproute2")
        return
    subprocess.run(["unshare", "-Urnm", sys.executable, "-X", "utf8", __file__, part, *map(str, arguments)], check=True)


def slow_lookups():
    if os.name != "nt":
        return private("dns_inside")
    # Windows looks for the name of such an address for more than four seconds
    game = FakeGame()
    with beacon(game_port=game.port) as (_, port):
        assert discover_during(port, game.card(), ["192.0.2.1", "192.0.2.2"]) == NOT_FOUND


# --------------------------------------------------------------------------- the client

class Relay:
    """A bad network: loses the datagrams whose turn is listed, delivers answers `copies` times."""

    def __init__(self, port, lost_questions=(), lost_answers=(), copies=1):
        self.inside, self.outside = Asker(port).sock, socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.outside.bind(("127.0.0.1", 0))
        self.port = self.outside.getsockname()[1]
        self.lost = {self.outside: set(lost_questions), self.inside: set(lost_answers)}
        self.seen = {self.outside: 0, self.inside: 0}
        self.copies = copies
        threading.Thread(target=self._run, daemon=True).start()

    def _run(self):
        client = None
        while True:
            for sock in select.select([self.inside, self.outside], [], [])[0]:
                try:
                    data, sender = sock.recvfrom(4096)
                except OSError:             # Windows: the client is gone
                    continue
                self.seen[sock] += 1
                if sock is self.outside:
                    client = sender
                if self.seen[sock] in self.lost[sock]:
                    continue
                if sock is self.outside:
                    self.inside.send(data)
                else:
                    for _ in range(self.copies):
                        self.outside.sendto(data, client)


PROMPT = "Ten mien hoac dia chi IP (de trong: thoat): "


def menu(port, *questions):
    """Type the questions one by one and return what the client prints for each of them."""
    client = CliClient("--service", "BEACON", "127.0.0.1", port)
    try:
        client.send(*questions, "")
        assert client.proc.wait(timeout=2 * PATIENCE * SLOWDOWN) == 0
        text = client.wait_for(PROMPT)[-1].split(PROMPT, 1)[1]
        while (line := client.lines.get()) is not None:
            text += "\n" + line
        return [part.strip("\n") for part in text.split(PROMPT)]
    finally:
        client.close()


def client():
    local = forward("localhost")
    with beacon() as (_, port), ThreadPoolExecutor() as pool:
        silent = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        silent.bind(("127.0.0.1", 0))
        nobody = pool.submit(menu, silent.getsockname()[1], "localhost")

        shown = menu(port, "localhost", "  259.12.34.12 ", "hello world", "x" * 300, "aznsc.invalid")
        assert shown[:2] == [local, BAD_ADDRESS], shown
        assert all(text.startswith("[!] Chi gom chu cai") for text in shown[2:4]), shown
        # The DNS of this machine may need more than a second: then the client says so and asks again
        answer = [line for line in shown[4].split("\n") if not line.startswith("(Chua co tra loi, hoi lai lan ")]
        assert ["\n".join(answer), *shown[5:]] == [forward("aznsc.invalid"), ""], shown
        print("[PASS] The menu asks until an empty line and shows every kind of answer")

        relay = Relay(port, lost_questions={1}, lost_answers={1})
        shown = menu(relay.port, "localhost", "1.2.3")
        again = "(Chua co tra loi, hoi lai lan {})"
        assert shown == ["\n".join([again.format(1), again.format(2), local]), BAD_ADDRESS, ""], shown
        assert relay.seen[relay.outside] == 4, relay.seen
        print("[PASS] A lost question and a lost answer: the client asks again and gets the answer")

        shown = menu(Relay(port, copies=3).port, "localhost", "1.2.3", "127.0.0.1", "1.2.3")
        assert shown == [local, BAD_ADDRESS, reverse("127.0.0.1"), BAD_ADDRESS, ""], shown
        print("[PASS] Late copies of an old answer are not taken for the next one")

        evil = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        evil.bind(("127.0.0.1", 0))
        pool.submit(lambda: evil.sendto(b"#1 \x1b[31mred\x07\n\xc3\xa9\n", evil.recvfrom(100)[1]))
        assert menu(evil.getsockname()[1], "localhost")[0] == "?[31mred?\n??"
        start = time.monotonic()
        closed = menu(free_port(), "localhost")[0]
        assert closed.startswith("[!] Khong co dich vu BEACON") and time.monotonic() - start < 5 * SLOWDOWN, closed
        print("[PASS] Control characters never reach the terminal; a closed port is reported at once")

        shown = nobody.result()[0].split("\n")
        assert shown[:-1] == [again.format(i) for i in (1, 2, 3)] and "khong tra loi sau 4 lan hoi" in shown[-1], shown
        requests = [silent.recv(100) for _ in range(4)]
        assert requests == [b"#1 localhost"] * 4, requests
        print("[PASS] Nobody answers: four tries, then a clear message")


# --------------------------------------------------------------------------- finding servers

# beacon_find() without the rest of the client. A test must not disturb a real network: unless a second argument says
# that the network is a private one, only datagrams for this machine are really sent.
FINDER = r"""
#include "compat.h"
#include <stdio.h>
#include <stdlib.h>

static int g_private;

static int guarded_sendto(socket_t sock, const char *data, size_t size, int flags, const struct sockaddr *to,
                          socklen_t length) {
    struct in_addr ip = ((const struct sockaddr_in *)to)->sin_addr;
    printf("DATAGRAM FOR %s\n", inet_ntoa(ip));
    if (!g_private && ntohl(ip.s_addr) >> 24 != 127) return (int)size;
    return (int)sendto(sock, data, size, flags, to, length);
}
#define sendto guarded_sendto
#include "beacon_menu.c"

int main(int argc, char **argv) {
    char host[INET_ADDRSTRLEN];
    int port;
    init_sockets();
    g_private = argc > 2;
    console_start();
    if (beacon_find(atoi(argv[1]), host, sizeof(host), &port)) printf("CHOSEN %s:%d\n", host, port);
    else printf("NOTHING CHOSEN\n");
    return 0;
}
"""


def build_finder(folder):
    source, program = Path(folder) / "finder.c", Path(folder) / f"finder{EXE}"
    source.write_text(FINDER, encoding="ascii")
    subprocess.run(["gcc", "-Wall", "-Wextra", f"-I{ROOT / 'common'}", f"-I{ROOT / 'src/client'}", "-o", program,
                    source, ROOT / "src/client/console.c", ROOT / "common/link.c", ROOT / "common/threads.c",
                    "-lws2_32" if os.name == "nt" else "-pthread"], check=True)
    return program


def find(program, port, *typed, private_network=False):
    """(addresses asked, servers shown, last line)"""
    out = subprocess.run([program, str(port), *(["private"] if private_network else [])], text=True, timeout=60,
                         input="".join(line + "\n" for line in typed), stdout=subprocess.PIPE).stdout
    shown = dict(re.findall(r"^ +\d+\. (\S+) +(.*)$", out, re.M))
    return re.findall(r"^DATAGRAM FOR (\S+)$", out, re.M), shown, out.splitlines()[-1].split("huy): ")[-1], out


class Herald:
    """A fake BEACON: answers the n-th DISCOVER with the n-th list of datagrams."""

    def __init__(self, *rounds):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0))
        self.port = self.sock.getsockname()[1]
        threading.Thread(target=self._run, args=(rounds,), daemon=True).start()

    def _run(self, rounds):
        for replies in rounds:
            question, sender = self.sock.recvfrom(100)
            assert question == b"DISCOVER"
            for reply in replies:
                self.sock.sendto(reply, sender)


def finding():
    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor() as pool:
        program = build_finder(folder)
        game = FakeGame()
        with beacon(game_port=game.port) as (_, port):
            single = pool.submit(find, program, port)
            nobody = pool.submit(find, program, free_port())
            crowd = Herald([b"SPACE-SQUADRON 5500 3 1", b"SPACE-SQUADRON 5500 3 1", b"SPACE-SQUADRON 6600 - -"],
                           [b"SPACE-SQUADRON 5500 4 0", b"SPACE-SQUADRON 0 1 1", b"SPACE-SQUADRON 70000 1 1",
                            b"SPACE-SQUADRON 5501 1", b"SPACE-SQUADRON 5501 -1 1", b"SPACE-SQUADRON 5501 1 1 1",
                            b"SPACE-SQUADRON 5501 1x 1", b"HTTP/1.1 200 OK", b"", b"\xff" * 512, b"y" * 2000])
            choice = pool.submit(find, program, crowd.port, "x", "0", "3", "2")
            two = Herald([b"SPACE-SQUADRON 1 0 0", b"SPACE-SQUADRON 2 0 0"], [])
            cancel = pool.submit(find, program, two.port, "")
            many = Herald([b"SPACE-SQUADRON %d 0 0" % i for i in range(1, 60)], [])
            full = pool.submit(find, program, many.port, "32")

            targets, shown, last, out = single.result()
            assert last == f"CHOSEN 127.0.0.1:{game.port}", out
            assert shown == {f"127.0.0.1:{game.port}": "3 phi cong, 1 tran dang dau"}, out
            print("[PASS] A single server is chosen without a question")

            assert all(targets.count(target) == 2 * targets[:len(targets) // 2].count(target) for target in targets)
            assert {"127.0.0.1", "255.255.255.255"} <= set(targets), targets
            for own in socket.gethostbyname_ex(socket.gethostname())[2]:
                assert any(t.split(".")[0] == own.split(".")[0] and t != own for t in targets), (own, targets)
            print(f"[PASS] DISCOVER goes twice to this machine, to everybody, to every network: {sorted({*targets})}")

        targets, shown, last, out = nobody.result()
        assert last == "NOTHING CHOSEN" and "Khong tim thay server nao" in out, out
        targets, shown, last, out = choice.result()
        assert shown == {"127.0.0.1:5500": "4 phi cong, 0 tran dang dau",
                         "127.0.0.1:6600": "chua co so lieu tu server game"}, out
        assert last == "CHOSEN 127.0.0.1:6600" and out.count("Nhap mot so tu 1 den 2") == 3, out
        assert cancel.result()[2] == "NOTHING CHOSEN", cancel.result()
        assert len(full.result()[1]) == 32 and full.result()[2] == "CHOSEN 127.0.0.1:32", full.result()
        print("[PASS] Several servers: one row each with the newest numbers, strange answers ignored, choice or cancel")


def computer_inside(number):
    """A computer of the simulated LAN: runs a game server on the default ports until its input ends."""
    print("started", flush=True)
    input()
    for command in ("ip link set lo up", f"ip addr add 10.77.{number}.2/24 dev eth0", "ip link set eth0 up"):
        subprocess.run(command.split(), check=True)
    with workspace() as root:
        proc = subprocess.Popen([SERVER_BIN, "5500"], cwd=root,
                                stdout=subprocess.PIPE)
        while b"Dich vu:" not in proc.stdout.readline():
            assert proc.poll() is None
        print("running", flush=True)
        sys.stdin.read()
        stop(proc)


def lan_inside(program):
    """Two networks with one server each, and a server on this computer."""
    subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
    others = []
    for number in ("1", "2"):
        box = subprocess.Popen(["unshare", "-n", sys.executable, __file__, "computer_inside", number], text=True,
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        assert box.stdout.readline() == "started\n"
        for command in (f"ip link add v{number} type veth peer name eth0 netns {box.pid}",
                        f"ip addr add 10.77.{number}.1/24 dev v{number}", f"ip link set v{number} up"):
            subprocess.run(command.split(), check=True)
        box.stdin.write("\n")
        box.stdin.flush()
        others.append(box)
    FakeGame(5500)                              # its thread keeps it alive
    here = subprocess.Popen([SERVER_BIN, "--service", "BEACON", "5504"], stdout=subprocess.DEVNULL)
    try:
        for box in others:
            assert box.stdout.readline() == "running\n"
        _, shown, _, out = find(program, 5504, "", private_network=True)
        empty = "0 phi cong, 0 tran dang dau"
        assert shown == {"127.0.0.1:5500": "3 phi cong, 1 tran dang dau", "10.77.1.2:5500": empty,
                         "10.77.2.2:5500": empty}, out
    finally:
        stop(here)
        for box in others:
            box.stdin.close()
            box.wait()
    print("[PASS] Real broadcasts find a server in each of two networks, and the one on this computer only once")


def lan():
    if os.name == "nt":
        print("[SKIP] lan_inside: needs Linux network namespaces")
        return
    with tempfile.TemporaryDirectory() as folder:
        private("lan_inside", build_finder(folder))


INSIDE = {part.__name__: part for part in (dns_inside, forgotten_inside, lan_inside, computer_inside)}
PARTS = {"names": names, "load": load, "asking_the_game": asking_the_game, "real_game": real_game,
         "slow_lookups": slow_lookups, "forgotten": lambda: private("forgotten_inside"), "client": client,
         "finding": finding, "lan": lan}

if __name__ == "__main__":
    if sys.argv[1:] and sys.argv[1] in INSIDE:
        INSIDE[sys.argv[1]](*sys.argv[2:])
    else:
        run_parts(__file__, PARTS, "ALL BEACON TESTS PASSED!")
