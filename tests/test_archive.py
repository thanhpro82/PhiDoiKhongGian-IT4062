#!/usr/bin/env python3
"""
ARCHIVE service: reliable file transfer over UDP (HW5.2).

The protocol is spoken here by two implementations: the C client, through a proxy that loses, repeats, delays and damages
packets, and a small one in Python (archive_tools.py) that can also break every rule on purpose.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import ctypes
import os
import random
import re
import socket
import struct
import subprocess
import tempfile
import threading
import time
import zlib

from archive_tools import (ACK, BLOCK, COOKIE, DATA, END, LIMIT, OPEN, RESET, RESULT, WINDOWS, Download, FakeGame, Peer,
                           Proxy, archive, blocks_of, build_tools, lone_menu, pack, pilot_menu, put_file, unfinished,
                           unpack, until)
from harness import (EXE, FAST_SERVER_BIN, ROOT, SERVER_BIN, SLOWDOWN, account, expect, form_squads, free_port,
                     game_server, run_parts, service_port, sign_in, start_match, start_service, stop, timers, workspace)

TRANSFER_LIMIT = 60.0 * SLOWDOWN
MAX_FILE = 5 * 1024 * 1024
MAX_FILES = 20
GAME = ("--services", "random", "--first-turn", "challenger")

# === THE PARTS OF THE SUITE ===

def test_engine():
    """The sender and the receiver alone, in virtual time over simulated networks."""
    simulation = Path(os.environ["ARCHIVE_TOOLS"]) / f"stp_simulation{EXE}"
    result = subprocess.run([simulation, "500"], stdout=subprocess.PIPE, text=True, timeout=TRANSFER_LIMIT)
    print(result.stdout.rstrip())
    assert result.returncode == 0, "see above"


def test_rules():
    """Every rule of the protocol, packet by packet."""
    with workspace() as root:
        game = FakeGame()
        report = b"turn 1: LASER 150\n" * 120      # 2160 bytes, two blocks
        put_file(root, "battles", "7.log", report)
        put_file(root, "shared", "upload-0123456789abcdef", b"left behind by a crash")
        with archive(root, game) as (port, _):
            peer = Peer(port)
            request = b"GET battles/7.log"

            # The address of a first packet may be forged: the answer is only a header, and nothing is remembered
            for session in range(200):
                peer.send(OPEN, payload=request, session=session)
                p = peer.receive()
                assert (p.kind, p.session, p.payload) == (COOKIE, session, b""), p
            peer.silence()
            assert not unfinished(root), "files of an earlier run must go away at the start"

            # A cookie is worth nothing for another session or from another address
            assert peer.get(request.decode()) == report
            thief = Peer(port)
            for sender, session in ((peer, peer.session + 1), (thief, peer.session)):
                sender.send(OPEN, ack=peer.cookie, payload=request, session=session)
                p = sender.receive()
                assert p.kind == COOKIE and p.seq != peer.cookie and not p.payload, p
            print("OK  an unverified address gets 22 bytes and costs no memory; a cookie cannot be stolen")

            # Sessions that do not exist
            for kind in (DATA, END, ACK):
                peer.send(kind, session=99)
                assert peer.receive() == (RESET, 99, 0, 0, b"")
            for kind in (COOKIE, RESULT, RESET, 0, 8, 255):
                peer.send(kind, session=99)
            good = pack(ACK, 99, 0, 1, bytes(8))
            for broken in (b"", b"S", good[:21], good[:-1], good + b"x", pack(DATA, 99, 0, 1, bytes(BLOCK + 1)), bytes(3000),
                           *(good[:i] + bytes([good[i] ^ 1]) + good[i + 1:] for i in range(len(good)))):
                peer.sock.send(broken)
            peer.silence()
            print("OK  unknown sessions get RESET; damaged, cut and overlong packets get no answer")

            # Download: the service repeats what is not confirmed, and forgets nothing until the last confirmation
            peer.open(request.decode())
            download = Download()
            content = None
            while content is None:
                content = download.take(peer.receive())
            assert content == report
            assert peer.receive().kind in (DATA, END), "nothing was confirmed yet"
            peer.send(**download.confirmation())
            peer.settle()
            peer.reopen()                               # a late copy of the first packet
            peer.send(**download.confirmation())
            peer.silence()
            print("OK  a lost last ACK is asked for again; a late copy of OPEN does not start a second download")

            # Upload: wrong sizes and numbers are ignored, the answer is repeated, the file is saved once
            content = random.Random(1).randbytes(2 * BLOCK + 5)
            blocks, size = blocks_of(content), len(content)
            peer.open(f"PUT Plan.TXT {size} {game.ticket('ann')}")
            assert peer.receive() == (ACK, peer.session, 0, 0, bytes(8))
            assert len(unfinished(root)) == 1
            for kind, seq, ack, payload in ((DATA, 0, size + 1, blocks[0][1]), (DATA, 0, size, blocks[0][1][:-1]),
                                            (DATA, 2, size, blocks[0][1]), (DATA, 3, size, blocks[3][1]),
                                            (END, 2, size, blocks[2][1]), (END, 3, size, b"123"), (END, 3, size, b""),
                                            (DATA, 4, size, b"x"), (DATA, 2 ** 32 - 1, size, b"x"), (ACK, 0, 1, bytes(8))):
                peer.send(kind, seq, ack, payload)
            peer.silence()
            for i, base, later in ((3, 0, 0b100), (1, 0, 0b101), (1, 0, 0b101), (0, 2, 0b1)):
                peer.send(blocks[i][0], i, size, blocks[i][1])
                assert peer.receive() == (ACK, peer.session, 0, base, struct.pack(">Q", later))
            peer.reopen()
            assert peer.receive().ack == 2, "a repeated OPEN gets the current state"
            peer.send(DATA, 2, size, blocks[2][1])
            answer = peer.receive()
            assert answer == (RESULT, peer.session, 0, 0, b"201 Da luu shared/ann/plan.txt (2405 byte)."), answer
            saved = root / "data/shared/u_ann/plan.txt"
            assert saved.read_bytes() == content and not unfinished(root)
            saved.unlink()
            for i in range(3):
                peer.send(END, 3, size, blocks[3][1])
                assert peer.receive() == answer
                peer.reopen()
                assert peer.receive() == answer
            peer.silence()
            assert not saved.exists() and not unfinished(root)
            print("OK  a lost last answer is repeated; repeated OPEN and END never save a file twice")

            # A file that changed on the way is not kept
            peer.open(f"PUT plan.txt 5 {game.ticket('ann')}")
            peer.receive(ACK)
            peer.send(DATA, 0, 5, b"hello")
            peer.receive(ACK)
            peer.send(END, 1, 5, struct.pack(">I", zlib.crc32(b"jello")))
            assert peer.receive().payload.startswith(b"400 CRC32")
            assert not saved.exists() and not unfinished(root)

            # Cancelled: the temporary file goes away at once, and a late OPEN does not bring a session back
            peer.open(f"PUT plan.txt {size} {game.ticket('ann')}")
            peer.receive(ACK)
            assert len(unfinished(root)) == 1
            peer.send(RESET)
            peer.silence()
            assert not unfinished(root)
            peer.open(request.decode())
            peer.receive(DATA)
            peer.send(RESET)
            peer.settle()
            peer.reopen()
            peer.silence()
            print("OK  a changed file is refused (CRC32 of the whole file); cancelling cleans up at once")

            # Two sessions from one address and port, mixed
            put_file(root, "shared/u_ann", "a.bin", big := random.Random(2).randbytes(200000))
            running = {}
            for name in ("shared/ann/a.bin", "battles/7.log", "shared/ann/a.bin"):
                peer.open("GET " + name)
                running[peer.session] = Download()
            finished = {}
            while len(finished) < 3:
                p = peer.receive()
                content = running[p.session].take(p)
                peer.send(session=p.session, **running[p.session].confirmation())
                if content is not None:
                    finished[p.session] = content
            assert [finished[session] for session in running] == [big, report, big]
            print("OK  three downloads through one port do not disturb each other")


def lossy(loss):
    """The C client on both ends of the menu, the service, and a network that behaves badly in between."""
    def part():
        with workspace() as root, tempfile.TemporaryDirectory() as folder:
            game = FakeGame()
            put_file(root, "shared/u_eve", "hello.txt", b"hello")
            with archive(root, game) as (port, _):
                proxy = Proxy(port, loss)

                def pilot(name, sizes):
                    content, report = random.Random(name), []
                    with pilot_menu(game.port, proxy.port, name) as cli:
                        cli.send("2")
                        cli.wait_for("shared/eve/hello.txt")
                        for size in sizes:
                            original = Path(folder) / f"{name}{size}.bin"
                            copy = original.with_suffix(".copy")
                            original.write_bytes(content.randbytes(size))
                            start = time.monotonic()
                            cli.send("4", original, "")
                            seen = cli.wait_for(f"201 Da luu shared/{name}/{original.name} ({size} byte)", TRANSFER_LIMIT)
                            saved = root / f"data/shared/u_{name}/{original.name}"
                            assert saved.read_bytes() == original.read_bytes(), f"upload of {size} bytes"
                            middle = time.monotonic()
                            cli.send("3", f"shared/{name}/{original.name}", copy)
                            seen += cli.wait_for("-> Da luu", TRANSFER_LIMIT)
                            assert copy.read_bytes() == original.read_bytes(), f"download of {size} bytes"
                            report.append(f"{size} bytes: up {middle - start:.2f} s, down {time.monotonic() - middle:.2f} s"
                                          + "".join(line.replace("   (da gui lai", ", up sent again:").rstrip(")")
                                                    for line in seen if "da gui lai" in line))
                    return report

                with ThreadPoolExecutor() as pool:
                    jobs = [pool.submit(pilot, "ann", (0, 1, BLOCK - 1, BLOCK, BLOCK + 1, 1 << 20)),
                            pool.submit(pilot, "bob", (MAX_FILE,))]
                    lines = [line for job in jobs for line in job.result()]
                assert not unfinished(root)
                print(f"{loss:.0%} lost, {loss / 4:.1%} repeated, {loss / 10:.1%} damaged, {loss / 2:.1%} late; every copy "
                      "is identical:", *lines, sep="\n    ")
    return part


ATTACKS = ["../accounts.txt", "..\\accounts.txt", ".", "..", "...", ".hidden", "name.", "a/b", "a\\b", "/etc/passwd",
           "C:plan", "C:\\plan", "con", "NUL", "aux.txt", "COM1", "lpt9.log", "Prn.tar.gz", "a:stream", "a*", "a?", "a\0b",
           "plan.txt\0", "a%2e", "a~1", "\xe9", "\x1b[2J", "x" * 65]
WRONG_PATHS = ["battles/../accounts.txt", "battles/1.log.tmp", "battles/1", "battles/.log", "battles/-1.log", "battles/1.LOG",
               "battles/1234567890.log", "battles//1.log", "battles/", "battles", "data/accounts.txt", "accounts.txt", "/",
               "shared", "shared/", "shared/ann", "shared/ann/", "shared//plan.txt", "shared/../accounts.txt",
               "shared/ann/../../accounts.txt", "shared/upload-1", "shared/" + "a" * 32 + "/plan.txt", "shared/a%6en/plan.txt",
               "\\\\host\\share\\x", "C:/Windows/win.ini", "./battles/1.log", "Shared/ann/plan.txt"]


def test_names():
    """Nothing that arrives from the network reaches a file outside the two folders."""
    with workspace(account("secret")) as root:
        game = FakeGame()
        for report in ("1", "9", "10", "100"):
            put_file(root, "battles", report + ".log", b"report " + report.encode())
        put_file(root, "battles", "1.log.tmp", b"half a report")
        put_file(root, "battles", "notes.txt", b"private")
        put_file(root, "shared/u_ann", "plan.txt", b"plan of ann")
        put_file(root, "shared/u_ann", "UPPER.txt", b"not saved by the service")
        if not WINDOWS:
            put_file(root, "shared/u_Ann", "x.txt", b"not a folder of the service")
        put_file(root, "shared", "loose.txt", b"loose")
        outside = put_file(root, "outside", "plan.txt", b"private")
        (root / "data/shared/u_dir/folder.txt").mkdir(parents=True)
        links = []
        try:
            if WINDOWS:
                import _winapi
                _winapi.CreateJunction(str(outside.parent), str(root / "data/shared/u_eve"))
            else:
                (root / "data/shared/u_eve").symlink_to(outside.parent)
            links.append("eve/plan.txt")
            (root / "data/shared/u_ann/link.txt").symlink_to(root / "data/accounts.txt")
            links.append("ann/link.txt")
        except OSError as error:
            print("not tested here, symbolic links to files:", error)

        def tree():     # without the lock of the running service: Windows lets nobody read it
            return {str(p.relative_to(root)): p.read_bytes() for p in root.rglob("*") if p.is_file() and p.name != ".lock"}

        with archive(root, game) as (port, _):
            peer = Peer(port)
            before = tree()
            for name in WRONG_PATHS + ["shared/ann/" + attack for attack in ATTACKS]:
                assert peer.get("GET " + name).startswith("400 "), name
            for name in ["battles/2.log", "shared/bob/plan.txt", "shared/u_ann/plan.txt", "shared/ann/other.txt",
                         "shared/dir/folder.txt", *("shared/" + link for link in links)]:
                assert peer.get("GET " + name).startswith("404 "), name
            for name in ATTACKS:
                assert peer.put(name, b"", game.ticket("ann")).startswith("400 "), name
            for text in ("", "\0", "GET", "GET ", "LIST x", "list", "DELETE battles/1.log", "GET a b", "PUT a 1",
                         "PUT a 1 " + game.ticket("ann") + " x", "x" * BLOCK):
                assert peer.get(text).startswith("400 "), text
            assert tree() == before
            print(f"OK  {len(WRONG_PATHS)} wrong paths and {len(ATTACKS)} wrong names refused for GET and PUT, no file touched")

            listing = peer.get("LIST").decode()
            assert re.sub(r" \d{10}\n", ", ", listing) == ("battles/100.log 10, battles/10.log 9, battles/9.log 8, "
                                                          "battles/1.log 8, shared/ann/plan.txt 11, "), listing
            assert peer.put("folder.txt", b"x", game.ticket("dir")).startswith("500 "), "the name belongs to a folder"
            if "eve/plan.txt" in links:
                assert peer.put("plan.txt", b"x", game.ticket("eve")).startswith("500 ")
            assert not unfinished(root)
            if "ann/link.txt" in links:
                assert peer.put("link.txt", b"new", game.ticket("ann")).startswith("201 ")     # replaces the link, not its target
            assert outside.read_bytes() == b"private" and tree()[str(Path("data/accounts.txt"))].startswith(b"secret ")
            print(f"OK  links are neither listed, followed nor written through ({', '.join(links)})")

            # Windows does not distinguish case and knows devices: the folders have to be the same on both systems
            known = set(os.listdir(root / "data/shared"))
            folders = {"Ann": "u_%41nn", "con": "u_con", "a.b": "u_a%2eb", "x" * 31: "u_" + "x" * 31}
            for pilot, folder in folders.items():
                content = pilot.encode()
                assert peer.put("Plan.TXT", content, game.ticket(pilot)) == f"201 Da luu shared/{pilot}/plan.txt ({len(pilot)} byte)."
                assert (root / "data/shared" / folder / "plan.txt").read_bytes() == content
                assert peer.get(f"GET shared/{pilot}/PLAN.txt") == content
                assert f"shared/{pilot}/plan.txt {len(pilot)} " in peer.get("LIST").decode()
            assert peer.get("GET shared/ann/plan.txt") == b"plan of ann"
            for pilot in ("..", "../x", "a/b", "a\\b", "%41nn", "C:", "x\x1b", "\xe9"):
                assert peer.put("plan.txt", b"x", game.ticket(pilot)).startswith("401 "), pilot
            assert set(os.listdir(root / "data/shared")) - known == set(folders.values())
            print("OK  'Ann' and 'ann' are two pilots, 'Plan.TXT' and 'plan.txt' one file")


def test_limits():
    """Places, sizes, quota, disk, and replacing a file that somebody is reading."""
    with workspace() as root, tempfile.TemporaryDirectory() as folder:
        game = FakeGame()
        put_file(root, "battles", "1.log", bytes(MAX_FILE + 1))
        put_file(root, "battles", "2.log", b"report")
        with archive(root, game) as (port, _):
            def occupy(address, count):
                peers = [Peer(port, address) for _ in range(count)]
                for peer in peers:
                    peer.open("GET battles/2.log")
                    assert peer.receive().kind == DATA
                return peers

            # One address may not take every place, and "full" is a clear answer instead of silence
            busy = occupy("127.0.0.1", 32)
            assert Peer(port).get("LIST").startswith("503 ")
            busy += occupy("127.0.0.2", 32)
            assert Peer(port, "127.0.0.3").get("LIST").startswith("503 ")
            for peer in busy:
                peer.send(RESET)
            print("OK  64 places, at most 32 for one address, and they are free again after RESET")

            peer = Peer(port)
            for size in ("-1", "+1", "1e3", "0x10", "none", "999999999999999", str(MAX_FILE + 1)):
                assert peer.get(f"PUT x.bin {size} {game.ticket('ann')}").startswith("413 "), size
            assert peer.get("GET battles/1.log").startswith("413 ") and b"battles/1.log" not in peer.get("LIST")
            too_big = Path(folder) / "big.bin"
            too_big.write_bytes(bytes(MAX_FILE + 1))
            with pilot_menu(game.port, port, "ann") as cli:
                cli.send("4", too_big)
                cli.wait_for(f"[!] Tep dai {MAX_FILE + 1} byte, toi da la {MAX_FILE} byte.")
                cli.send("5")
                cli.wait_for("-> 400 unknown")          # this game does not know where VAULT is
            print("OK  5 MB + 1 byte is refused by the client and by the service")

            # 20 files, an upload in progress counts
            for i in range(MAX_FILES - 1):
                put_file(root, "shared/u_ann", f"{i}.txt", b"x")
            peer.open(f"PUT last.txt 3 {game.ticket('ann')}")
            peer.receive(ACK)
            other = Peer(port)
            assert other.put("one-more.txt", b"x", game.ticket("ann")).startswith("507 ")
            assert other.put("free.txt", b"x", game.ticket("bob")).startswith("201 "), "other pilots are not affected"
            peer.send(RESET)
            assert other.put("last.txt", b"x", game.ticket("ann")).startswith("201 ")
            assert other.put("one-more.txt", b"x", game.ticket("ann")).startswith("507 ")
            assert other.put("0.txt", b"new", game.ticket("ann")).startswith("201 "), "an own file may be replaced"

            # 5 MB together, an upload in progress counts, a file about to be replaced does not
            put_file(root, "shared/u_cat", "a.bin", bytes(MAX_FILE - 1000))
            peer.open(f"PUT b.bin 600 {game.ticket('cat')}")
            peer.receive(ACK)
            assert other.put("c.bin", bytes(401), game.ticket("cat")).startswith("507 ")
            assert other.put("c.bin", bytes(400), game.ticket("cat")).startswith("201 ")
            peer.send(RESET)
            assert other.put("a.bin", bytes(MAX_FILE - 399), game.ticket("cat")).startswith("507 ")
            assert other.put("a.bin", new := random.Random(3).randbytes(100000), game.ticket("cat")).startswith("201 ")
            print("OK  20 files and 5 MB for each pilot, uploads in progress included")

            # Somebody is in the middle of a.bin when its owner replaces it
            peer.open("GET shared/cat/a.bin")
            download, content = Download(), None
            download.take(peer.receive(DATA))
            assert other.put("a.bin", b"newer", game.ticket("cat")).startswith("201 ")
            assert other.get("GET shared/cat/a.bin") == b"newer"
            while content is None:
                peer.send(**download.confirmation())
                content = download.take(peer.receive())
            assert content == new
            print("OK  replacing a file does not disturb a download of the old one")

        if WINDOWS or subprocess.run(["unshare", "-Urm", "true"], capture_output=True).returncode:
            print("not tested here: a disk that is almost full")
            return
        script = root / "small_disk.sh"
        script.write_text(f"""#!/bin/sh
