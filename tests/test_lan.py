#!/usr/bin/env python3
"""
Several computers in one local network (#15) - SIMULATED ON ONE MACHINE.

Every computer is a Linux network namespace with its own network card, address and routes; a virtual switch joins
their cables. Programs, TCP/IP, timers and lost packets are real, so a cable that is pulled here behaves like one that
is pulled from a wall socket. What this cannot replace is a test with real Wi-Fi, firewalls and Windows machines.

Needs Linux, iproute2 and unprivileged user namespaces; otherwise the suite is skipped (exit code 77).
"""

from contextlib import contextmanager
import ctypes
import itertools
import os
import re
import socket
import subprocess
import sys
import time

from harness import (CLIENT_BIN, FAST_CLIENT_BIN, FAST_SERVER_BIN, ROOT, SERVER_BIN, CliClient, account, game_server,
                     run_parts, service_port, ship, timers, workspace)

SERVER = "10.9.0.1"
REAL, FAST = ({name: value / 1000 for name, value in timers(fast).items()} for fast in (False, True))
PRIVATE_NETWORK = ("unshare", "--user", "--map-root-user", "--net", "--mount")
CLONE_NEWNET = 0x40000000


def sh(*commands):
    for command in commands:
        subprocess.run(command.split(), check=True)


# --------------------------------------------------------------------------- computers and cables

def network(*computers):
    """A switch and one computer after the other: 10.9.0.1, 10.9.0.2, ... The first one is the server."""
    sh("mount -t tmpfs tmpfs /run", "ip netns add switch", "ip -n switch link add lan type bridge",
       "ip -n switch link set lan up")
    for number, name in enumerate(computers, 1):
        sh(f"ip netns add {name}", f"ip -n switch link add {name} type veth peer name eth0 netns {name}",
           f"ip -n switch link set {name} master lan up", f"ip -n {name} link set lo up", f"ip -n {name} link set eth0 up",
           f"ip -n {name} addr add 10.9.0.{number}/24 broadcast + dev eth0")


def cable(computer, plugged):
    sh(f"ip -n switch link set {computer} {'up' if plugged else 'down'}")


@contextmanager
def at(computer):
    """Programs started and connections opened in the body belong to this computer."""
    libc = ctypes.CDLL(None, use_errno=True)

    def enter(handle):
        if libc.setns(handle.fileno(), CLONE_NEWNET):
            raise OSError(ctypes.get_errno(), "setns")

    with open("/proc/thread-self/ns/net") as before, open(f"/run/netns/{computer}") as there:
        enter(there)
        try:
            yield
        finally:
            enter(before)


# --------------------------------------------------------------------------- a match

@contextmanager
def lan(*names, registered=True, server=SERVER_BIN, client=CLIENT_BIN):
    """The server at one computer and a pilot with the CLI at each other one (pc1, pc2, ...): (folder, {name: cli}).

    In the end everybody must be able to leave with a clean goodbye.
    """
    computers = {name: f"pc{number}" for number, name in enumerate(names, 1)}
    network("srv", *computers.values())
    with workspace("".join(map(account, names)) if registered else "") as root, at("srv"), \
            game_server(root, binary=server) as port:
        crew = {}
        try:
            for name, computer in computers.items():
                with at(computer):
                    crew[name] = CliClient(SERVER, port, binary=client)
                crew[name].name = name
            yield root, crew
            for cli in crew.values():
                cli.send("0")
                cli.wait_for("221 ")
                assert cli.proc.wait(timeout=5) == 0
        except BaseException:
            print((root / "server.log").read_text(errors="replace")[-3000:])
            raise
        finally:
            for cli in crew.values():
                cli.close()


def begin(red, blue, password="pw"):
    """Everybody signs in, two squads form and start a match in which the leader of `red` moves first."""
    for cli in (*red, *blue):
        cli.send("2", cli.name, password)
    for cli in (*red, *blue):
        cli.wait_for("Dang nhap thanh cong")
    for squad, (leader, *mates) in (("Red", red), ("Blue", blue)):
        leader.send("5", squad)
        leader.wait_for(f"201 Tao doi '{squad}'")
        for mate in mates:
            leader.send("8", mate.name)
            mate.wait_for(f"TEAM_ACCEPT_INVITE {squad}")
            mate.send("9", squad)
            mate.wait_for(f"gia nhap doi '{squad}'")
        for cli in (leader, *mates):
            cli.send("25")
            cli.wait_for("200 Ban da san sang.")
    red[0].send("17", "Blue")
    blue[0].wait_for("CHALLENGE_ACCEPT Red")
    blue[0].send("18", "Red")
    for cli in (*red, *blue):
        cli.wait_for("'Blue' bat dau")


