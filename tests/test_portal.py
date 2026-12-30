#!/usr/bin/env python3
"""PORTAL service: one process per visitor, one account open in many windows (HW5.1, HW6.2)."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import os
import random
import re
import signal
import socket
import subprocess
import sys
import time

from harness import (ANSWER_LIMIT, CLIENT_BIN, FAST_SERVER_BIN, PASSWORD_LIMIT, SERVER_BIN, CliClient, TestClient,
                     account, expect, free_port, game_server, run_parts, service_port, ship, sign_in, start_server,
                     start_service, stop, timers, workspace)

LINUX = sys.platform == "linux"
FAST = timers(fast=True)
PLACES = 64
MACHINES = ("127.0.0.1", "127.0.0.2")       # one address may take at most half of the places
WITH_SERVICES = ("--services", "random", "--local")


@contextmanager
def portal(game_port, binary=None):
    """The service alone next to a running game server: (its process, its port)."""
    proc, port = start_service("PORTAL", "--local", game_port=game_port, binary=binary)
    try:
        yield proc, port
        assert proc.poll() is None, "PORTAL ended"
    finally:
        stop(proc)


def windows(client, user="ann"):
    """How many windows of `user` are open, asked from one of them."""
    reply = expect(client, "WHOAMI", 200).split()
    assert reply[1:3] == ["WHOAMI", user], reply
    return int(reply[3])


def eventually(check, what, timeout=ANSWER_LIMIT):
    """Wait for something the server does on its own, and return it."""
    deadline = time.monotonic() + timeout
    while not (result := check()):
        assert time.monotonic() < deadline, f"after {timeout:.0f} s still not true: {what}"
        time.sleep(0.02)
    return result


def ended(client, timeout=ANSWER_LIMIT):
    """Wait until the server closes the connection. Returns the lines that came before."""
    lines = []
    try:
        while True:
            lines.append(client.recv_line(timeout))
    except TimeoutError:
        raise AssertionError(f"[{client.name}] the connection is still open; got {lines!r}") from None
    except (RuntimeError, OSError):
        return lines


def children(pid):
    """{process: state} of everything started by `pid`; state Z is a zombie."""
    found = {}
    for name in filter(str.isdigit, os.listdir("/proc")):
        try:
            with open(f"/proc/{name}/stat", encoding="ascii", errors="replace") as stat:
                state, parent = stat.read().rpartition(")")[2].split()[:2]
        except OSError:
            continue        # ended while we were looking
        if int(parent) == pid:
            found[int(name)] = state
    return found


def cpu_seconds(pid):
    with open(f"/proc/{pid}/stat", encoding="ascii", errors="replace") as stat:
        return sum(map(int, stat.read().rpartition(")")[2].split()[11:13])) / os.sysconf("SC_CLK_TCK")


def sockets(pid):
    held = [os.readlink(f"/proc/{pid}/fd/{fd}") for fd in os.listdir(f"/proc/{pid}/fd")]
    return [target for target in held if target.startswith("socket:")]


# --------------------------------------------------------------------------- accounts and windows

def accounts():
    rows = "".join(map(account, ("ann", "anna", "bob")))
    with workspace(rows) as root, game_server(root, WITH_SERVICES) as game:
        port = service_port(game, "PORTAL")

        # Five windows sign in at the same moment; a longer name with the same beginning is somebody else
        first, second, third, fourth, other = sign_in(port, "ann", "ann", "ann", "ann", "anna")
        assert [windows(c) for c in (first, second, third, fourth)] == [4] * 4 and windows(other, "anna") == 1
        # The windows do not use up the only session in the game, and a player may open windows as well
        sign_in(game, "ann")

        # One window holds one account
        for attempt in ("LOGIN ann pw", "LOGIN bob pw", "login anna wrong"):
            expect(first, attempt, 409, "'ann'")
        assert windows(first) == 4
        # After LOGOUT it is free for another one. The reply comes after the change, so nobody ever counts too many.
        expect(second, "LOGOUT", 200, "'ann'")
        assert windows(first) == 3
        expect(second, "WHOAMI", 401)
        expect(second, "LOGIN bob pw", 200)
        assert windows(second, "bob") == 1 and windows(first) == 3
        print("[PASS] One account in many windows, one account per window; LOGOUT frees the window")

        expect(third, "QUIT", 221)
        assert windows(first) == 2
        assert ended(third) == []
        fourth.vanish()             # the program was closed without QUIT
        eventually(lambda: windows(first) == 1, "a closed socket ends its window", 1)
        print("[PASS] QUIT and a closed socket are counted at once")


def lock():
    """The game and PORTAL share one rule: more than 3 wrong passwords in a row lock the account."""
    with (workspace(account("ann")) as root, game_server(root, binary=FAST_SERVER_BIN) as game,
          portal(game) as (_, port)):
        opened, = sign_in(port, "ann")
        player, visitor = TestClient("player", game), TestClient("visitor", port)

        for client in (player, visitor, visitor, player):       # the fourth one is still checked, then it is over
            expect(client, "LOGIN ann wrong", 401)
        locked_at = time.monotonic()
        for client in (player, visitor):
            expect(client, "LOGIN ann pw", 429, "bi khoa", "Thu lai sau")
        assert ship(root, "ann")["status"] == 0

        # A window that is already open stays open
        assert windows(opened) == 1
        expect(opened, "PROFILE", 200)

        limit = FAST["ACCOUNT_LOCK_SECONDS"]
        eventually(lambda: visitor.cmd("LOGIN ann pw").startswith("200 "), "the lock ends by itself",
                   limit + 2 + PASSWORD_LIMIT)
        assert time.monotonic() - locked_at >= limit - 1        # the game counts in whole seconds
        assert ship(root, "ann")["status"] == 1
        expect(player, "LOGIN ann pw", 200)
        print("[PASS] Wrong passwords count together, both sides see the lock (Status 0) and its end (Status 1)")


# --------------------------------------------------------------------------- data and framing

def match_row(match_id, squads):
    """squads: two lists of (pilot, damage, hp); the first one wins."""
    pilots = [f"{side}:{name}:{damage}:{hp}" for side, squad in zip("AB", squads) for name, damage, hp in squad]
    size, red, blue = len(squads[0]), "R" * 31, "B" * 31
    return " ".join([str(match_id), "1790000000", "61000", f"{size}v{size}", "VICTORY", red, red, blue, "A", "9",
                     *pilots])


def data():
    """What PORTAL shows is exactly what the game answers to a player."""
    crowd = [f"pilot-{letter * 25}" for letter in "abcdef"]
    history = [match_row(i, ([("ann", 1000, 800)], [("bob", 200, 0)])) for i in range(1, 13)]
    history += [match_row(i, ([(n, 950 * i, 1000) for n in crowd[:3]], [(n, 150, 0) for n in crowd[3:]]))
                for i in range(13, 30)]
    with workspace(account("ann") + account("bob")) as root:
        (root / "data/history.txt").write_text("\n".join(history) + "\n", encoding="ascii")
        with game_server(root, WITH_SERVICES) as game:
            visitor = TestClient("visitor", service_port(game, "PORTAL"))
            for command in ("LOGOUT", "WHOAMI", "PROFILE", "PROFILE bob", "LEADERBOARD", "HISTORY", "HISTORY 1 *"):
                expect(visitor, command, 401)
            expect(visitor, "LOGIN ann pw", 200)
            player, = sign_in(game, "ann")

            for shown, asked in (("PROFILE", "STATS"), ("PROFILE bob", "STATS bob"), ("PROFILE " + crowd[0],) * 2,
                                 ("LEADERBOARD",) * 2, ("LEADERBOARD 3",) * 2, ("leaderboard 3v3 50",) * 2,
                                 ("HISTORY",) * 2, ("HISTORY 2",) * 2, ("HISTORY 3 bob",) * 2, ("HISTORY 16 *",) * 2):
                assert visitor.cmd(shown) == player.cmd(asked.replace("PROFILE", "STATS")), shown
            assert "Wins: 12" in visitor.cmd("PROFILE") and visitor.cmd("HISTORY").count(" | ") == 10
            assert visitor.cmd("HISTORY 16 *").count(" | ") == 16
            for command in ("PROFILE ghost", "HISTORY 5 ghost"):
                expect(visitor, command, 404)
            for wrong in ("LEADERBOARD ELO", "LEADERBOARD WINS 51", "LEADERBOARD WINS 0", "LEADERBOARD WINS 5 x",
                          "HISTORY 17", "HISTORY x", "HISTORY 5 bob x", "PROFILE bob x", "PROFILE " + "x" * 64,
                          "PROFILE \x01", "LOGIN ann", "LOGIN ann pw x", "WHOAMI x", "QUIT now", "STATS bob", "WATCH 1",
                          "TICKET_CHECK x", "PROFILE bob\rSHOP_BUY MISSILE"):
                expect(visitor, wrong, 400)
            assert windows(visitor) == 1
            print("[PASS] Profiles, leaderboards and history equal the game's own answers; bad arguments are refused")

            framing(service_port(game, "PORTAL"))


def framing(port):
    """TCP is a stream: commands arrive glued together or in pieces."""
    glued = TestClient("glued", port)
    glued.sock.sendall(b"LOGIN bob pw\nWHOAMI\r\n\n   \nPROFILE\nQUIT\nWHOAMI\n")
    replies = [glued.recv_line(PASSWORD_LIMIT), *ended(glued)]
    assert [r[:10] for r in replies] == ["200 AUTH b", "200 WHOAMI", "200 STATS ", "221 Tam bi"], replies

    split = TestClient("split", port)
    split.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    for byte in b"LOGIN bob pw\r\nWHOAMI\r\n":
        split.sock.sendall(bytes([byte]))
        time.sleep(0.002)
    assert split.recv_line(PASSWORD_LIMIT) == "200 AUTH bob" and split.recv_line() == "200 WHOAMI bob 1"

    # A line that is too long is refused as a whole; one that never ends costs the connection
    split.sock.sendall(b"PROFILE" + b" " * 3000 + b"ann\nWHOAMI\n")
    assert split.recv_line().startswith("400 ") and split.recv_line() == "200 WHOAMI bob 1"
    endless = TestClient("endless", port)
    try:
        endless.sock.sendall(b"x" * 100_000)
    except OSError:
        pass
    assert ended(endless) == [] and windows(split, "bob") == 1

    # `printf ... | nc` closes its sending side at once and still gets every answer
    piped = TestClient("piped", port)
    piped.sock.sendall(b"LOGIN bob pw\nWHOAMI\nWHOA")
    piped.sock.shutdown(socket.SHUT_WR)
    assert [piped.recv_line(PASSWORD_LIMIT), *ended(piped)] == ["200 AUTH bob", "200 WHOAMI bob 2"]
    print("[PASS] Glued, split, endless and half-closed input is handled line by line")


def alone():
    """PORTAL stays up without the game and says why it cannot help."""
    with workspace(account("ann")) as root:
        server, game = start_server(root)
        try:
            with portal(game) as (_, port):
                ann, = sign_in(port, "ann")
                expect(ann, "PROFILE", 200)
                stop(server)
                expect(ann, "PROFILE", 503)     # Windows needs 2 s to notice that nobody listens on a port
                expect(TestClient("late", port), "LOGIN ann pw", 503, "Server game khong tra loi")
                assert windows(ann) == 1
        finally:
            stop(server)
    print("[PASS] Without the game: 503, and the windows stay open")


# --------------------------------------------------------------------------- places and processes

def visit(port, machine=MACHINES[0]):
    """A new visitor from this address, or None if there is no place for it."""
    sock = socket.create_connection(("127.0.0.1", port), timeout=3, source_address=(machine, 0))
    first = b""
    while not first.endswith(b"\n") and (chunk := sock.recv(4096)):
        first += chunk
    if first.startswith(b"220 "):
        return sock
    assert first.startswith(b"503 ") and sock.recv(1) == b"", first     # told, and then closed
    sock.close()
    return None


def fill(port):
    """Take all places. Those of earlier visitors become free as soon as their process is gone."""
    return [eventually(lambda: visit(port, machine), "every place can be used again")
            for machine in MACHINES for _ in range(PLACES // 2)]


def places():
    with portal(free_port()) as (proc, port):
        resting = LINUX and os.listdir(f"/proc/{proc.pid}/fd")
        for _ in range(3):
            visitors = fill(port)
            assert visit(port, "127.0.0.3") is None, "the 65th visitor must be refused"
            if LINUX:
                assert len(children(proc.pid)) == PLACES
            visitors.pop().close()
            visitors.append(eventually(lambda: visit(port, "127.0.0.3"), "a freed place can be used again"))
            assert visit(port, "127.0.0.3") is None
            assert visit(port) is None

            # The client explains why it cannot get in
            full = subprocess.run([str(CLIENT_BIN), "--service", "PORTAL", "127.0.0.1", str(port)], input=b"",
                                  capture_output=True, timeout=20)
            assert full.returncode == 0 and b"503 PORTAL" in full.stdout, full

            # Everybody leaves at the same moment: many children end, but the kernel may send SIGCHLD only once
            for visitor in visitors:
                visitor.close()
            if LINUX:
                eventually(lambda: not children(proc.pid), "no child is left, not even as a zombie")
                assert os.listdir(f"/proc/{proc.pid}/fd") == resting, "the parent must not keep any connection"

        # Visitors who leave at once. On Linux the parent is stopped meanwhile, mostly just as fork() returns: then the
        # child has ended before the parent could note its process id, and SIGCHLD has to wait for that.
        for _ in range(100):
            visitor = socket.create_connection(("127.0.0.1", port), timeout=3)
            if LINUX:
                time.sleep(random.uniform(0, 0.0002))
                os.kill(proc.pid, signal.SIGSTOP)
            visitor.close()
            if LINUX:
                time.sleep(0.002)
                os.kill(proc.pid, signal.SIGCONT)
        visitors = fill(port)
        for visitor in visitors[PLACES // 2:]:
            visitor.close()
        eventually(lambda: visit(port, MACHINES[1]), "another machine finds a place").close()
        assert visit(port) is None, "one machine may take only half of the places"
        for visitor in visitors[:PLACES // 2]:
            visitor.close()
        print(f"[PASS] {PLACES} places, at most half of them for one address: whoever finds none is told, every place is "
              "used again after about 300 visits" + (", no zombies" if LINUX else ""))


def processes():
    """What fork() adds: a visitor's process can die or be refused without harming anybody else."""
    import resource
    with workspace(account("ann")) as root, game_server(root) as game, portal(game) as (proc, port):
        ann, = sign_in(port, "ann")
        before = set(children(proc.pid))
        victim, = sign_in(port, "ann")
        pid, = set(children(proc.pid)) - before
        assert len(sockets(pid)) == 1, "a visitor's process holds its own connection and nothing else"
        assert windows(ann) == 2
        os.kill(pid, signal.SIGKILL)
        assert ended(victim) == []
        eventually(lambda: windows(ann) == 1, "a killed process frees its window", 1)
        eventually(lambda: pid not in children(proc.pid), "a killed process is reaped")

        if os.geteuid() != 0:       # root may always create processes
            soft, hard = resource.prlimit(proc.pid, resource.RLIMIT_NPROC)
            resource.prlimit(proc.pid, resource.RLIMIT_NPROC, (1, hard))
            assert visit(port) is None, "fork() must fail here"
            resource.prlimit(proc.pid, resource.RLIMIT_NPROC, (soft, hard))

        # No free descriptor: accept() fails again and again. The parent must not burn a whole CPU meanwhile.
        soft, hard = resource.prlimit(proc.pid, resource.RLIMIT_NOFILE)
        used = max(map(int, os.listdir(f"/proc/{proc.pid}/fd"))) + 1
        resource.prlimit(proc.pid, resource.RLIMIT_NOFILE, (used, hard))
        waiting = socket.create_connection(("127.0.0.1", port), timeout=5)
        spent = cpu_seconds(proc.pid)
        time.sleep(0.6)
        assert cpu_seconds(proc.pid) - spent < 0.2, "the parent spins"
        resource.prlimit(proc.pid, resource.RLIMIT_NOFILE, (soft, hard))
        assert waiting.recv(4096).startswith(b"220 ")
        assert windows(ann) == 1
        print("[PASS] kill -9 frees the window at once; without processes or descriptors PORTAL refuses or waits")


