#!/usr/bin/env python3
"""OBSERVER service: live viewers of every match in one select() loop (HW7.2), login and logout (HW5.1)."""

from contextlib import contextmanager, suppress
import os
import random
import re
import select
import socket
import subprocess
import sys
import threading
import time

from harness import (ANSWER_LIMIT, FAST_SERVER_BIN, PASSWORD_LIMIT, SERVER_BIN, SLOWDOWN, CliClient, TestClient, account,
                     all_at_once, expect, form_squads, game_server, run_parts, service_port, sign_in, start_match,
                     start_server, start_service, stop, timers, workspace)

WITH_SERVICES = ("--services", "random", "--first-turn", "challenger")
MAX_VIEWERS = 100
PER_MACHINE = 32        # one address cannot take all places, nor all password checks
MAX_CHECKS = 32


class Viewer(TestClient):
    def __init__(self, port, user=None, machine=None):
        super().__init__(user or "visitor", port, machine=machine)
        if user:
            expect(self, f"LOGIN {user} pw", 200)

    def replies(self, count):
        """The next `count` answers to commands that were sent without waiting."""
        found = []
        while len(found) < count:
            line = self.recv_line(PASSWORD_LIMIT)
            if not line.startswith("210 "):
                found.append(line)
        return found

    def rest(self):
        """Everything until the server closes the connection."""
        self.sock.settimeout(ANSWER_LIMIT)
        with suppress(ConnectionError):
            while chunk := self.sock.recv(65536):
                self.buf += chunk
        return self.buf.decode().splitlines()


class StubGame:
    """A scripted game server: password checks that can be held back, and a feed under full control."""

    def __init__(self, *states):
        self.states = states        # the snapshot for the next WATCH connection
        self.mode = "open"          # "closed": hangs up at once; "silent": accepts and never says a word
        self.answering = threading.Event()
        self.answering.set()
        self.lock = threading.Lock()
        self.dialled = 0            # connections so far
        self.running = self.peak = 0    # password checks: now, and the most at one time
        self.watcher = None
        self.listener = socket.create_server(("127.0.0.1", 0), backlog=200)
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            sock, _ = self.listener.accept()
            self.dialled += 1
            threading.Thread(target=self._serve, args=(sock,), daemon=True).start()

    def _serve(self, sock):
        with sock, suppress(OSError):
            if self.mode == "closed":
                return
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            if self.mode == "open":
                sock.sendall(b"220 stub\n")
                verb, *args = sock.makefile(errors="replace").readline().split()
                if verb == "WATCH":
                    self.watcher = sock
                    self.emit(f"200 WATCH 1 {len(self.states)}", *self.states)
                else:
                    self._check(sock, *args)
            sock.recv(1)            # until OBSERVER hangs up

    def _check(self, sock, user, password):
        with self.lock:
            self.running += 1
            self.peak = max(self.peak, self.running)
        try:
            while not self.answering.is_set():
                if select.select([sock], [], [], 0.02)[0] and not sock.recv(1):
                    return
            sock.sendall((f"200 AUTH {user}\n" if password == "pw" else "401 Sai mat khau!\n").encode())
        finally:
            with self.lock:
                self.running -= 1

    def emit(self, *lines):
        self.watcher.sendall("".join(line + "\n" for line in lines).encode())

    def cut(self):
        self.watcher.shutdown(socket.SHUT_RDWR)


def state(match_id, hp=1000, pilots=("ann", "bob"), turn=1):
    """The first line about a duel, as the game sends it."""
    a, b = pilots
    return (f"210 FEED {match_id} STATE Red 1 {a} {hp} 0 Blue 1 {b} 1000 500 TURN {turn} {a} 12000 "
            f"MATCH {match_id} 12000 SHIELDS 0")


@contextmanager
def observer(game_port, binary=None):
    """OBSERVER alone, without the game server that normally starts it."""
    proc, port = start_service("OBSERVER", game_port=game_port, binary=binary)
    try:
        yield port
        assert proc.poll() is None, f"OBSERVER died with code {proc.returncode}"
    finally:
        stop(proc)


def until(check, timeout=ANSWER_LIMIT):
    """Poll until check() is true and return its last value."""
    deadline = time.monotonic() + timeout
    while not (value := check()) and time.monotonic() < deadline:
        time.sleep(0.02)
    return value


