"""Shared helpers: start a server on disposable data and talk to it over real TCP connections."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from pathlib import Path
import functools
import itertools
import os
import queue
import random
import re
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
# Sanitizer builds are tested by pointing SPACE_SERVER at them
SERVER_BIN = Path(os.environ.get("SPACE_SERVER") or ROOT / f"server{EXE}")
# Same sources with short timers (see FAST_TIMERS in the Makefile)
FAST_SERVER_BIN = Path(os.environ.get("SPACE_SERVER_FAST") or ROOT / f"server_fast{EXE}")
CLIENT_BIN = ROOT / f"client{EXE}"
FAST_CLIENT_BIN = ROOT / f"client_fast{EXE}"    # the client that belongs to server_fast: sends PING often enough

# Seconds without an answer until a test gives up. Nobody waits that long unless something is broken, so there is
# plenty of room for a slow or busy computer. Sanitizer builds need even more (SPACE_SLOWDOWN=6).
SLOWDOWN = float(os.environ.get("SPACE_SLOWDOWN") or 1)
ANSWER_LIMIT = 10.0 * SLOWDOWN
PASSWORD_LIMIT = 60.0 * SLOWDOWN        # a password takes 0.4 s of work, and many of them wait in one queue

# The password "pw" already hashed, so the server does not spend 0.4 s per account on converting plain text
PW_HASH = ("pbkdf2-sha256$600000$000102030405060708090a0b0c0d0e0f"
           "c11ebcf2dd567526978d9631a9e514464a0b64f6a7f32de31b7555340686560d")

# Processors that this program may use. They limit how much runs side by side, so that a small computer is not
# overloaded: many tests measure time.
CORES = len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 2

# The challenger moves first, so a test always knows whose turn it is
DETERMINISTIC = ("--services", "off", "--first-turn", "challenger")


def timers(fast):
    """Timer values compiled into the normal or the fast server, by macro name."""
    header = (ROOT / "common/protocol.h").read_text(encoding="utf-8")
    values = {name: int(value) for name, value in re.findall(r"#ifndef (\w+)\n#define \w+\s+(\d+)", header)}
    if fast:
        makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
        values.update((name, int(value)) for name, value in re.findall(r"-D(\w+)=(\d+)", makefile))
    return values


class TestClient:
    __test__ = False    # not a pytest class

    def __init__(self, name, port, host="127.0.0.1", machine=None):
        """`machine`: an address of this computer to connect from, to play the part of another computer."""
        self.name = name
        self.sock = socket.create_connection((host, port), ANSWER_LIMIT, (machine, 0) if machine else None)
        self.buf = b""
        self.feed = []      # every pushed line in the order it arrived, also while the client waited for a reply
        welcome = self.recv_line()
        assert welcome.startswith("220 "), f"[{name}] Expected 220 welcome, got: {welcome!r}"

    def recv_line(self, timeout=ANSWER_LIMIT):
        self.sock.settimeout(timeout)
        while b"\n" not in self.buf:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise RuntimeError(f"[{self.name}] Server closed connection unexpectedly")
            self.buf += chunk
        raw, self.buf = self.buf.split(b"\n", 1)
        line = raw.decode("utf-8", errors="replace").rstrip("\r")
        if line.startswith("210 "):
            self.feed.append(line)
        return line

    def drain_notifications(self, wait=0.08):
        notes = []
        end = time.time() + wait
        while True:
            if b"\n" in self.buf:
                notes.append(self.recv_line(timeout=0.1))
                continue
            rem = end - time.time()
            if rem <= 0:
                break
            r, _, _ = select.select([self.sock], [], [], rem)
            if not r:
                break
            chunk = self.sock.recv(4096)
            if not chunk:
                break
            self.buf += chunk
        return notes

    def cmd(self, text):
        self.sock.sendall((text + "\n").encode("utf-8"))
        slow = text.split(" ", 1)[0].upper() in ("LOGIN", "REGISTER", "AUTH")
        while True:
            line = self.recv_line(PASSWORD_LIMIT if slow else ANSWER_LIMIT)
            if line.startswith("210 "):
                # Ignore stray push notifications when waiting for direct response
                continue
            return line

    def line(self, fragment, timeout=ANSWER_LIMIT):
        """The first pushed line with this text, whether it came already or is still on its way."""
        came = [line for line in self.feed if fragment in line]
        return came[0] if came else self.wait_note(fragment, timeout=timeout)

    def wait_note(self, *fragments, timeout=ANSWER_LIMIT):
        """Wait for the next push notification that contains every fragment."""
        end = time.monotonic() + timeout
        seen = []
        while (left := end - time.monotonic()) > 0:
            try:
                line = self.recv_line(timeout=left)
            except TimeoutError:
                break
            seen.append(line)
            if line.startswith("210 ") and all(f in line for f in fragments):
                return line
        raise AssertionError(f"[{self.name}] no notification with {fragments!r}; got {seen!r}")

    def vanish(self):
        """Drop the connection without QUIT, like a crashed program."""
        self.sock.close()

    def close(self):
        try:
            self.sock.sendall(b"QUIT\n")
        except OSError:
            pass
        self.sock.close()


class CliClient:
    """Drives ./client through pipes, like a person at the menu. args: Host Port, or --service NAME Host Port."""

    def __init__(self, *args, binary=None):
        self.proc = subprocess.Popen([str(binary or CLIENT_BIN), *map(str, args)], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=dict(os.environ, NO_COLOR="1"))
        self.lines = queue.Queue()
        self.transcript = []
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        for raw in iter(self.proc.stdout.readline, b""):
            self.lines.put(raw.decode("utf-8", errors="replace").rstrip("\r\n"))
        self.lines.put(None)

    def send(self, *inputs):
        for text in inputs:
            self.proc.stdin.write((str(text) + "\n").encode())
        self.proc.stdin.flush()

    def wait_for(self, fragment, timeout=PASSWORD_LIMIT):
        """Return all output lines up to and including the first one containing fragment."""
        seen = []
        deadline = time.monotonic() + timeout
        while True:
            try:
                line = self.lines.get(timeout=max(0, deadline - time.monotonic()))
            except queue.Empty:
                raise AssertionError(f"timeout waiting for {fragment!r}; output so far: {seen!r}") from None
            if line is None:
                raise AssertionError(f"client exited before {fragment!r}; output: {seen!r}")
            seen.append(line)
            self.transcript.append(line)
            if fragment in line:
                return seen

    def close(self):
        """Kill the program if it is still running."""
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait()
        self.proc.stdin.close()


def expect(client, command, code, *fragments):
    resp = client.cmd(command)
    assert resp.startswith(f"{code} "), f"[{client.name}] {command!r}: expected {code}, got {resp!r}"
    for frag in fragments:
        assert frag in resp, f"[{client.name}] {command!r}: {frag!r} not in {resp!r}"
    return resp


def notes_with(client, *fragments):
    """Wait for a notification that contains every fragment, then forget whatever else has arrived."""
    note = client.wait_note(*fragments)
    client.drain_notifications()
    return note


def no_notes(client, *fragments):
    notes = client.drain_notifications(wait=0.15)
    bad = [n for n in notes if all(f in n for f in fragments)]
    assert not bad, f"[{client.name}] unexpected notification {bad!r}"


def is_free(port, kind=socket.SOCK_STREAM):
    for address in ("0.0.0.0", "127.0.0.1"):    # Windows allows one program at each of the two
        with socket.socket(socket.AF_INET, kind) as probe:
            try:
                probe.bind((address, port))
            except OSError:
                return False
    return True


@functools.cache
def own_ports():
    """A hundred ports for this process alone: a socket at the first one marks them as taken as long as it lives.

    They lie below the range of outgoing connections, which could take a port before the tested program opens it.
    """
    for first in random.sample(range(10000, 32000, 100), 220):
        mark = socket.socket()
        try:
            mark.bind(("127.0.0.1", first))
        except OSError:
            continue
        if all(is_free(port, kind) for port in range(first + 1, first + 100)
               for kind in (socket.SOCK_STREAM, socket.SOCK_DGRAM)):
            return mark, itertools.cycle(range(first + 1, first + 95, 6))
    raise AssertionError("nowhere are a hundred ports in a row free")


def free_port():
    """A port for a program that the test starts. The next five are free as well: a server may have five services."""
    return next(own_ports()[1])


def stop(proc):
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait(timeout=5)


def start_server(workdir, options=DETERMINISTIC, binary=None):
    """Start a server and wait until it accepts players. Its output goes to workdir/server.log."""
    log = Path(workdir) / "server.log"
    port = free_port()
    with log.open("ab") as output:
        proc = subprocess.Popen([str(binary or SERVER_BIN), str(port), *options], cwd=workdir,
                                stdin=subprocess.DEVNULL, stdout=output, stderr=output)
    deadline = time.monotonic() + 30
    while proc.poll() is None and time.monotonic() < deadline:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.5).close()
            return proc, port
        except OSError:
            time.sleep(0.03)
    stop(proc)
    raise AssertionError("server did not start:\n" + log.read_text(encoding="utf-8", errors="replace")[-2000:])


@contextmanager
def game_server(workdir, options=DETERMINISTIC, binary=None):
    proc, port = start_server(workdir, options, binary)
    try:
        yield port
        assert proc.poll() is None, "server crashed:\n" + (Path(workdir) / "server.log").read_text(
            encoding="utf-8", errors="replace")[-2000:]
    finally:
        stop(proc)
        log = (Path(workdir) / "server.log").read_text(encoding="utf-8", errors="replace")
        shown = set(re.findall(r"^\[CMD [^\]]+\] (.*\S)", log, re.M)) - {"(khong co lenh nay)"}
        assert all(re.fullmatch(r"[A-Za-z_]+", command) for command in shown), "the log shows more than the name of a command"


def service_port(port, name):
    """Port of a service that runs next to the game server (start the server with "--services", "random")."""
    fields = expect(TestClient("services", port), "SERVICES", 200).split()
    return int(fields[fields.index(name) + 1])


def start_service(name, *options, game_port=None, workdir=None, binary=None):
    """Run one service alone: (process, port). Its output goes to the test's own output.

    Without `game_port` nobody answers its questions, not even a server that happens to run at the default port.
    """
    port = free_port()
    proc = subprocess.Popen([str(binary or SERVER_BIN), "--service", name, str(port), *map(str, options),
                             "--game-port", str(game_port or free_port())], cwd=workdir,
                            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE)
    if not proc.stdout.readline().startswith(b"[SERVICE]"):
        stop(proc)
        raise AssertionError(f"service {name} did not start")
    threading.Thread(target=lambda: [None for _ in proc.stdout], daemon=True).start()
    return proc, port


@contextmanager
def workspace(accounts=""):
    """A temporary folder with the question bank and the given account rows."""
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "data").mkdir()
        shutil.copyfile(ROOT / "data/questions.txt", root / "data/questions.txt")
        if accounts:
            (root / "data/accounts.txt").write_text(accounts, encoding="ascii")
        yield root


def account(name, password=PW_HASH, coins=0, hp=1000, armor=0, ammo=50, lasers=0, charges=0, missiles=0, layers=0):
    return f"{name} {password} {coins} {hp} {armor} 1 {ammo} {lasers} {charges} {missiles} {layers}\n"


def all_at_once(clients, command, code, timeout=PASSWORD_LIMIT):
    """Send one command from every client before reading any reply; {} stands for the client's name.

    Passwords are hashed on four threads of the server, so this signs a squad in as fast as one pilot.
    """
    for client in clients:
        client.sock.sendall((command.format(client.name) + "\n").encode())
    for client in clients:
        while (reply := client.recv_line(timeout)).startswith("210 "):
            pass
        assert reply.startswith(f"{code} "), (client.name, command, reply)


def sign_in(port, *names, password="pw", machine=None):
    clients = [TestClient(name, port, machine=machine) for name in names]
    all_at_once(clients, "LOGIN {} " + password, 200)
    return clients


def run_parts(script, parts, finished):
    """Run independent parts of a suite side by side, each in its own process with its own server.

    `parts` maps a name to a function without arguments. The script is started again with the name of one part.
    """
    if len(sys.argv) > 1:
        parts[sys.argv[1]]()
        return

    def run(name):
        child = subprocess.Popen([sys.executable, "-X", "utf8", script, name], stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True, encoding="utf-8")
        try:
            output, _ = child.communicate(timeout=180 * SLOWDOWN)
        except subprocess.TimeoutExpired:
            child.kill()
            output = child.communicate()[0] + "\nTIMEOUT"
        return child.returncode, output

    failed = []
    with ThreadPoolExecutor(CORES) as pool:
        for name, (code, output) in zip(parts, pool.map(run, parts)):
            print(f"--- {name}\n{output.rstrip()}")
            if code:
                failed.append(name)
    if failed:
        sys.exit("FAILED: " + ", ".join(failed))
    print("\n" + finished)


def form_squads(*squads):
    """squads: (name, [clients]). The first client of each squad leads it."""
    for name, members in squads:
        expect(members[0], f"TEAM_CREATE {name}", 201)
        for member in members[1:]:
            expect(members[0], f"TEAM_INVITE {member.name}", 200)
            expect(member, f"TEAM_ACCEPT_INVITE {name}", 200)


def start_match(challenger, defender):
    """Both arguments are (name, [clients])."""
    for _, members in (challenger, defender):
        for member in members:
            expect(member, "TEAM_READY 1", 200)
    expect(challenger[1][0], f"CHALLENGE_SEND {defender[0]}", 200)
    expect(defender[1][0], f"CHALLENGE_ACCEPT {challenger[0]}", 200)


def ship(workdir, username):
    keys = ["coins", "hp", "armor", "cannon30", "ammo30", "laser", "laser_charges", "missiles", "armor_layers",
            "status", "locked_until"]
    for row in (Path(workdir) / "data/accounts.txt").read_text().splitlines():
        parts = row.split()
        if parts and parts[0] == username:
            return dict(zip(keys, map(int, parts[2:])))
    raise KeyError(username)