@contextmanager
def duel(**binaries):
    """ann at pc1 against bob at pc2; it is her turn."""
    with lan("ann", "bob", **binaries) as (root, crew):
        begin([crew["ann"]], [crew["bob"]])
        yield root, crew["ann"], crew["bob"]


def fire(cli, code="C1"):
    """Quick fire (C: cannon, 200 points). False: refused, because it is not this pilot's turn."""
    cli.send("30", code)
    line = cli.wait_for("(vi du L1): ")[-1]
    if "-> " not in line:                       # a notification came between the question and the answer
        line = cli.wait_for("-> ")[-1]
    return "-> 200 ATTACK" in line


def strike(shooter, watcher, code="C1"):
    """One hit as soon as the program of the shooter has heard of her turn; the other computer reports it."""
    deadline = time.monotonic() + 5
    while not fire(shooter, code):
        assert time.monotonic() < deadline, shooter.transcript[-10:]
        time.sleep(0.05)
    watcher.wait_for("bang CANNON30: Dam 200")


def same_state(*clis):
    """Every computer must show the same ships and the same turn: {pilot: hull, ..., "turn": pilot}."""
    seen = []
    for cli in clis:
        cli.send("20")
        cli.wait_for("200 BATTLE_STATUS")
        seen.append([line.strip() for line in cli.wait_for("TURN ")])
    assert all(state == seen[0] for state in seen), seen
    text = " ".join(seen[0])
    return {**{name: int(hp) for name, hp in re.findall(r"(\w+)\[HP (\d+)/", text)}, "turn": text.split()[-1]}


def go_on(ann, bob):
    """The match continues with whoever has the turn, and ends for both computers."""
    while not fire(ann) and not fire(bob):
        time.sleep(0.1)
    bob.send("22", "yes")
    for cli in (ann, bob):
        cli.wait_for("[KET QUA] Tran #1 (1v1): Red thang Blue (dau hang)")


# --------------------------------------------------------------------------- the cases

def full_match():
    """Five computers: four new pilots register, form two squads and fight to the end. Everything is typed."""
    red, blue = ("ann", "ada"), ("bob", "ben")
    with lan(*red, *blue, registered=False) as (root, crew):
        for name, cli in crew.items():
            cli.send("1", name, "secret")
        for cli in crew.values():
            cli.wait_for("201 Dang ky tai khoan")
        begin([crew[name] for name in red], [crew[name] for name in blue], "secret")
        hull = dict.fromkeys(crew, 1000)
        for turn in itertools.count(1):
            line = crew["ada"].wait_for(f"[LUOT {turn}]")[-1]
            shooter = "ada" if "DEN LUOT BAN" in line else line.split("] ")[1].split()[0]
            if turn == 14:                      # by now one ship of each squad is down
                assert same_state(*crew.values()) == {**hull, "turn": shooter}
                assert sorted(hull.values()) == [0, 0, 600, 800], hull
            rivals = blue if shooter in red else red
            target = next(name for name in rivals if hull[name])
            strike(crew[shooter], crew[target], f"C{rivals.index(target) + 1}")
            hull[target] -= 200
            if not any(hull[name] for name in rivals):
                break
        results = []
        for cli in crew.values():
            cli.wait_for("[KET QUA] Tran #1 (2v2): Red thang Blue (ha het tau)")
            results.append(cli.wait_for(" ben "))
        assert all(result == results[0] for result in results), results
        assert [ship(root, name)["coins"] for name in crew] == [1000, 1000, 0, 0]
        log = (root / "server.log").read_text()
        assert all(f"Ket noi moi tu 10.9.0.{number}:" in log for number in range(2, 6)), log
        print(f"[PASS] 2v2 from five computers: {turn} shots, the same result on every screen, each winner is paid once")


def wait_until_back(ann, bob):
    """The program of ann gets its seat back without any input; real timers."""
    ann.wait_for("Da noi lai va khoi phuc phien cua ann", timeout=REAL["RECOVERY_MS"])
    ann.wait_for("Vu khi cua ban")              # the end of the state that she is shown without asking
    bob.wait_for("Phi cong 'ann' (Doi 'Red') da ket noi lai", timeout=5)