def crash():
    """kill -9 of the whole server: every visitor's process ends too, so the next start gets all its ports."""
    def start(port):
        server = subprocess.Popen([str(SERVER_BIN), str(port), "--services", "fixed", "--local"], cwd=root,
                                  stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

        def ready():
            assert server.poll() is None, "the server ended"
            try:
                return TestClient("probe", port)
            except OSError:
                return None
        eventually(ready, "the server accepts players", 30)
        return server, service_port(port, "PORTAL")

    with workspace(account("ann")) as root:
        game = free_port()
        server, port = start(game)
        assert port == game + 1
        visitors = [*sign_in(port, "ann"), TestClient("silent", port), TestClient("silent", port)]
        family = [grandchild for child in children(server.pid) for grandchild in children(child)]
        assert len(family) == 3 and all(len(sockets(pid)) == 1 for pid in family), family

        server.kill()
        server.wait()
        for visitor in visitors:
            assert ended(visitor) == []
        server, port = start(game)
        try:
            assert port == game + 1, "the old port must be free again"
            ann, = sign_in(port, "ann")
            assert windows(ann) == 1
        finally:
            stop(server)
        assert ended(ann) == []     # an orderly stop ends the visitors as well
        print("[PASS] kill -9 of the server ends every visitor; the restart gets the same ports at once")


# --------------------------------------------------------------------------- time limits

def limits():
    idle, stall = FAST["PORTAL_IDLE_MS"] / 1000, FAST["SEND_STALL_MS"] / 1000
    with workspace(account("ann")) as root, game_server(root) as game, portal(game, FAST_SERVER_BIN) as (_, port):
        cli = CliClient("--service", "PORTAL", "127.0.0.1", port)
        cli.wait_for("0. Quay lai")
        busy, = sign_in(port, "ann")

        def ask_until(done, timeout, meanwhile=lambda: None):
            """The busy visitor keeps asking until something happens to another one."""
            start = asked = time.monotonic()
            while not done(windows(busy)):
                assert time.monotonic() - asked < 1, "a visitor had to wait for somebody else"
                assert asked - start < timeout, "nothing happened"
                meanwhile()
                time.sleep(0.1)
                asked = time.monotonic()

        def open_window(name):
            client = TestClient(name, port)
            client.sock.sendall(b"LOGIN ann pw\n")
            ask_until(lambda count: count == 2, PASSWORD_LIMIT)
            assert client.recv_line() == "200 AUTH ann"
            return client

        # One says nothing at all, the other one sends a letter now and then but never a whole command
        started = time.monotonic()
        quiet, dripper = open_window("quiet"), TestClient("dripper", port)
        ask_until(lambda count: count == 1, 2 * idle + 1, lambda: dripper.sock.send(b"W"))
        assert time.monotonic() - started > 0.8 * idle
        farewell = ended(quiet, 1)
        assert len(farewell) == 1 and farewell[0].startswith("221 "), farewell
        ended(dripper, 1)

        # Asks for a lot and never reads: its own process waits for it, nobody else does
        deaf = open_window("deaf")
        started = time.monotonic()
        deaf.sock.setblocking(False)
        try:
            while True:
                deaf.sock.send(b"x\n" * 5000)
        except OSError:
            pass
        ask_until(lambda count: count == 1, stall + 5)
        assert time.monotonic() - started > 0.8 * stall
        print("[PASS] Silent, dripping and deaf visitors are dropped in time; a busy one stays and never waits")

        cli.send("4", "")
        cli.wait_for("221 Ban khong gui lenh nao qua lau")
        assert cli.proc.wait(timeout=5) == 0
        cli.close()
        print("[PASS] The client shows why its window was closed")


# --------------------------------------------------------------------------- the menu of the client

def menu():
    history = "\n".join([match_row(1, ([("ann", 1000, 800)], [("bob", 200, 0)])),
                         "2 1790000000 30500 1v1 SURRENDER Sky Sun Sky B 4 A:ann:0:400 B:bob:600:1000",
                         "3 1790000000 9000 1v1 CANCELLED - Sun Sky B 2 A:ann:0:800 B:bob:200:1000"]) + "\n"
    with workspace(account("ann") + account("bob")) as root:
        (root / "data/history.txt").write_text(history, encoding="ascii")
        with game_server(root) as game, portal(game) as (proc, port):
            args = ("--service", "PORTAL", "127.0.0.1", port)
            cli = CliClient(*args)
            cli.wait_for("0. Quay lai")

            def choose(*inputs, shows):
                cli.send(*inputs)
                return "\n".join(cli.wait_for(shows))
            choose("2", shows="401 Vui long dang nhap truoc!")
            choose("1", "ann", "wrong", shows="401 Sai ten dang nhap hoac mat khau!")
            choose("1", "ann", "pw", shows="da dang nhap bang tai khoan ann")
            choose("1", shows="Hay dang xuat truoc")
            other, = sign_in(port, "ann")
            choose("6", shows="Tai khoan ann dang mo 2 cua so")
            other.close()

            page = choose("2", shows="50.0%")
            assert "THONG KE CUA ann" in page and re.search(r"\n +2 +1 +1 +50\.0% +1 +0 +0 +1000 +1/2$", page), page
            page = choose("3", "bob", shows="50.0%")
            assert "THONG KE CUA bob" in page and re.search(r" 800 +2/2$", page), page
            choose("3", "ghost", shows="404 ")
            choose("3", "two words", shows="khong duoc chua khoang trang")
            page = choose("4", "damage 1", shows=" ann ")
            assert "THEO DAMAGE" in page and re.search(r" 1  ann +1 +1 +50\.0% +1000 +1 +0 +0$", page), page
            page = choose("5", "", shows="bob gay 200, con HP 0")
            for fact in ("LICH SU: 3 TRAN", "Sun - Sky: bi huy", "Sky thang Sun (dau hang)", " 0:30.5  1v1     4  ",
                         "Sky: bob gay 600, con HP 1000"):
                assert fact in page, (fact, page)
            assert " | " not in page, page
            assert "LICH SU: 3 TRAN" in choose("5", "bob", shows="bob gay 200, con HP 0")
            assert "LICH SU: 1 TRAN" in choose("5", "1 *", shows="bob gay 200, con HP 1000")
            choose("5", "17", shows="400 Cu phap: HISTORY")
            choose("8", shows="tu 0 den 7")
            choose("7", shows="Da dang xuat")
            choose("6", shows="401 ")
            choose("0", shows="221 ")
            assert cli.proc.wait(timeout=5) == 0
            cli.close()
            print("[PASS] Every item of the menu, shown as tables")

            # The input may end at any prompt: the client leaves politely and never waits for more
            def run(typed):
                return typed, subprocess.run([str(CLIENT_BIN), *map(str, args)], input=typed.encode(), timeout=60,
                                             capture_output=True)
            signed_in = "1\nann\npw\n"
            scripts = ["", "1\n", "1\nann\n", "1\nann\npw"]
            scripts += [signed_in + more for more in ("3\n", "4\n", "5\n", "6\n0")]
            with ThreadPoolExecutor(8) as pool:
                for typed, done in pool.map(run, scripts):
                    assert done.returncode == 0 and b"221 Tam biet" in done.stdout, (typed, done)

            # The service disappears while the user is reading
            cli = CliClient(*args)
            cli.wait_for("0. Quay lai")
            stop(proc)
            cli.send("6")
            cli.wait_for("Mat ket noi voi PORTAL")
            assert cli.proc.wait(timeout=5) == 0
            cli.close()
            late = run("")[1]
            assert late.returncode == 0 and b"Khong ket noi duoc toi PORTAL" in late.stdout, late
            proc.poll = lambda: None        # ended on purpose
        print("[PASS] End of input at every prompt, a lost connection and a missing service all end the menu")


if __name__ == "__main__":
    parts = {"accounts": accounts, "lock": lock, "data": data, "alone": alone, "places": places, "limits": limits,
             "menu": menu}
    if LINUX:
        parts.update(processes=processes, crash=crash)
    run_parts(__file__, parts, "ALL PORTAL TESTS PASSED!" if LINUX
              else "ALL PORTAL TESTS PASSED! (processes, zombies and kill -9 are tested on Linux only)")
