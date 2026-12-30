#!/usr/bin/env python3
"""The five services start with the game server, are announced by it and end with it, however it ends."""

import os
from pathlib import Path
import signal
import socket
import subprocess
import time

from harness import (ANSWER_LIMIT, SERVER_BIN, TestClient, account, expect, free_port, game_server, is_free, run_parts,
                     sign_in, start_server, stop, workspace)

NAMES = ["PORTAL", "OBSERVER", "VAULT", "BEACON", "ARCHIVE"]
UDP = {"BEACON", "ARCHIVE"}


def announced(port):
    fields = expect(TestClient("ask", port), "SERVICES", 200).split()[2:]
    return {name: int(value) for name, value in zip(fields[::2], fields[1::2])}


def is_open(name, port):
    """Is a service listening there? For UDP: the port cannot be bound any more."""
    if name in UDP:
        return not is_free(port, socket.SOCK_DGRAM)
    try:
        socket.create_connection(("127.0.0.1", port), timeout=1).close()
        return True
    except OSError:
        return False


def until(condition, what, timeout=ANSWER_LIMIT):
    deadline = time.monotonic() + timeout
    while not condition():
        assert time.monotonic() < deadline, what
        time.sleep(0.05)


def announcement():
    with workspace(account("ann") + account("bob")) as root:
        with game_server(root, ("--services", "random")) as port:
            found = announced(port)
            assert list(found) == [*NAMES, "PLAYERS", "MATCHES"], found
            assert all(is_open(name, found[name]) for name in NAMES), found
            assert (found["PLAYERS"], found["MATCHES"]) == (0, 0)
            pilots = sign_in(port, "ann", "bob")
            assert announced(port)["PLAYERS"] == len(pilots)
        with game_server(root, ("--services", "off")) as port:
            assert list(announced(port)) == ["PLAYERS", "MATCHES"]


def fixed_ports():
    """Game port + 1 to + 5; a service whose port is taken moves to another one and the rest is not disturbed."""
    with workspace() as root:
        port = free_port()
        with socket.socket() as other:
            other.bind(("0.0.0.0", port + 2))
            other.listen()
            server = launch(root, port)
            try:
                found = announced(port)
            finally:
                stop(server)
        moved = [name for offset, name in enumerate(NAMES, 1) if found[name] != port + offset]
        assert moved == ["OBSERVER"] and found["OBSERVER"], (port, found)


def launch(root, port):
    with (root / "log").open("ab") as log:
        server = subprocess.Popen([str(SERVER_BIN), str(port)], cwd=root, stdout=log, stderr=log)
    until(lambda: is_open("GAME", port), f"no server at port {port}", timeout=30)
    return server


def usage():
    """A wrong command line is explained and never starts a half-configured server."""
    for wrong in (["--service"], ["--service", "NOTHING", "5000"], ["--service", "VAULT", "0"],
                  ["--service", "VAULT", "5000", "--engine", "magic"], ["5000", "--services", "maybe"],
                  ["5000", "--turn-seconds", "4"], ["5000", "--x"]):
        done = subprocess.run([str(SERVER_BIN), *wrong], capture_output=True, timeout=10)
        assert done.returncode == 1 and b"Cu phap" in done.stderr, (wrong, done)


def children(pid):
    listed = subprocess.run(["ps", "-o", "pid=", "--ppid", str(pid)], capture_output=True, text=True).stdout
    return [int(value) for value in listed.split()]


def the_end():
    """Every way to end the server ends its services at once: the same ports work for the next start."""
    if os.name == "nt":
        print("services are threads of the server on Windows: nothing can be left behind")
        return
    with workspace(account("ann")) as root:
        for ending in (signal.SIGTERM, signal.SIGINT, signal.SIGKILL):
            port = free_port()
            server = launch(root, port)
            try:
                found = announced(port)
                assert [found[name] for name in NAMES] == [port + offset for offset in range(1, 6)], (port, found)
                family = children(server.pid)
                assert len(family) == len(NAMES), family
                visitors = [TestClient("player", port)] + [
                    socket.create_connection(("127.0.0.1", found[name])) for name in NAMES if name not in UDP]
                server.send_signal(ending)
                server.wait(timeout=5)
                until(lambda: not any(Path(f"/proc/{pid}").exists() for pid in family), f"left after {ending!r}: {family}")
                again = launch(root, port)
                try:
                    assert announced(port) == {**found, "PLAYERS": 0}, f"a port is still taken after {ending!r}"
                finally:
                    stop(again)
                for visitor in visitors:
                    visitor.close()
            finally:
                stop(server)

        # A service that hangs does not hold up the end of the server
        server, _ = start_server(root, ("--services", "random"))
        try:
            family = children(server.pid)
            os.kill(family[0], signal.SIGSTOP)
            server.terminate()
            server.wait(timeout=5)
            until(lambda: not any(Path(f"/proc/{pid}").exists() for pid in family), f"left behind: {family}")
        finally:
            stop(server)

        # A service that dies alone is not announced any longer, the game goes on
        server, port = start_server(root, ("--services", "random"))
        try:
            found = announced(port)
            victim = next(pid for pid in children(server.pid) if service_of(pid, found) == "VAULT")
            os.kill(victim, signal.SIGKILL)
            until(lambda: "VAULT" not in announced(port), "dead service still announced")
            assert set(found) - set(announced(port)) == {"VAULT"}
        finally:
            stop(server)


def sockets_of(pid):
    links = (os.readlink(entry) for entry in Path(f"/proc/{pid}/fd").iterdir())
    return {link[8:-1] for link in links if link.startswith("socket:[")}


def owner_of(port, table):
    """Inode of the listening socket with this port."""
    for line in Path(f"/proc/net/{table}").read_text().splitlines()[1:]:
        fields = line.split()
        if fields[1].endswith(f":{port:04X}") and (table == "udp" or fields[3] == "0A"):
            return fields[9]
    return None


def service_of(pid, found):
    held = sockets_of(pid)
    names = [name for name in NAMES if owner_of(found[name], "udp" if name in UDP else "tcp") in held]
    assert len(names) == 1, f"process {pid} holds the sockets of {names}"
    return names[0]


if __name__ == "__main__":
    run_parts(__file__, {"announcement": announcement, "fixed_ports": fixed_ports, "usage": usage, "the_end": the_end},
              "Service start and stop checks passed.")