def own_turn():
    """Real timers: the cable of pc1 is out for some seconds, beginning in ann's own turn."""
    with duel() as (_, ann, bob):
        strike(ann, bob)
        strike(bob, ann)
        ann.wait_for("[LUOT 3] DEN LUOT BAN")
        cable("pc1", plugged=False)
        started = time.monotonic()
        bob.wait_for("Phi cong 'ann' (Doi 'Red') da roi mang", timeout=REAL["HEARTBEAT_MS"] + 3)
        noticed = time.monotonic() - started
        # Her turn lasts no longer than any other turn, then the opponent plays on
        bob.wait_for("[LUOT 4] DEN LUOT BAN", timeout=REAL["BATTLE_TURN_MS"])
        waited = time.monotonic() - started
        assert waited < REAL["BATTLE_TURN_MS"] + 2, waited
        assert fire(bob)
        ann.wait_for("Mat ket noi voi server", timeout=5)
        cable("pc1", plugged=True)
        wait_until_back(ann, bob)
        away = time.monotonic() - started
        state = same_state(ann, bob)
        assert state == {"ann": 600, "bob": 800, "turn": "ann"}, state
        strike(ann, bob)
        go_on(ann, bob)
        print(f"[PASS] Cable out in the own turn: noticed after {noticed:.1f} s, the opponent had the turn after "
              f"{waited:.1f} s, the pilot was back after {away:.1f} s with the state of the server")


def rival_turn():
    """Real timers: the cable of pc1 is pulled while bob has the turn."""
    with duel() as (_, ann, bob):
        strike(ann, bob)
        bob.wait_for("[LUOT 2] DEN LUOT BAN")
        ann.wait_for("[LUOT 2] bob")
        cable("pc1", plugged=False)
        started = time.monotonic()
        assert fire(bob)
        waited = time.monotonic() - started
        assert waited < 2, waited
        ann.wait_for("Mat ket noi voi server", timeout=REAL["HEARTBEAT_MS"] + 5)
        assert not any("bang CANNON30: Dam 200" in line for line in ann.transcript), "the cable was not cut"
        cable("pc1", plugged=True)
        wait_until_back(ann, bob)
        away = time.monotonic() - started
        state = same_state(ann, bob)
        assert state["ann"] == state["bob"] == 800, state
        go_on(ann, bob)
        print(f"[PASS] Cable out in the opponent's turn: he fired after {waited:.1f} s, the pilot was back after "
              f"{away:.1f} s and saw the hit that she had missed")


def moved():
    """Real timers: pc1 gets another address in the middle of a match (new Wi-Fi, DHCP, VPN)."""
    with duel() as (root, ann, bob):
        strike(ann, bob)
        strike(bob, ann)
        sh("ip -n pc1 addr del 10.9.0.2/24 dev eth0", "ip -n pc1 addr add 10.9.0.77/24 broadcast + dev eth0")
        wait_until_back(ann, bob)
        state = same_state(ann, bob)
        assert state["ann"] == state["bob"] == 800, state
        assert "Ket noi moi tu 10.9.0.77:" in (root / "server.log").read_text()
        go_on(ann, bob)
        print("[PASS] The session follows a computer whose address changed")


def gone():
    """The cable stays out: forfeit after HEARTBEAT_MS + RECOVERY_MS (40 s; 4 s in this build)."""
    with duel(server=FAST_SERVER_BIN, client=FAST_CLIENT_BIN) as (root, ann, bob):
        hits = 0
        while hits < 2:                         # a turn lasts only one second here: bob's run out
            hits += fire(ann)
            time.sleep(0.05)
        cable("pc2", plugged=False)
        started = time.monotonic()
        ann.wait_for("[KET QUA] Tran #1 (1v1): Red thang Blue (bo cuoc)")
        waited = time.monotonic() - started
        limit = FAST["HEARTBEAT_MS"] + FAST["RECOVERY_MS"]
        assert 0.6 * limit < waited < limit + 2, waited
        assert (ship(root, "ann")["coins"], ship(root, "bob")["coins"]) == (200 * hits, 0)
        assert ship(root, "bob")["hp"] == 1000 - 200 * hits
        cable("pc2", plugged=True)
        bob.wait_for("Server khong con giu cho cua bob")
        bob.send("2", "bob", "pw")
        bob.wait_for("Red thang Blue (bo cuoc)")
        print(f"[PASS] Cable out for good: forfeit after {waited:.1f} s, the winner gets {200 * hits} coins for "
              f"{hits} hits, the loser learns it after the next login")