exec unshare -Urm sh -c 'mount -t tmpfs -o size=64m none data/shared && exec "$0" "$@"' "{SERVER_BIN}" "$@"
""")
        script.chmod(0o755)
        with archive(root, game, script) as (port, _):
            answer = Peer(port).put("x.txt", b"x", game.ticket("ann"))
            assert answer.startswith("507 O dia"), answer
        print("OK  an upload is refused when the disk has less than 200 MB left")


def test_tickets():
    """Uploads need the game; nothing else may wait for it."""
    with workspace() as root:
        game = FakeGame()
        big = random.Random(4).randbytes(1 << 20)
        put_file(root, "shared/u_ann", "big.bin", big)
        with archive(root, game) as (port, _):
            peer = Peer(port)
            ticket = game.ticket("ann")
            for wrong in ("x", ticket[:-1], ticket + "0", ticket.upper(), "0" * 48, ticket[:-1] + "\n", ticket[:-1] + "g"):
                assert peer.get(f"PUT x.txt 1 {wrong}").startswith("401 "), wrong
            assert peer.put("x.txt", b"x", ticket) == "201 Da luu shared/ann/x.txt (1 byte)."

            game.answering.clear()
            waiting = [Peer(port) for _ in range(5)]
            start = time.monotonic()
            for i, uploader in enumerate(waiting):
                uploader.open(f"PUT {i}.txt 1 {ticket}")
            assert peer.get("GET shared/ann/big.bin") == big and b"big.bin" in peer.get("LIST")
            assert time.monotonic() - start < 2.5 * SLOWDOWN, "a silent game delays a download"
            answers = [uploader.receive(RESULT, timeout=2 * LIMIT).payload for uploader in waiting]
            assert all(answer.startswith(b"503 ") for answer in answers), answers
            game.answering.set()
            assert peer.put("y.txt", b"y", ticket).startswith("201 ")
            print(f"OK  a 1 MB download takes no notice of a game server that hangs; uploads give up after "
                  f"{time.monotonic() - start:.1f} s and work again later")
        with archive(root) as (port, _):
            assert Peer(port).get(f"PUT x.txt 1 {ticket}").startswith("503 ")
            print("OK  without a game server uploads are refused at once")


def test_crowd():
    """Many clients at once with the real game server; then the speed of a single one."""
    shared = random.Random(5).randbytes(150000)
    with workspace("".join(account(name) for name in ("ann", "bob", "cat"))) as root, \
            game_server(root, GAME) as game_port, tempfile.TemporaryDirectory() as folder:
        put_file(root, "shared/u_eve", "big.bin", shared)
        port = service_port(game_port, "ARCHIVE")
        tickets = [(pilot.name, expect(pilot, "TICKET", 200).split()[2]) for pilot in sign_in(game_port, "ann", "bob")]

        def visitor(i):
            peer = Peer(port, f"127.0.0.{1 + i % 3}")
            if i % 2:
                assert peer.get("GET shared/eve/big.bin") == shared
                return
            name, ticket = tickets[i // 2 % 2]
            content = random.Random(i).randbytes(100000 + i)
            assert peer.put(f"{i}.bin", content, ticket) == f"201 Da luu shared/{name}/{i}.bin ({len(content)} byte)."
            assert (root / f"data/shared/u_{name}/{i}.bin").read_bytes() == content

        start = time.monotonic()
        with ThreadPoolExecutor(60) as pool:
            list(pool.map(visitor, range(60)))
        print(f"OK  30 uploads and 30 downloads at the same time, every copy identical, {time.monotonic() - start:.1f} s")

        original, copy = Path(folder) / "original.bin", Path(folder) / "copy.bin"
        original.write_bytes(random.Random(6).randbytes(MAX_FILE))
        with pilot_menu(game_port, port, "cat") as cli:
            cli.send("2")
            cli.wait_for("shared/eve/big.bin")
            start = time.monotonic()
            cli.send("4", original, "")
            cli.wait_for("201 Da luu", TRANSFER_LIMIT)
            middle = time.monotonic()
            cli.send("3", "shared/cat/original.bin", copy)
            cli.wait_for("-> Da luu", TRANSFER_LIMIT)
            end = time.monotonic()
        assert copy.read_bytes() == original.read_bytes()
        print(f"OK  one client on loopback, 5 MB: upload {5 / (middle - start):.0f} MB/s, download {5 / (end - middle):.0f} MB/s")


def resources(proc):
    """Private memory in KB and open descriptors of the service."""
    if not WINDOWS:
        status = Path(f"/proc/{proc.pid}/status").read_text()
        return int(re.search(r"RssAnon:\s+(\d+)", status)[1]), len(os.listdir(f"/proc/{proc.pid}/fd"))
    counters = (ctypes.c_size_t * 9)()
    counters[0] = ctypes.sizeof(counters)
    handles = ctypes.c_ulong()
    kernel, handle = ctypes.windll.kernel32, ctypes.c_void_p(int(proc._handle))
    assert kernel.K32GetProcessMemoryInfo(handle, counters, ctypes.sizeof(counters))
    assert kernel.GetProcessHandleCount(handle, ctypes.byref(handles))
    return counters[7] // 1024, handles.value       # PagefileUsage


def test_fuzz():
    """Random and almost correct packets, always the same ones."""
    random.seed(7)
    with workspace(account("secret")) as root:
        game = FakeGame()
        content = random.randbytes(100000)
        put_file(root, "shared/u_ann", "big.bin", content)
        with archive(root, game) as (port, proc):
            assert Peer(port).put("first.bin", b"x", game.ticket("bob")).startswith("201 ")
            memory, handles = resources(proc)
            peers = [Peer(port, f"127.0.0.{2 + i}") for i in range(8)]
            sessions, packets = [], 0

            def number():
                return random.choice((0, 1, 2, 63, 64, 65, 83, 84, 85, 4369, 2 ** 31, 2 ** 32 - 1, random.getrandbits(32)))

            for i in range(400):
                peer = peers[i % 8]
                size = random.choice((0, 1, 1200, 100000))
                peer.open(random.choice((
                    "GET shared/ann/big.bin", "LIST", f"PUT {i % 5}.bin {size} {game.ticket('eve')}", "PUT " + "x" * 1000,
                    random.randbytes(random.randrange(300)).decode("latin-1"))))
                peer.receive(ACK, DATA, END, RESULT)
                sessions.append((peer, peer.session))
                for _ in range(20):
                    kind = random.choice((OPEN, DATA, DATA, DATA, END, ACK, ACK, ACK, random.randrange(256)))
                    payload = random.randbytes(random.choice((0, 4, 8, 8, BLOCK, BLOCK, random.randrange(BLOCK + 1))))
                    data = bytearray(pack(kind, peer.session, number(), random.choice((size, number())), payload))
                    if random.random() < 0.2:
                        data[random.randrange(len(data))] = random.randrange(256)
                    elif random.random() < 0.1:
                        data = random.randbytes(random.randrange(1500))
                    peer.sock.send(data)
                    packets += 1
                peer.settle()       # otherwise most of them would only be lost in a full buffer
            for peer, session in sessions:
                peer.send(RESET, session=session)
            assert peers[0].get("GET shared/ann/big.bin") == content
            peers[0].settle()
            grown, now_open = resources(proc)
            print(f"OK  {packets} fuzzed packets: still serving, {grown - memory} KB more memory, "
                  f"{now_open - handles} more open files, {len(unfinished(root))} unfinished uploads")
            assert grown - memory < 4096 * SLOWDOWN and now_open <= handles and not unfinished(root)
            assert {p.name for p in (root / "data").iterdir()} <= {"questions.txt", "accounts.txt", "battles", "shared"}


def test_vanished():
    """Clients that disappear in the middle, with the short timers of server_fast."""
    idle = timers(fast=True)["STP_IDLE_MS"] / 1000
    with workspace() as root:
        game = FakeGame()
        big = bytes(300000)
        put_file(root, "shared/u_ann", "big.bin", big)
        with archive(root, game, FAST_SERVER_BIN) as (port, proc):
            assert Peer(port).put("first.bin", b"x", game.ticket("bob")).startswith("201 ")
            _, handles = resources(proc)
            gone, noisy, reader = Peer(port), Peer(port), Peer(port)
            start = time.monotonic()
            for peer in (gone, noisy):
                peer.open(f"PUT x.bin 5000 {game.ticket('bob')}")
                peer.receive(ACK)
                peer.send(DATA, 0, 5000, bytes(BLOCK))
                peer.receive(ACK)
            reader.open("GET shared/ann/big.bin")
            assert len(unfinished(root)) == 2

            def cleaned():
                noisy.send(DATA, 0, 5000, bytes(BLOCK))         # the same block again and again is no progress
                return not unfinished(root)
            until(cleaned, "unfinished uploads to be removed", idle + LIMIT)
            took = time.monotonic() - start
            assert took > idle * 0.8, f"removed after only {took:.1f} s"
            until(lambda: resources(proc)[1] <= handles, "open files to be closed")
            gone.send(DATA, 1, 5000, bytes(BLOCK))
            assert gone.receive().kind == RESET

            # The reader never confirmed anything: how much was sent into the void?
            wasted = reader.settle()
            reader.silence()
            assert wasted < 80, f"{wasted} packets to a client that never answered"
            assert Peer(port).get("GET shared/ann/big.bin") == big
            print(f"OK  silent and stuck clients are dropped after {took:.1f} s, their files closed and removed; "
                  f"only {wasted} packets went to a client that never answered")


def test_hostile_service():
    """The C client against a service that lies."""
    with workspace() as root:
        folder = root / "downloads"
        folder.mkdir()
        listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
        lies = {}                   # request -> function(answer, session)

        def serve():
            while True:
                try:
                    data, client = listener.recvfrom(4096)
                except OSError:
                    continue        # Windows: the client has closed its port
                p = unpack(data)
                if p.kind == OPEN:
                    def answer(kind, seq=0, ack=0, payload=b"", session=p.session):
                        listener.sendto(pack(kind, session, seq, ack, payload), client)
                    if p.ack != 42:
                        answer(COOKIE, 42)
                    else:
                        lies[p.payload.decode()](answer, p.session)
        threading.Thread(target=serve, daemon=True).start()

        def content(answer, text):
            for seq, (kind, payload) in enumerate(blocks_of(text)):
                answer(kind, seq, len(text), payload)

        good = b"battles/1.log 10 1700000000\n"
        names = [b"../../\x07evil 5 1", b"C:\\evil 5 1", b"shared/x/\x1b[2Jevil 5 1", b"evil 5 1", b"shared/x/con 5 1",
                 b"shared/x/" + b"y" * 200 + b" 5 1", b"shared/x/evil", b"", b" ", b"\0\0", b"shared/x/evil five 1"]
        lies["LIST"] = lambda answer, _: content(answer, b"\n".join(names) + b"\n" + good)
        lies["GET shared/a/huge"] = lambda answer, _: answer(DATA, 0, 2 ** 32 - 1, bytes(BLOCK))

        def damaged(answer, _):
            answer(DATA, 0, 5, b"hello")
            answer(END, 1, 5, bytes(4))
        lies["GET shared/a/damaged"] = damaged
        lies["GET shared/a/refused"] = lambda answer, _: answer(RESULT, payload=b"404 \x1b[2J\x07" + b"x" * 1000)

        def confusing(answer, session):
            answer(RESET, session=session ^ 1)          # not for this session
            answer(RESULT, payload=b"404 other", session=session ^ 1)
            answer(DATA, 0, 5, b"hello")
            answer(DATA, 0, 9, b"goodbye..")            # another size than before
            answer(DATA, 7, 5, b"hello")
            answer(END, 1, 5, struct.pack(">I", zlib.crc32(b"hello")))
        lies["GET shared/a/confusing"] = confusing
        lies["GET shared/a/silent"] = lambda answer, _: None

        def ask(cli, name, outcome):
            cli.send("1")
            cli.wait_for("battles/1.log")
            cli.send("3", f"shared/a/{name}", folder / name)
            assert "\x1b" not in cli.wait_for(outcome, 15 + LIMIT)[-1]

        def patient():
            with lone_menu(port) as cli:
                ask(cli, "silent", "[!] Mat lien lac")

        def nobody():
            with lone_menu(free_port()) as cli:
                cli.send("1")
                cli.wait_for("[!] Khong co dich vu ARCHIVE nao")

        with ThreadPoolExecutor() as pool, lone_menu(port) as cli:
            waiting = [pool.submit(patient), pool.submit(nobody)]
            cli.send("1")
            shown = "\n".join(cli.wait_for("battles/1.log"))
            cli.send("2")
            shown += "\n".join(cli.wait_for("(chua co tep nao)"))
            assert "evil" not in shown and "\x1b" not in shown and "shared/x" not in shown, shown
            for name, outcome in (("huge", "kich thuoc khong hop le"), ("damaged", "CRC32 cua ca tep khong khop"),
                                  ("refused", "404 ?[2J?xxx"), ("confusing", "-> Da luu")):
                ask(cli, name, outcome)
            for job in waiting:
                job.result()
        assert [p.name for p in folder.iterdir()] == ["confusing"] and (folder / "confusing").read_bytes() == b"hello"
        print("OK  the client refuses wrong names, sizes and checksums, shows no control characters, leaves no half files")
        print("OK  it gives up when nobody is at the address, and after ten seconds of silence")


def test_menu():
    """The whole way: a real match, its report, the menu of a signed-in pilot."""
    with workspace("".join(account(name) for name in ("ann", "bob", "cat"))) as root, \
            game_server(root, GAME) as game_port:
        big = put_file(root, "shared/u_ann", "big.bin", bytes(4 << 20))
        folder = root / "downloads"
        folder.mkdir()
        port = service_port(game_port, "ARCHIVE")
        ann, bob = sign_in(game_port, "ann", "bob")
        form_squads(("Red", [ann]), ("Blue", [bob]))
        start_match(("Red", [ann]), ("Blue", [bob]))
        expect(ann, "ATTACK bob CANNON30", 200)
        expect(bob, "BATTLE_SURRENDER", 200)
        until(lambda: list((root / "data/battles").glob("*.log")), "the battle report")
        report = next((root / "data/battles").glob("*.log"))

        with pilot_menu(game_port, port, "cat") as cli:
            cli.send("1")
            row = cli.wait_for("battles/")[-1].split()
            assert row[:3] == ["1", f"battles/{report.name}", str(report.stat().st_size)], row
            assert row[3] == time.strftime("%Y-%m-%d", time.localtime(report.stat().st_mtime)), row
            cli.send("3", "1", folder)              # by number, into a folder
            cli.wait_for("-> Da luu")
            copy = folder / report.name
            assert copy.read_bytes() == report.read_bytes()
            print("OK  the report of a real match: listed, chosen by number, saved into a folder")

            copy.write_bytes(b"mine")
            cli.send("3", "1", copy, "n", "3", f"battles/{report.name}", copy, "", "3", "1", copy, "y")
            cli.wait_for("-> Da luu")
            assert copy.read_bytes() == report.read_bytes()
            assert sum(line.count("da co. Ghi de?") for line in cli.transcript) == 3
            copy.write_bytes(b"mine")
            cli.send("3", "99")
            cli.wait_for("[!] Khong co so nay")
            cli.send("3", "accounts.txt")
            cli.wait_for("[!] Ten tep phai viet nhu trong danh sach")
            for name, answer in (("battles/../accounts.txt", "-> 400 "), ("battles/999.log", "-> 404 ")):
                cli.send("3", name, folder / "nothing")
                cli.wait_for(answer)
            cli.send("3", "1", root / "no such folder" / "x")
            cli.wait_for("[!] Khong tao duoc tep")
            assert copy.read_bytes() == b"mine" and [p.name for p in folder.iterdir()] == [report.name]
            print("OK  an existing file is replaced only after 'y'; a failed download leaves nothing behind")

            plan = root / "attack plan.txt"
            plan.write_bytes(b"left flank")
            cli.send("4", plan, "", "4", plan, "../plan", "4", root / "none", "4", root, "4", "")
            cli.wait_for("[!] Ten chi gom")         # "attack plan.txt" has a space, so there is no default name
            cli.wait_for("[!] Ten chi gom")
            cli.wait_for("[!] Khong mo duoc tep")
            cli.wait_for("[!] Khong mo duoc tep")
            cli.send("4", plan, "Plan.txt")
            cli.wait_for("-> 201 Da luu shared/cat/plan.txt (10 byte).")
            cli.send("2")
            assert cli.wait_for("shared/cat/plan.txt")[-1].split()[2] == "10"
            cli.send("9", "0")
            cli.wait_for("[!] Vui long chon")
            cli.wait_for("menu closed")
        assert (root / "data/shared/u_cat/plan.txt").read_bytes() == b"left flank"
        with lone_menu(port) as cli:
            cli.send("2")
            cli.wait_for("shared/cat/plan.txt")
            cli.send("4", "5", "6", "0")
            for _ in range(3):
                cli.wait_for("[!] Chuc nang nay can ve cua phi cong")
            assert cli.proc.wait(LIMIT) == 0
        print("OK  upload with a real ticket; without a game the menu still lists and explains why it cannot upload")

        # A far away service: cancel with Enter, then the service disappears
        far = Proxy(port, delay=0.06)
        with pilot_menu(game_port, far.port, "cat") as cli:
            cli.send("2")
            cli.wait_for("shared/ann/big.bin")
            cli.send("3", "shared/ann/big.bin", folder / "big.bin")
            cli.wait_for("(nhan Enter de huy)")
            cli.send("")
            cli.wait_for("[!] Da huy.")
            cli.send("4", big, "")
            cli.wait_for("(nhan Enter de huy)")
            cli.send("", "0")
            cli.wait_for("[!] Da huy.")
            cli.wait_for("menu closed")
        until(lambda: not unfinished(root), "the cancelled upload to be removed")
        assert not (folder / "big.bin").exists() and not list(folder.glob("*.part"))
        print("OK  Enter cancels a running transfer in both directions")


def test_restart():
    """The service starts again while files are on the way."""
    with workspace() as root:
        game = FakeGame()
        content = random.Random(8).randbytes(MAX_FILE)
        source = put_file(root, "shared/u_ann", "big.bin", content)
        proc, port = start_service("ARCHIVE", workdir=root, game_port=game.port)

        def restart():
            nonlocal proc
            stop(proc)
            time.sleep(0.3)         # an outage longer than a round trip: everything on the way is lost
            proc = subprocess.Popen(proc.args, cwd=root, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE)
            assert proc.stdout.readline().startswith(b"[SERVICE]")

        try:
            sender, reader = Peer(port), Peer(port)
            sender.open(f"PUT x.bin 5000 {game.ticket('bob')}")
            sender.receive(ACK)
            reader.open("GET shared/ann/big.bin")
            reader.receive(DATA)
            assert len(unfinished(root)) == 1
            with archive(root, game) as (second, _):
                assert Peer(second).get("GET shared/ann/big.bin") == content
                assert len(unfinished(root)) == 1, "a second service must not touch what the first one is receiving"
            restart()
            sender.send(DATA, 0, 5000, bytes(BLOCK))
            assert sender.receive().kind == RESET
            reader.send(ACK, ack=1, payload=bytes(8))
            assert reader.receive(RESET).session == reader.session
            assert not unfinished(root), "files of the earlier run must go away"
            print("OK  a restarted service ends old sessions at once and removes their files")

            far = Proxy(port, delay=0.06)
            with pilot_menu(game.port, far.port, "bob") as cli:
                cli.send("2")
                cli.wait_for("shared/ann/big.bin")
                for what, *inputs in (("download", "3", "shared/ann/big.bin", root / "copy.bin"), ("upload", "4", source, "")):
                    cli.send(*inputs)
                    cli.wait_for("(nhan Enter de huy)")
                    restart()
                    start = time.monotonic()
                    cli.wait_for("[!] Server khong con phien nay")
                    print(f"OK  {what}: the client notices the restart after {time.monotonic() - start:.1f} s")
                    assert time.monotonic() - start < 5 * SLOWDOWN
            assert not (root / "copy.bin").exists() and not list(root.glob("*.part"))
        finally:
            stop(proc)


def test_plans():
    """An encrypted battle plan: VAULT encrypts, ARCHIVE carries, a squad mate decrypts."""
    if "Chuc nang nay chua co." in (ROOT / "src/client/vault_menu.c").read_text(encoding="utf-8"):
        print("not tested here: encrypted plans, because vault_transform() of src/client/vault_menu.c is still a stub")
        return
    with workspace("".join(account(name) for name in ("ann", "bob"))) as root, game_server(root, GAME) as game_port:
        port = service_port(game_port, "ARCHIVE")
        text = b"Attack at dawn, wing 3 first.\r\nXyz!" * 200
        plan = root / "plan.txt"
        plan.write_bytes(text)
        with pilot_menu(game_port, port, "ann") as cli:
            cli.send("5", plan, "3", "")
            cli.wait_for("-> 201 Da luu shared/ann/plan.txt.enc")
            cli.wait_for("bao khoa cho dong doi")
        secret = (root / "data/shared/u_ann/plan.txt.enc").read_bytes()
        assert secret.startswith(b"Dwwdfn dw gdzq, zlqj 3 iluvw.") and len(secret) == len(text)
        with pilot_menu(game_port, port, "bob") as cli:
            for key, target in (("3", "right.txt"), ("4", "wrong.txt")):
                cli.send("6", "shared/ann/plan.txt.enc", key, root / target)
                cli.wait_for("-> Da luu")
            cli.send("5", plan, "x", "6", "shared/ann/plan.txt.enc", "1.5")
            cli.wait_for("[!] Khoa phai la mot so nguyen")
            cli.wait_for("[!] Khoa phai la mot so nguyen")
        assert (root / "right.txt").read_bytes() == text != (root / "wrong.txt").read_bytes()
        assert not list(root.glob("*.part")), "temporary files must be removed"
        print("OK  a plan is encrypted, shared, downloaded and readable only with the right key")


PARTS = {
    "engine": test_engine, "rules": test_rules, "names": test_names, "limits": test_limits, "tickets": test_tickets,
    "lost_1": lossy(0.01), "lost_5": lossy(0.05), "lost_20": lossy(0.20), "crowd": test_crowd, "fuzz": test_fuzz,
    "vanished": test_vanished, "hostile_service": test_hostile_service, "menu": test_menu,
    "restart": test_restart, "plans": test_plans,
}

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tools:
        if "ARCHIVE_TOOLS" not in os.environ:       # the parts are started again by this process and inherit it
            build_tools(tools)
            os.environ["ARCHIVE_TOOLS"] = tools
        run_parts(__file__, PARTS, "All ARCHIVE tests passed.")