def matches_listed(viewer, count=""):
    """MATCHES as {id: fields}, once it lists `count` matches: OBSERVER may need a second to find the game."""
    reply = until(lambda: (r := expect(viewer, "MATCHES", 200)).startswith(f"200 MATCHES {count}") and r)
    assert reply, viewer.cmd("MATCHES")
    return {int(row.split()[0]): row.split()[1:] for row in reply.split(" | ")[1:]}


def who(viewer):
    """The answer to WHO as {account: windows}."""
    head, *rows = expect(viewer, "WHO", 200).split(" | ")
    table = {name: int(windows) for name, windows in map(str.split, rows)}
    assert head == f"200 WHO {len(table)}", (head, rows)        # every account once
    return table


def about(feed, match_id):
    return [line for line in feed if line.startswith(f"210 FEED {match_id} ")]


def same_board(fields, pilot):
    """Compare the fields of a STATE with the game's BATTLE_STATUS UI: all equal, except a moment of turn time."""
    game = expect(pilot, "BATTLE_STATUS UI", 200).split()[2:-2]
    clock = game.index("TURN") + 3
    late = abs(int(fields[clock]) - int(game[clock]))
    return late < 700 * SLOWDOWN and fields[:clock] + fields[clock + 1:] == game[:clock] + game[clock + 1:]


def check_board(viewer, pilot, match_id):
    """The feed may be a moment behind the pilot's own reply, but it has to arrive at the same state."""
    assert until(lambda: same_board(matches_listed(viewer)[match_id], pilot), 3), (
        viewer.cmd("MATCHES"), pilot.cmd("BATTLE_STATUS UI"))


# --------------------------------------------------------------------------- real matches

def matches():
    names = ("ann", "bob", "cat", "dan", "eve", "fay")
    rows = "".join(account(n, missiles=2, armor=500, layers=1) for n in names) + account("vic") + account("wes")
    with workspace(rows) as root, game_server(root, WITH_SERVICES) as port:
        ob = service_port(port, "OBSERVER")
        ann, bob, cat, dan, eve, fay = sign_in(port, *names)
        raw = Viewer(port)              # the game's own feed: what every viewer must see
        expect(raw, "WATCH 1", 200)
        duel, squads = (("Red", [ann]), ("Blue", [bob])), (("Gold", [cat, dan]), ("Jade", [eve, fay]))
        form_squads(*duel, *squads)
        everything, twin, single, quitter, late = (Viewer(ob, name) for name in ("vic", "wes", "vic", "wes", "vic"))
        start_match(*duel)
        matches_listed(everything, 1)
        raw.cmd("SERVICES")             # its answer comes after everything the game has fed so far
        start = len(raw.feed)
        for viewer, what in ((everything, "ALL"), (twin, "all"), (single, "1"), (quitter, "1")):
            assert expect(viewer, f"WATCH {what}", 200) == f"200 WATCH {what.upper()} 1"
        start_match(*squads)            # begins while two viewers already watch everything
        everything.line("FEED 2 STATE")

        def play(match_id, pilot, command):
            expect(pilot, command, 200)
            check_board(everything, ann if match_id == 1 else cat, match_id)

        play(1, ann, "ATTACK bob CANNON30")
        play(2, cat, "ATTACK eve CANNON30")
        play(1, bob, "DEFEND")
        play(2, eve, "DEFEND")
        play(2, dan, "ATTACK eve MISSILE")      # through the shield, into the armor
        play(1, ann, "ATTACK bob MISSILE")
        play(1, bob, "BATTLE_PASS")
        expect(quitter, "UNWATCH", 200)
        seen = len(quitter.feed)
        play(1, ann, "ATTACK bob CANNON30")
        play(1, bob, "DEFEND")
        expect(ann, "ATTACK bob MISSILE", 200)  # the last one

        fay.vanish()                            # she held the turn: OFFLINE, SKIP, next pilot
        everything.line("SKIP fay")
        fay, = sign_in(port, "fay")
        everything.line("ONLINE fay")
        play(2, cat, "DEFEND")
        play(2, eve, "ATTACK cat CANNON30")
        time.sleep(1.2)                         # let the clock of this turn run
        assert expect(late, "WATCH 2", 200) == "200 WATCH 2 1"
        board = late.line("FEED 2 STATE").split()[4:]
        assert board[-3:] == ["1", "cat", "200"], board
        assert same_board(board, cat), (board, cat.cmd("BATTLE_STATUS UI"))
        raw.cmd("SERVICES")
        joined = len(raw.feed)

        play(2, dan, "ATTACK fay MISSILE")
        play(2, fay, "BATTLE_PASS")             # cat's turn again: the rest of her shield is gone
        expect(eve, "BATTLE_SURRENDER", 200)

        # One comparison for order and completeness: the lines of the game, without the TURN that precedes a STATE
        for viewer, ids in ((raw, (1, 2)), (everything, (1, 2)), (twin, (1, 2)), (single, (1,)), (late, (2,))):
            for match_id in ids:
                viewer.line(f"FEED {match_id} RESULT")
        sent = [line for line in raw.feed[start:] if not line.startswith("210 FEED 2 TURN 1 ")]
        assert everything.feed[1:] == sent and twin.feed[1:] == sent, (everything.feed, sent)
        assert single.feed[1:] == about(sent, 1), (single.feed, about(sent, 1))
        assert late.feed[1:] == about(raw.feed[joined:], 2), (late.feed, about(raw.feed[joined:], 2))
        assert about(sent, 2)[0].startswith("210 FEED 2 STATE Gold 2 cat 1000 500")
        for match_id, pilot in ((1, ann), (2, cat)):
            logged = expect(pilot, "BATTLE_LOG", 200).split(" | ")[1:]
            assert [line.split(" ", 4)[4] for line in about(everything.feed, match_id) if " LOG " in line] == logged
        assert [everything.line(f"FEED {match_id} RESULT").split(" RESULT ")[1] for match_id in (2, 1)] == (
            expect(raw, "HISTORY 2 *", 200).split(" | ")[1:])       # newest first
        assert all(everything.line(f" {kind} ") for kind in ("HIT", "DEFEND", "PASS", "SKIP", "OFFLINE", "ONLINE"))

        expect(quitter, "WHO", 200)             # a line for it would have come before this answer
        assert len(quitter.feed) == seen and quitter.feed[1:] == single.feed[1:seen], quitter.feed
        assert expect(single, "MATCHES", 200) == "200 MATCHES 0"
        expect(single, "WATCH 1", 404)
        assert expect(single, "WATCH ALL", 200) == "200 WATCH ALL 0"
    print(f"[PASS] 1v1 and 2v2 at once: {len(sent)} lines, complete, in order and equal for every viewer")
    print("[PASS] After every action MATCHES equals BATTLE_STATUS UI; a late viewer starts from the same state")
    print("[PASS] LOG lines equal BATTLE_LOG, RESULT equals the row in the history, UNWATCH stops the feed")