# --------------------------------------------------------------------------- services

def is_stub(name):
    return "Chuc nang nay chua co" in (ROOT / f"src/client/{name}_menu.c").read_text()


def discovery():
    """./client --find: a broadcast instead of an address."""
    if is_stub("beacon"):
        print("[SKIP] beacon_find() is not written yet")
        return
    network("srv", "pc1", "pc2")

    def find(port, text=""):
        with at("pc1"):
            done = subprocess.run([str(CLIENT_BIN), "--find", str(port)], input=text, capture_output=True, text=True,
                                  timeout=30)
        return done.returncode, done.stdout + done.stderr

    code, output = find(5504)
    assert code == 1 and "Khong co server nao duoc chon" in output, output
    with workspace() as root, at("srv"), game_server(root, options=("--services", "random")) as port:
        code, output = find(service_port(port, "BEACON"))
        assert code == 0 and f"Dang ket noi toi Server {SERVER}:{port}" in output and "221 " in output, output
    print("[PASS] --find reaches the server without knowing its address, and says so when there is none")


def services():
    """Two services used from two computers at the same time."""
    if is_stub("portal") or is_stub("vault"):
        print("[SKIP] PORTAL and VAULT are not written yet")
        return
    network("srv", "pc1", "pc2")
    with workspace(account("ann")) as root, at("srv"), game_server(root, options=("--services", "random")) as port:
        portal, vault = (service_port(port, name) for name in ("PORTAL", "VAULT"))

        def visit(computer, number):
            with at(computer):
                sock = socket.create_connection((SERVER, number), timeout=10)
            return sock, sock.makefile("rwb", buffering=0)

        windows = [visit(computer, portal) for computer in ("pc1", "pc2")]
        for count, (_, file) in enumerate(windows, 1):
            assert file.readline().startswith(b"220 ")
            file.write(b"LOGIN ann pw\n")
            assert file.readline().startswith(b"200 ")
            file.write(b"WHOAMI\n")
            assert file.readline().split() == [b"200", b"WHOAMI", b"ann", str(count).encode()]
        for computer, key, plain, secret in (("pc1", b"3", b"attack at dawn", b"dwwdfn dw gdzq"),
                                             ("pc2", b"-1", b"Blue 7", b"Aktd 7")):
            _, file = visit(computer, vault)
            for opcode, payload in ((0, key), (2, plain), (2, b"")):
                file.write(bytes([opcode]) + len(payload).to_bytes(2, "big") + payload)
            head = file.read(3)
            assert head == b"\x02" + len(secret).to_bytes(2, "big"), head
            assert file.read(len(secret)) == secret and file.read(3) == b"\x02\x00\x00"
    print("[PASS] One account in PORTAL windows on two computers; VAULT encrypts for both")


# --------------------------------------------------------------------------- start

def why_not():
    """The reason why this machine cannot play several computers, or None."""
    if sys.platform != "linux":
        return "network namespaces exist only on Linux"
    try:
        probe = subprocess.run([*PRIVATE_NETWORK, "sh", "-ec", "mount -t tmpfs tmpfs /run; ip netns add probe; "
                                "ip link add probe type bridge"], capture_output=True, text=True)
    except FileNotFoundError:
        return "the program unshare (util-linux) is missing"
    return f"no private network namespaces here: {probe.stderr.strip()}" if probe.returncode else None


if __name__ == "__main__":
    if len(sys.argv) > 1 and "LAN_INSIDE" not in os.environ:
        os.environ["LAN_INSIDE"] = "1"          # each part gets its own network, so all of them may use 10.9.0.x
        os.execvp(PRIVATE_NETWORK[0], [*PRIVATE_NETWORK, sys.executable, "-X", "utf8", *sys.argv])
    if len(sys.argv) == 1 and (reason := why_not()):
        print(reason)
        sys.exit(77)
    run_parts(__file__, {part.__name__: part for part in (full_match, own_turn, rival_turn, moved, gone, discovery,
                                                          services)}, "ALL LAN TESTS PASSED!")