def restart():
    names = ("ann", "bob", "cat", "dan")
    with workspace("".join(map(account, names)) + account("vic")) as root:
        game, port = start_server(root)
        try:
            with observer(port) as ob:
                ann, bob, cat, dan = sign_in(port, *names)
                everything, single = Viewer(ob, "vic"), Viewer(ob, "vic")
                form_squads(("Red", [ann]), ("Blue", [bob]), ("Gold", [cat]), ("Jade", [dan]))
                start_match(("Red", [ann]), ("Blue", [bob]))
                start_match(("Gold", [cat]), ("Jade", [dan]))
                matches_listed(everything, 2)
                expect(everything, "WATCH ALL", 200)
                expect(single, "WATCH 1", 200)
                expect(ann, "ATTACK bob CANNON30", 200)
                check_board(everything, ann, 1)

                game.kill()
                game.wait()
                everything.line("GAME OFFLINE")
                assert matches_listed(everything, 2)[1][:8] == "Red 1 ann 1000 0 Blue 1 bob".split()
                expect(Viewer(ob), "LOGIN vic pw", 503)
                game = subprocess.Popen(game.args, cwd=root, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
                everything.line("GAME ONLINE", timeout=15)
                everything.line("FEED 2 GONE")
                single.line("FEED 1 GONE")
                matches_listed(everything, 0)

                # The unfinished matches left no trace in the history, so their numbers are given out again
                cat, dan = sign_in(port, "cat", "dan")
                form_squads(("Gold", [cat]), ("Jade", [dan]))
                start_match(("Gold", [cat]), ("Jade", [dan]))
                everything.line("FEED 1 STATE Gold 1 cat")
                expect(cat, "ATTACK dan CANNON30", 200)
                check_board(everything, cat, 1)
                single.cmd("WHO")
                assert single.feed[-1] == "210 FEED 1 GONE", single.feed
        finally:
            stop(game)
    print("[PASS] The game server crashed and came back: viewers are told, old matches leave, new ones are right")


# --------------------------------------------------------------------------- accounts

def accounts():
    with workspace(account("ann") + account("bob")) as root, game_server(root, WITH_SERVICES, FAST_SERVER_BIN) as port:
        ob = service_port(port, "OBSERVER")
        visitor = Viewer(ob)
        for command in ("WHO", "MATCHES", "WATCH ALL", "UNWATCH", "LOGOUT"):
            expect(visitor, command, 401)
        expect(visitor, "LOGIN", 400)
        expect(visitor, "LOGIN ann", 400)
        expect(visitor, "LOGIN ghost pw", 401)
        expect(visitor, "LOGIN ann wrong", 401)
        expect(visitor, "LOGIN ann pw", 200, "'ann'")
        expect(visitor, "LOGIN bob pw", 409)

        # One account in several windows, also while it is logged in to the game itself
        sign_in(port, "ann")
        first, second, third = (Viewer(ob, name) for name in ("ann", "bob", "ann"))
        assert who(visitor) == {"ann": 3, "bob": 1}
        first.close()
        third.vanish()
        assert until(lambda: who(visitor) == {"ann": 1, "bob": 1}), who(visitor)
        expect(visitor, "LOGOUT", 200)
        assert who(second) == {"bob": 1}
        expect(visitor, "WHO", 401)

        # More than three wrong passwords lock the account everywhere; windows that are open stay open
        for _ in range(3):
            expect(visitor, "LOGIN bob wrong", 401)
        assert visitor.cmd("LOGIN bob wrong").startswith(("401 ", "429 "))
        expect(visitor, "LOGIN bob pw", 429, "khoa")
        expect(TestClient("bob", port), "LOGIN bob pw", 429, "khoa")
        expect(second, "WHO", 200)
        assert until(lambda: visitor.cmd("LOGIN bob pw").startswith("200 ")), "the lock never ended"
        assert who(visitor) == {"bob": 2}
    print("[PASS] Login rules, one account in several windows, WHO, and the lock shared with the game")


# --------------------------------------------------------------------------- the byte stream

def commands():
    game = StubGame(state(7), state(9, pilots=("cat", "dan")))
    with observer(game.port) as port:
        steady = Viewer(port, "vic")
        rows = matches_listed(steady, 2)
        assert " ".join(rows[7]).startswith("Red 1 ann 1000 0 Blue 1 bob 1000 500 TURN 1 ann ")
        script = b"login ann pw\r\n\n  \nWHO\nWATCH 9\nwatch\nWATCH 0\nWATCH 8\nUNWATCH\nFOO bar\nLOGOUT\nWHO\nQUIT\n"
        codes = ["200", "200", "200", "210", "400", "400", "404", "200", "400", "200", "401", "221"]

        glued = Viewer(port)
        glued.sock.sendall(script + b"WHO\n")
        got = glued.rest()
        assert [line[:3] for line in got] == codes and got[1] == "200 WHO 2 | vic 1 | ann 1", got
        assert got[2:4] == ["200 WATCH 9 1", got[3]] and got[3].startswith("210 FEED 9 STATE Red 1 cat 1000 0 "), got
        slow = Viewer(port)
        slow.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        for byte in script:
            slow.sock.sendall(bytes([byte]))
            time.sleep(0.002)
        assert [line[:3] for line in slow.rest()] == codes

        # Answers keep the order of the commands although the password check takes its time; others do not wait
        game.answering.clear()
        eager = Viewer(port)
        eager.sock.sendall(b"LOGIN eve pw\nWHO\nLOGOUT\nLOGIN eve bad\nMATCHES\n")
        assert until(lambda: game.running == 1)
        assert who(steady) == {"vic": 1}
        assert not eager.drain_notifications(), "answered before the login was decided"
        game.answering.set()
        got = eager.replies(5)
        assert [line[:3] for line in got] == ["200", "200", "200", "401", "401"] and "eve 1" in got[1], got

        # A line that is too long is one mistake, however long it is and however it is cut
        for size in (2048, 5000, 200000):
            eager.sock.sendall(b"X" * size + b" WHO\nFOO\n")
            got = eager.replies(2)
            assert "qua dai" in got[0] and got[1].startswith("401 "), (size, got)
        eager.sock.sendall(b"WHO\0\nFOO\n")
        assert [line[:3] for line in eager.replies(2)] == ["400", "401"]

        # No more input is not a goodbye: what was asked before is still answered
        half = Viewer(port, "eve")
        half.sock.sendall(b"WHO\nMATCHES\n" * 10)
        half.sock.shutdown(socket.SHUT_WR)
        assert [line[:9] for line in half.rest()] == ["200 WHO 2", "200 MATCH"] * 10
        half = Viewer(port)
        half.sock.sendall(b"LOGIN eve pw\nWHO\n")
        half.sock.shutdown(socket.SHUT_WR)
        assert [line[:9] for line in half.rest()] == ["200 Dang ", "200 WHO 2"]

        # LOGOUT ends the subscription as well
        expect(eager, "LOGIN eve pw", 200)
        expect(eager, "WATCH ALL", 200)
        game.emit("210 FEED 7 TURN 2 bob 12000")
        eager.line("FEED 7 TURN 2")
        expect(eager, "LOGOUT", 200)
        expect(steady, "WATCH 7", 200)
        game.emit("210 FEED 7 TURN 3 ann 12000")
        steady.line("FEED 7 TURN 3")
        expect(eager, "WHO", 401)
        assert "TURN 3" not in "".join(eager.feed)

        # Noise from several connections at once
        rng = random.Random(72)
        words = [b"LOGIN", b"WATCH", b"ALL", b"7", b"WHO", b"-1", b"99999999999999999999", b"%s%n", b"\xff\xfe", b"\0"]
        for _ in range(12):
            noise = b"".join(rng.choice(words) + rng.choice((b" ", b"\n", b"\r\n", b"")) for _ in range(3000))
            noisy = Viewer(port)
            with suppress(ConnectionError):
                noisy.sock.sendall(noise)
            noisy.vanish()
        expect(steady, "WHO", 200)
    print("[PASS] Glued, single bytes, too long, NUL, noise: every command is answered once and in order")


# --------------------------------------------------------------------------- the connection to the game

def resync():
    game = StubGame(state(1), state(2, pilots=("cat", "dan")), state(3, pilots=("eve", "fay")))
    game.mode = "silent"
    with observer(game.port) as port:
        # The first connection never gets a greeting: only giving it up after five seconds leads to the matches
        assert until(lambda: game.dialled == 1)
        game.mode = "open"
        everything, first, second, idle = (Viewer(port, name) for name in ("vic", "wes", "xia", "yen"))
        matches_listed(everything, 3)
        for viewer, what in ((everything, "ALL"), (first, 1), (second, 2)):
            expect(viewer, f"WATCH {what}", 200)
            viewer.cmd("WHO")
            viewer.feed.clear()

        game.mode = "closed"
        game.cut()
        everything.line("GAME OFFLINE")
        assert sorted(matches_listed(everything, 3)) == [1, 2, 3]       # the table survives
        expect(idle, "WATCH 1", 200)
        assert idle.line("GAME OFFLINE") and idle.feed[0].startswith("210 FEED 1 STATE"), idle.feed
        expect(idle, "UNWATCH", 200)
        idle.feed.clear()
        expect(Viewer(port), "LOGIN zoe pw", 503)
        # Match 1 went on, 2 has ended, 3 is another match with the same number, 4 is new
        game.states = (state(1, 750, turn=5), state(3, pilots=("gus", "hal")), state(4, pilots=("ida", "jon")))
        game.mode = "open"
        everything.line("FEED 2 GONE", timeout=8)
        assert everything.feed == ["210 GAME OFFLINE", "210 GAME ONLINE", game.states[0], "210 FEED 3 GONE",
                                   game.states[1], game.states[2], "210 FEED 2 GONE"], everything.feed
        rows = matches_listed(everything, 3)
        assert sorted(rows) == [1, 3, 4] and rows[1][3] == "750" and rows[3][2] == "gus", rows

        # Whoever followed match 2 follows nothing now, even if that number comes back
        game.emit("210 FEED 1 LOG 5 900 HIT ann bob LASER 400 0 400 0 1000 100", "210 FEED 2 TURN 1 cat 12000",
                  state(2, pilots=("cat", "dan")), "210 FEED 1 TURN 6 bob 12000")
        everything.line("FEED 1 TURN 6")
        first.line("FEED 1 TURN 6")
        assert first.feed[:3] == ["210 GAME OFFLINE", "210 GAME ONLINE", game.states[0]] and len(first.feed) == 5
        second.cmd("WHO")
        idle.cmd("WHO")
        assert second.feed == ["210 GAME OFFLINE", "210 GAME ONLINE", "210 FEED 2 GONE"], second.feed
        assert not idle.feed, idle.feed
        assert "210 FEED 2 TURN 1 cat 12000" not in everything.feed     # part of the STATE that follows it
    print("[PASS] Lost and found again: matches survive or are reported gone, also when a number is used twice")


# --------------------------------------------------------------------------- many viewers

def crowd():
    game = StubGame(state(1))
    with observer(game.port) as port:
        def crowd_of(count):    # from four computers
            return [Viewer(port, machine=f"127.0.0.{2 + i % 4}") for i in range(count)]

        # Connections that never log in cannot keep anybody out: the oldest gives way
        silent = crowd_of(MAX_VIEWERS)
        steady = Viewer(port, "vic")
        assert silent[0].rest() == []
        for visitor in silent:
            visitor.vanish()

        # One computer gets a part of the places. Its silent connections give way, the others stay.
        greedy = [Viewer(port, "eve", "127.0.0.2") for _ in range(PER_MACHINE - 1)]
        silent = Viewer(port, machine="127.0.0.2")
        greedy.append(Viewer(port, "eve", "127.0.0.2"))
        assert silent.rest() == []
        with socket.create_connection(("127.0.0.1", port), 5, ("127.0.0.2", 0)) as refused:
            assert refused.makefile().read() == "503 OBSERVER da du nguoi xem. Thu lai sau.\n"
        assert who(steady) == {"vic": 1, "eve": PER_MACHINE}
        for viewer in greedy:
            viewer.vanish()
        assert until(lambda: who(steady) == {"vic": 1})

        # Many checks at once, but never more than the game can spare
        game.answering.clear()
        fans = crowd_of(MAX_VIEWERS - 1)
        for i, fan in enumerate(fans):
            fan.sock.sendall(b"LOGIN fan%d pw\n" % (i % 50))
        assert until(lambda: game.running == MAX_CHECKS), game.running
        for _ in range(50):
            assert who(steady) == {"vic": 1}
        game.answering.set()
        assert all(fan.replies(1)[0].startswith("200 ") for fan in fans)
        assert game.peak == MAX_CHECKS, game.peak
        assert who(steady) == {"vic": 1, "fan49": 1, **{f"fan{i}": 2 for i in range(49)}}

        # Everybody is logged in now: no place for number 101 until somebody leaves
        with socket.create_connection(("127.0.0.1", port), timeout=5) as refused:
            assert refused.makefile().read() == "503 OBSERVER da du nguoi xem. Thu lai sau.\n"
        fans.pop().vanish()
        assert until(lambda: who(steady)["fan48"] == 1)
        newcomer = Viewer(port, "vic")
        for fan in fans[:5]:
            expect(fan, "WATCH ALL", 200)
        game.emit("210 FEED 1 TURN 2 bob 12000")
        assert all(fan.line("FEED 1 TURN 2") for fan in fans[:5])

        # Somebody who has stopped sending still waits for the answer, but gives way when the place is needed
        expect(newcomer, "LOGOUT", 200)
        dialled = game.dialled
        game.answering.clear()
        newcomer.sock.sendall(b"LOGIN vic pw\n")
        newcomer.sock.shutdown(socket.SHUT_WR)
        assert until(lambda: game.running == 1)

        def admitted():         # false as long as the service has not yet read that the newcomer has stopped
            with socket.create_connection(("127.0.0.1", port), timeout=ANSWER_LIMIT) as visitor:
                return visitor.makefile().readline().startswith("220 ")

        assert until(admitted)
        assert until(lambda: game.running == 0), "the connection to the game is still open"
        for _ in range(10):
            who(steady)
        assert game.dialled == dialled + 1, "asked again for somebody who has left"
        game.answering.set()
    print(f"[PASS] {MAX_VIEWERS} viewers and no more, {PER_MACHINE} of them from one computer; silent visitors give way; "
          f"{MAX_CHECKS} password checks at a time")

    if os.name == "nt":
        return
    # An fd_set of Linux ends at descriptor 1023: start the service with nearly all lower numbers in use
    with workspace() as root:
        launcher = root / "launcher"
        launcher.write_text(f"#!{sys.executable}\nimport os, sys\n"
                            "from resource import RLIMIT_NOFILE, getrlimit, setrlimit\n"
                            "setrlimit(RLIMIT_NOFILE, (2048, getrlimit(RLIMIT_NOFILE)[1]))\n"
                            "while os.dup2(0, os.open('/dev/null', os.O_RDONLY)) < 1015: pass\n"
                            f"os.execv({str(SERVER_BIN)!r}, sys.argv)\n")
        launcher.chmod(0o755)
        with observer(game.port, launcher) as port:
            inside, refusal = [Viewer(port, "vic")], None
            while not refusal:
                assert len(inside) < 10, "a descriptor beyond FD_SETSIZE was accepted"
                try:
                    inside.append(Viewer(port))
                except AssertionError as error:         # not the usual greeting
                    refusal = str(error)
            assert "503 OBSERVER da du nguoi xem" in refusal, refusal
            expect(inside[-1], "LOGIN vic pw", 503)
            matches_listed(inside[0], 1)
            inside.pop().vanish()
            assert until(lambda: inside[-1].cmd("LOGIN vic pw").startswith("200 "))
    print(f"[PASS] Descriptors beyond FD_SETSIZE are refused, the {len(inside)} others are served")


def follow(viewer, arrived):
    """Note the moment when each turn of match 1 reaches a viewer, until the match ends."""
    while " RESULT " not in (line := viewer.recv_line(timeout=10 * SLOWDOWN)):
        if match := re.match(r"210 FEED 1 TURN (\d+) ", line):
            arrived[int(match[1])] = time.monotonic()


def deaf():
    """Runs on server_fast: a peer that accepts nothing for 1.5 seconds is gone."""
    stall = timers(fast=True)["SEND_STALL_MS"] / 1000
    game = StubGame(*(state(i, pilots=(f"a{i}" + "x" * 20, f"b{i}" + "y" * 20)) for i in range(1, 33)))
    with observer(game.port, FAST_SERVER_BIN) as port:
        steady = Viewer(port, "vic")
        matches_listed(steady, 32)
        viewers = [Viewer(port, f"fan{i}") for i in range(5)]
        arrived = [{} for _ in viewers]
        turns = range(2, 2 + int((stall + 2) * 50))
        threads = [threading.Thread(target=follow, args=pair) for pair in zip(viewers, arrived)]
        for viewer in viewers:
            expect(viewer, "WATCH ALL", 200)
        for thread in threads:
            thread.start()

        # It asks for far more than fits into all buffers on the way and never reads
        silent = Viewer(port, "deaf")
        silent.sock.setblocking(False)
        with suppress(BlockingIOError):
            for _ in range(200):
                silent.sock.send(b"WATCH ALL\n" * 100)
        asked = time.monotonic()
        sent, gone = {}, None
        for turn in turns:
            sent[turn] = time.monotonic()
            game.emit(f"210 FEED 1 TURN {turn} ann 12000")
            if not gone and "deaf" not in who(steady):
                gone = time.monotonic() - asked
            time.sleep(0.02)
        game.emit("210 FEED 1 RESULT -")
        for thread in threads:
            thread.join()
        assert gone, "the viewer that never reads is still there"
        assert all(sorted(times) == list(turns) for times in arrived), "lines were lost"
        delay = max(times[turn] - sent[turn] for times in arrived for turn in turns)
        assert delay < stall + 1.5 * SLOWDOWN, f"the slowest line took {delay:.3f} s"
    print(f"[PASS] A viewer that never reads is dropped after {gone:.1f} s; the others got {len(turns)} lines each, "
          f"the slowest after {1000 * delay:.0f} ms")


def logins():
    # OBSERVER waits 30 seconds for an answer, too short for 20 passwords in a sanitizer build
    fans = [f"fan{i}" for i in range(20 if SLOWDOWN == 1 else 8)]
    rows = "".join(map(account, ("ann", "bob", "vic", *fans)))
    with workspace(rows) as root, game_server(root, WITH_SERVICES) as port:
        ob = service_port(port, "OBSERVER")
        ann, bob = sign_in(port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        watcher = Viewer(ob, "vic")
        matches_listed(watcher, 1)
        expect(watcher, "WATCH 1", 200)

        sent, arrived, done = {}, {}, threading.Event()

        def play():
            turn = 1
            try:
                while not done.is_set():
                    sent[turn + 1] = time.monotonic()
                    expect(bob if turn % 2 == 0 else ann, f"BATTLE_PASS {turn}", 200)
                    turn += 1
                    time.sleep(0.02)
            finally:                    # the viewer waits for the end of the match, also when a turn failed
                expect(ann, "BATTLE_SURRENDER", 200)

        threads = [threading.Thread(target=play), threading.Thread(target=follow, args=(watcher, arrived))]
        for thread in threads:
            thread.start()
        clients = [TestClient(name, ob) for name in fans]
        begin = time.monotonic()
        all_at_once(clients, "LOGIN {} pw", 200, timeout=2 * PASSWORD_LIMIT)
        end = time.monotonic()
        done.set()
        for thread in threads:
            thread.join()
        assert sorted(arrived) == sorted(sent), "lines were lost or took too long"
        during = [arrived[turn] - at for turn, at in sent.items() if begin <= at <= end]
        assert len(during) >= 10 and max(during) < 3.0 * SLOWDOWN, (len(during), max(during))
        assert len(who(clients[0])) == len(fans) + 1
    print(f"[PASS] {len(fans)} logins at once took {end - begin:.1f} s; meanwhile {len(during)} turns reached a "
          f"viewer, the slowest after {1000 * max(during):.0f} ms")


# --------------------------------------------------------------------------- the menu of ./client

def menu():
    names = ("ann", "ada", "bob", "ben")
    rows = "".join(account(n, missiles=1) for n in names) + account("vic")
    with workspace(rows) as root, game_server(root, WITH_SERVICES) as port:
        ob = service_port(port, "OBSERVER")
        ann, ada, bob, ben = sign_in(port, *names)
        cli = CliClient("--service", "OBSERVER", "127.0.0.1", ob)
        try:
            cli.send("vic", "wrong", "vic", "pw", "1", "4", "x")
            cli.wait_for("-> 401 ")
            cli.wait_for("Xin chao phi cong 'vic'")
            cli.wait_for("khong co tran nao")
            assert cli.wait_for("cua so")[-1].split() == ["vic", "1", "cua", "so"]
            cli.wait_for("Vui long nhap so tu 0 den 5")

            helper = Viewer(ob, "ann")
            red, blue = ("Red", [ann, ada]), ("Blue", [bob, ben])
            form_squads(red, blue)
            start_match(red, blue)
            matches_listed(helper, 1)
            cli.send("1", "2", "7", "2", "1")
            cli.wait_for("Tran #1: Red vs Blue (2v2) | Luot 1: ann, con ")
            cli.wait_for("-> 404 Tran #7")
            cli.wait_for("nhan Enter de dung")
            board = cli.wait_for("ben ")
            assert "Red          > ann          [####################] HP 1000 | giap 0" in board[-4], board
            expect(ann, "ATTACK bob CANNON30", 200)
            cli.wait_for("ann ban bob bang CANNON30: sat thuong 200 (khien chan 0, giap chan 0, HP -200)")
            assert "Blue         > bob          [################....] HP  800 | giap 0" in cli.wait_for("ben ")[-2]
            expect(bob, "DEFEND", 200)
            cli.wait_for("bob phong thu (khien 400)")
            assert cli.wait_for("ben ")[-2].endswith("HP  800 | giap 0 | khien 400")
            expect(ada, "ATTACK bob MISSILE", 200)
            cli.wait_for("ada ban bob bang MISSILE: sat thuong 950 (khien chan 400, giap chan 0, HP -550)")
            ada.vanish()
            cli.wait_for("ada mat ket noi")
            expect(ben, "BATTLE_PASS", 200)
            cli.wait_for("ben bo qua luot")
            expect(ann, "ATTACK bob MISSILE", 200)
            cli.wait_for("-> con HP 0, giap 0 | DA BI HA")
            expect(ann, "BATTLE_SURRENDER", 200)
            cli.wait_for("[KET QUA] Tran #1 (2v2): Blue thang Red (dau hang)")
            cli.wait_for("6 luot trong ")

            cli.send("", "3")
            cli.wait_for("-> 200 WATCH ALL 0")
            cli.send("", "5", "ann", "pw", "0")
            cli.wait_for("Phi cong: ann")
            assert cli.proc.wait(10) == 0
        finally:
            cli.close()
    print("[PASS] The menu: login, list, live view in words with both squads, logout, back")


if __name__ == "__main__":
    run_parts(__file__, {"matches": matches, "restart": restart, "accounts": accounts, "commands": commands,
                         "resync": resync, "crowd": crowd, "deaf": deaf, "logins": logins, "menu": menu},
              "ALL OBSERVER TESTS PASSED!")
