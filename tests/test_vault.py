#!/usr/bin/env python3
"""VAULT service: Caesar cipher over Opcode/Length/Payload, once with threads (HW6.1) and once with poll() (HW7.1).

Every part runs against both engines. The protocol is spoken here by a second client that was written from the homework
text alone and shares no code with ./client.
"""

from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, suppress
from functools import partial
from pathlib import Path
from statistics import median
import ctypes
import os
import random
import select
import socket
import struct
import subprocess
import threading
import time

from harness import (FAST_SERVER_BIN, SERVER_BIN, SLOWDOWN, CliClient, free_port, game_server, run_parts, service_port,
                     start_service, stop, timers, workspace)

ENCRYPT, DECRYPT, DATA, ERROR = range(4)
FILE_MAX = 16 << 20
CLIENTS, SOCKETS = 32, 64           # served at once; connections at once, including the refused ones
MACHINES = ("127.0.0.1", "127.0.0.2")       # one address may take at most half of the 32 places
LINGER = 5.0                        # seconds the server keeps listening to a refused client
WINDOWS = os.name == "nt"


# --------------------------------------------------------------------------- a client written from the homework text

def frame(opcode, payload=b""):
    return struct.pack("!BH", opcode, len(payload)) + payload


def upload(opcode, key, data, size=65535):
    """All frames of one file, glued together."""
    parts = [frame(DATA, data[at:at + size]) for at in range(0, len(data), size)]
    return b"".join([frame(opcode, key.encode()), *parts, frame(DATA)])


def caesar(opcode, key, data):
    shift = int(key) if opcode == ENCRYPT else -int(key)
    table = bytearray(range(256))
    for first in b"Aa":
        for letter in range(26):
            table[first + letter] = first + (letter + shift) % 26
    return data.translate(bytes(table))


class Visitor:
    def __init__(self, port, window=None, machine=MACHINES[0]):
        """`window`: size of the receive buffer; a small one stops the server as soon as this client stops reading."""
        self.sock = socket.socket()
        self.sock.bind((machine, 0))
        self.sock.settimeout(10 * SLOWDOWN)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if window:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, window)
        self.sock.connect(("127.0.0.1", port))
        self.stream = self.sock.makefile("rb")

    def send(self, *chunks):
        self.sock.sendall(b"".join(chunks))

    def read(self, size):
        data = self.stream.read(size)
        if len(data) < size:
            raise EOFError(f"connection closed after {len(data)} of {size} bytes")
        return data

    def result(self):
        """One transformed file, or None if the server answers with Opcode 3 and ends the connection."""
        parts = []
        while True:
            opcode, length = struct.unpack("!BH", self.read(3))
            if opcode == ERROR:
                assert (length, self.stream.read()) == (0, b"")
                return None
            assert opcode == DATA, opcode
            if length == 0:
                return b"".join(parts)
            parts.append(self.read(length))

    def leave(self, reset=False):
        if reset:       # RST instead of FIN, like a program that crashed
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("hh" if WINDOWS else "ii", 1, 0))
        self.stream.close()
        self.sock.close()


def transform(port, opcode, key, data, machine=MACHINES[0]):
    visitor = Visitor(port, machine=machine)
    visitor.send(upload(opcode, key, data))
    result = visitor.result()
    visitor.leave()
    return result


# --------------------------------------------------------------------------- the service seen from outside

class Service:
    def __init__(self, proc, port, root):
        self.proc, self.port, self.folder = proc, port, root / "data/vault"

    def temp_files(self):
        """Temporary files in use. On Linux they have no name, so only the descriptors show them."""
        if WINDOWS:
            return len(os.listdir(self.folder))
        return sum(link.startswith(str(self.folder.resolve())) for link in self._links())

    def _links(self):
        for entry in Path(f"/proc/{self.proc.pid}/fd").iterdir():
            try:
                yield os.readlink(entry)
            except OSError:
                pass        # closed in the meantime

    def usage(self):
        """(descriptors or handles, threads); Windows does not tell the threads apart from other handles."""
        if WINDOWS:
            count = ctypes.c_ulong()
            assert ctypes.windll.kernel32.GetProcessHandleCount(ctypes.c_void_p(int(self.proc._handle)),
                                                                ctypes.byref(count))
            return count.value, 0
        base = Path(f"/proc/{self.proc.pid}")
        return len(os.listdir(base / "fd")), len(os.listdir(base / "task"))

    def cpu(self):
        """Processor time used so far, in seconds."""
        if WINDOWS:
            created, ended, kernel, user = (ctypes.c_ulonglong() for _ in range(4))
            assert ctypes.windll.kernel32.GetProcessTimes(
                ctypes.c_void_p(int(self.proc._handle)), *map(ctypes.byref, (created, ended, kernel, user)))
            return (kernel.value + user.value) / 1e7
        fields = Path(f"/proc/{self.proc.pid}/stat").read_text().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")


@contextmanager
def vault(engine, binary=None):
    with workspace() as root:
        proc, port = start_service("VAULT", "--engine", engine, "--local", workdir=root, binary=binary)
        service = Service(proc, port, root)
        try:
            yield service
            assert proc.poll() is None, "the service died"
            wait_until(lambda: service.temp_files() == 0, "all temporary files to be gone")
            assert os.listdir(service.folder) == []
        finally:
            stop(proc)


def wait_until(condition, what, limit=5.0):
    deadline = time.monotonic() + limit * SLOWDOWN
    while not condition():
        assert time.monotonic() < deadline, f"waited in vain for {what}"
        time.sleep(0.01)


def check_duration(started, expected):
    """The tolerance is wide because this process may have to wait for the processor before it looks at the clock."""
    elapsed = time.monotonic() - started
    assert abs(elapsed - expected) < 1.5 * SLOWDOWN, f"it took {elapsed:.1f} s instead of {expected:.1f} s"


# --------------------------------------------------------------------------- the parts

def exchange(engine):
    noise = random.Random(4062)
    with vault(engine) as service:
        port = service.port
        assert transform(port, ENCRYPT, "3", b"Hello, World! xyz XYZ") == b"Khoor, Zruog! abc ABC"
        assert transform(port, DECRYPT, "3", b"Khoor, Zruog! abc ABC") == b"Hello, World! xyz XYZ"

        # One connection, many files, every byte value
        every = bytes(range(256))
        visitor = Visitor(port)
        for key in ("0", "3", "-3", "26", "29", "1000003", "-0", "+5", "007", "-2147483648", "9" * 32):
            for opcode in (ENCRYPT, DECRYPT):
                visitor.send(upload(opcode, key, every))
                assert visitor.result() == caesar(opcode, key, every), (opcode, key)
        for size in (0, 1, 16383, 16384, 16385, 65535, 65536, 65537, 5_000_000):
            data = noise.randbytes(size)
            visitor.send(upload(ENCRYPT, "-7", data))       # everything is sent before anything is read
            secret = visitor.result()
            assert secret == caesar(ENCRYPT, "-7", data), size
            visitor.send(upload(DECRYPT, "-7", secret, size=40_000))
            assert visitor.result() == data, size
        data = noise.randbytes(50_000)
        visitor.send(upload(ENCRYPT, "7", data, size=1))
        assert visitor.result() == caesar(ENCRYPT, "7", data)
        print("[PASS] Known vectors, every byte value, keys of any size, files from 0 bytes to 5 MB, 50000 tiny frames")

        for byte in upload(ENCRYPT, "13", b"abcXYZ", size=2) + upload(DECRYPT, "13", b"nop"):
            visitor.send(bytes([byte]))
            time.sleep(0.003)
        assert (visitor.result(), visitor.result()) == (b"nopKLM", b"abc")
        files = [(noise.choice((ENCRYPT, DECRYPT)), str(noise.randint(-99, 99)),
                  noise.randbytes(noise.randint(0, 9000))) for _ in range(12)]
        visitor.send(*(upload(*file, size=701) for file in files))
        visitor.sock.shutdown(socket.SHUT_WR)
        for file in files:
            assert visitor.result() == caesar(*file)
        assert visitor.stream.read() == b""
        visitor.leave()
        print("[PASS] Frames split byte by byte, frames glued together, client that half-closes and then reads")

        def client(number):
            data = noise.randbytes(200_000 + number)
            return transform(port, ENCRYPT, str(number), data) == caesar(ENCRYPT, str(number), data)

        with ThreadPoolExecutor(10) as pool:
            assert all(pool.map(client, range(30)))
        print("[PASS] Ten clients at once get their own results")


BAD_KEYS = ("", "abc", "3a", " 3", "3 ", "3\0", "-", "+", "--3", "3.5", "0x3", "9" * 33, "9" * 60000)
PROTOCOL_ERRORS = {
    "data before the key": frame(DATA, b"abc"),
    "end of the file before the key": frame(DATA),
    "unknown opcode": frame(4, b"abc"),
    "unknown opcode, its payload never arrives": b"\xff\xff\xff",
    "second key inside a file": frame(ENCRYPT, b"3") + frame(DATA, b"abc") + frame(DECRYPT, b"3"),
    "Opcode 3 with a payload": frame(ERROR, b"abc"),
    "Opcode 3 with a payload inside a file": frame(ENCRYPT, b"3") + frame(DATA, b"abc") + frame(ERROR, b"x"),
    **{f"key {key[:40]!r}": frame(ENCRYPT, key.encode()) for key in BAD_KEYS},
}


def refusals(engine):
    with vault(engine) as service:
        port = service.port

        def refused(name):
            started = time.monotonic()
            visitor = Visitor(port)
            visitor.send(PROTOCOL_ERRORS[name])
            assert visitor.result() is None, name
            visitor.leave()
            assert time.monotonic() - started < 1.5 * SLOWDOWN, f"{name}: the refusal came late"

        with ThreadPoolExecutor(8) as pool:
            list(pool.map(refused, PROTOCOL_ERRORS))
        print(f"[PASS] {len(PROTOCOL_ERRORS)} kinds of protocol errors are answered with Opcode 3 at once")

        # The client is still busy sending when the refusal is written: it must arrive all the same
        megabytes = b"".join([frame(DATA, bytes(65535))] * 64)
        for start in (frame(ENCRYPT, b"x"), frame(DATA, b"no key"), frame(ENCRYPT, b"3") + frame(ENCRYPT, b"3")):
            for _ in range(5):
                visitor = Visitor(port)
                visitor.send(start, megabytes, frame(DATA))
                assert visitor.result() is None
                visitor.leave()
        largest = random.Random(1).randbytes(FILE_MAX)
        assert transform(port, ENCRYPT, "1", largest) == caesar(ENCRYPT, "1", largest)
        assert transform(port, ENCRYPT, "1", largest + b"!") is None
        print("[PASS] Opcode 3 survives 4 MB that are still on their way; 16 MB are accepted, one byte more is not")

        # An error reported by the client ends the connection, without an answer
        visitor = Visitor(port)
        visitor.send(frame(ENCRYPT, b"3"), frame(DATA, b"abc"), frame(ERROR))
        assert visitor.stream.read() == b""
        visitor.leave()

        # A refused client that neither stops sending nor leaves is not tolerated for long
        visitor = Visitor(port)
        visitor.send(frame(7))
        assert visitor.result() is None
        started = time.monotonic()
        try:
            while time.monotonic() - started < 3 * LINGER:
                visitor.send(frame(DATA, bytes(1000)))
                time.sleep(0.02)
        except OSError:
            pass
        check_duration(started, LINGER)
        visitor.leave()
        print("[PASS] A refused client that keeps sending is cut off after five seconds")


def crowd(engine):
    with vault(engine) as service:
        port = service.port
        assert transform(port, ENCRYPT, "1", b"a") == b"b"
        wait_until(lambda: service.temp_files() == 0, "the first client to go")
        before = service.usage()
        served = []
        for machine in MACHINES:
            assert transform(port, ENCRYPT, "1", b"a", machine) == b"b", "the other machine has taken every place"
            for _ in range(CLIENTS // 2):
                visitor = Visitor(port, machine=machine)
                visitor.send(upload(ENCRYPT, "1", b"a"), frame(ENCRYPT, b"2"), frame(DATA, b"half a "))
                assert visitor.result() == b"b"
                served.append(visitor)
            assert transform(port, ENCRYPT, "1", b"a", machine) is None, "one machine may take only half of the places"
        for _ in range(10):
            started = time.monotonic()
            assert transform(port, ENCRYPT, "1", bytes(100_000), "127.0.0.3") is None
            assert time.monotonic() - started < 1.5 * SLOWDOWN
        for visitor in served:
            visitor.send(frame(DATA, b"file"), frame(DATA))
            assert visitor.result() == b"jcnh c hkng"
        served.pop().leave()

        def admitted():
            return transform(port, ENCRYPT, "1", b"a", "127.0.0.3") == b"b"
        wait_until(admitted, "the free place")
        for visitor in served:
            visitor.leave()
        print("[PASS] Client 33, and client 17 of one address, are refused; the others keep their files; a free place is "
              "given away again")

        # Refused visitors keep their sockets for some seconds. One machine must not take all sockets in this way.
        crowding = []
        for _ in range(3 * SOCKETS):
            with suppress(ConnectionRefusedError):      # Windows, when the queue of listen() is full for a moment
                crowding.append(Visitor(port))
        for _ in range(5):
            started, answer = time.monotonic(), None
            while not answer:
                with suppress(ConnectionRefusedError):
                    answer = transform(port, ENCRYPT, "1", b"a", MACHINES[1])
                assert time.monotonic() - started < 1.5 * SLOWDOWN, "the other machine had to wait"
        for visitor in crowding:
            visitor.leave()
        print(f"[PASS] {len(crowding)} connections of one machine do not keep another one waiting")

        silent = [Visitor(port, machine=MACHINES[i % 2]) for i in range(SOCKETS + 40)]
        most = (0, 0)
        for _ in range(20):
            most = max(most, service.usage())
            time.sleep(0.02)
        each = 4 if WINDOWS else 1      # a thread of Windows needs up to four handles
        assert most[0] <= before[0] + each * SOCKETS and most[1] <= before[1] + SOCKETS, (before, most)
        for visitor in silent:
            visitor.leave()
        wait_until(admitted, "a place after the crowd has left")
        print(f"[PASS] {len(silent)} silent connections cost at most {most[0] - before[0]} descriptors "
              f"and {most[1] - before[1]} threads")


def vanishing(engine):
    half = upload(ENCRYPT, "3", bytes(300_000))[:200_000]
    whole = upload(ENCRYPT, "3", bytes(6_000_000))
    stages = {
        "after connecting": b"",
        "inside a header": b"\x00",
        "after the key": frame(ENCRYPT, b"3"),
        "inside a payload": half,
        "before reading the result": whole,
        "after a refusal": frame(9),
    }
    with vault(engine) as service:
        port = service.port

        def visit(reset, message, machine=MACHINES[0]):
            visitor = Visitor(port, window=65536, machine=machine)
            visitor.send(message)
            if message is whole:
                try:
                    visitor.read(100_000)       # the server is stuck in the middle of sending
                except EOFError:                # refused: a slow computer still works for clients that have vanished
                    visitor.leave()
                    time.sleep(0.05)
                    return visit(reset, message, machine)
            elif message:
                time.sleep(0.01)
            visitor.leave(reset)

        def rest():
            wait_until(lambda: service.temp_files() == 0, "the temporary files of vanished clients to go")
            return service.usage()

        for reset in (False, True):
            for message in stages.values():
                visit(reset, message)
        assert transform(port, ENCRYPT, "1", b"a") == b"b"
        time.sleep(0.2)
        before = rest()
        jobs = [(reset, message, MACHINES[i % 2])
                for reset in (False, True) for message in stages.values() for i in range(12)]
        with ThreadPoolExecutor(12) as pool:
            for job in [pool.submit(visit, *job) for job in jobs]:
                job.result()
        assert transform(port, ENCRYPT, "1", b"a") == b"b"
        allowed = 8 if WINDOWS else 0       # Windows keeps a few handles of finished threads for reuse
        wait_until(lambda: rest()[0] <= before[0] + allowed and rest()[1] <= before[1],
                   f"descriptors and threads to return to {before}, now {service.usage()}")
        print(f"[PASS] {len(jobs)} clients vanished at {len(stages)} stages; (descriptors, threads) before "
              f"{before}, after {service.usage()}")

    # kill -9 in the middle of uploads, transformations and downloads
    with workspace() as root:
        proc, port = start_service("VAULT", "--engine", engine, "--local", workdir=root)
        service = Service(proc, port, root)
        crowd = [Visitor(port, window=65536) for _ in range(9)]
        for visitor, message in zip(crowd, [half, whole, whole[:-3]] * 3):
            visitor.send(message)
        crowd[1].read(1000)
        wait_until(lambda: service.temp_files() >= 9, "temporary files in use")
        proc.kill()
        proc.wait()
        assert os.listdir(service.folder) == []
        print("[PASS] kill -9 in the middle of nine transfers leaves nothing in data/vault")


def idle(engine):
    limit = timers(fast=True)["VAULT_IDLE_MS"] / 1000
    with vault(engine, FAST_SERVER_BIN) as service, vault(engine, FAST_SERVER_BIN) as other:
        port = service.port

        def silent(message):
            visitor = Visitor(port)
            visitor.send(message)
            started = time.monotonic()
            assert visitor.stream.read() == b""
            check_duration(started, limit)
            visitor.leave()

        def not_reading():
            data = bytes(FILE_MAX)      # more than the socket buffers can take
            message = upload(ENCRYPT, "3", data)        # this may take a while: nobody is connected yet
            visitor = Visitor(other.port, window=65536)
            visitor.send(message)
            visitor.read(1000)          # the result is on its way; from now on this client reads nothing
            started = time.monotonic()
            wait_until(lambda: other.temp_files() == 0, "the client that does not read to be dropped", 5 * limit)
            # The network may still swallow a last block just before the time is over: then it starts once more
            check_duration(started, limit if time.monotonic() - started < 1.5 * limit else 2 * limit)
            try:
                received = len(visitor.stream.read())
            except OSError:
                received = 0
            assert received < len(data) - 1000
            visitor.leave()

        def slow():
            visitor = Visitor(port)
            for byte in upload(ENCRYPT, "3", b"abc"):
                visitor.send(bytes([byte]))
                time.sleep(0.4)
            assert visitor.result() == b"def"
            visitor.leave()

        jobs = [partial(silent, b""), partial(silent, b"\x02\x00"), partial(silent, upload(ENCRYPT, "3", b"abc")[:-1]),
                not_reading, slow]
        with ThreadPoolExecutor(len(jobs)) as pool:
            for job in [pool.submit(job) for job in jobs]:
                job.result()
        print(f"[PASS] Whoever does nothing for {limit:.0f} s loses the connection, a slow but busy client does not")


def fairness(engine):
    small = b"attack at dawn " * 100
    with vault(engine) as service:
        port = service.port

        # Clients that read nothing: one keeps its connection open, one has closed its sending side, one was refused
        stuck = [Visitor(port, window=65536) for _ in range(3)]
        for visitor in stuck[:2]:
            visitor.send(upload(ENCRYPT, "3", bytes(6_000_000)))
            visitor.read(1000)
        stuck[1].sock.shutdown(socket.SHUT_WR)
        stuck[2].send(frame(9))
        time.sleep(0.5 * SLOWDOWN)
        busy = service.cpu()
        time.sleep(2)
        busy = service.cpu() - busy
        assert busy < 0.1 * SLOWDOWN, f"waiting for slow clients costs {busy:.2f} s of processor time in 2 s"
        print(f"[PASS] Waiting two seconds for slow clients costs {busy * 1000:.0f} ms of processor time")

        # While the server works on 16 MB, small files must go through. An engine that finishes the large file before it
        # looks at anybody else lets only one of them through, at the very end. On a machine that is busy with other
        # work this happens to a good engine too, but not twenty times in a row.
        huge, giant = upload(ENCRYPT, "3", bytes(FILE_MAX)), Visitor(port)
        times, phases, most = [], [], 0
        while len(phases) < 5 or most < 3:
            assert len(phases) < 20, "small files have to wait until the large one is finished"
            giant.send(huge[:-3])
            time.sleep(0.2)                 # the server stores the last bytes; then only the transformation is measured
            giant.send(huge[-3:])
            begin, count = time.perf_counter(), 0
            while not select.select([giant.sock], [], [], 0)[0]:
                started = time.perf_counter()
                assert transform(port, ENCRYPT, "3", small) == caesar(ENCRYPT, "3", small)
                times.append(time.perf_counter() - started)
                count += 1
            phases.append(time.perf_counter() - begin)
            most = max(most, count)
            assert len(giant.result()) == FILE_MAX
        print(f"[PASS] A small file takes {median(times) * 1000:.1f} ms (worst {max(times) * 1000:.0f} ms) while the "
              f"server works on 16 MB for {median(phases) * 1000:.0f} ms")
        giant.leave()
        for visitor in stuck:
            visitor.leave()


def menu(engine):
    """./client: the menu, the round trip of a file and the messages for everything that can go wrong."""
    with vault(engine) as service:
        home = service.folder.parents[1]
        plan = home / "battle plan.bin"
        secret, clear = home / "battle plan.bin.enc", home / "battle plan.bin.dec"
        content = random.Random(2).randbytes(3_000_000)
        plan.write_bytes(content)
        client = CliClient("--service", "VAULT", "127.0.0.1", service.port)
        client.send(1, 1000003, plan, "", 2, 1000003, secret, "")
        client.wait_for("Da ma hoa")
        assert secret.read_bytes() == caesar(ENCRYPT, "1000003", content)
        client.wait_for("Da giai ma")
        assert clear.read_bytes() == content
        client.send(1, 5, plan, clear, "")      # the question before an existing file is replaced; Enter means no
        client.send(1, -3, clear, clear, "y")   # the result may replace the input
        client.wait_for("Da ma hoa")
        assert clear.read_bytes() == caesar(ENCRYPT, "-3", content)
        assert sum(line.count("da co. Ghi de?") for line in client.transcript) == 2
        print("[PASS] Encrypt, decrypt with the suggested names, transform a file in place, ask before replacing a file")

        plan.write_bytes(bytes(FILE_MAX + 1))
        secret.write_bytes(b"old")
        for answers, message in {
            (9,): "Vui long nhap",
            (1, "abc"): "so nguyen",
            (1, 3, ""): "Khong duoc de trong",
            (1, 3, home / "missing.txt", ""): "Khong mo duoc tep",
            (1, 3, clear, home / "no/such/folder"): "Khong tao duoc tep",
            (1, 3, plan, "", "y"): "VAULT tu choi",
        }.items():
            client.send(*answers)
            client.wait_for(message)
        client.send(0)
        assert client.proc.wait(timeout=5 * SLOWDOWN) == 0
        client.close()

        def against(server, message):
            """The client talks to something that is not a healthy VAULT."""
            with socket.create_server(("127.0.0.1", 0)) as listener:
                def serve():
                    with listener.accept()[0] as peer:
                        server(peer)
                thread = threading.Thread(target=serve)
                thread.start()
                broken = CliClient("--service", "VAULT", "127.0.0.1", listener.getsockname()[1])
                broken.send(1, 3, clear, secret, "y")
                broken.wait_for(message)
                broken.close()
                thread.join()

        def one_by_one(peer):
            """Another correct server: it answers every frame at once instead of waiting for the whole file."""
            stream = peer.makefile("rb")
            while True:
                opcode, length = struct.unpack("!BH", stream.read(3))
                payload = stream.read(length)
                if opcode == DATA:
                    peer.sendall(frame(DATA, caesar(ENCRYPT, "3", payload)))
                    if not length:
                        return

        def drain(peer):
            while peer.recv(1 << 20):
                pass

        against(lambda peer: peer.recv(1000), "Mat ket noi voi VAULT")
        against(lambda peer: (peer.sendall(b"220 WELCOME\n"), drain(peer)), "khong noi dung giao thuc")
        against(lambda peer: (peer.sendall(frame(DATA)), drain(peer)), "khong noi dung giao thuc")
        assert secret.read_bytes() == b"old"
        clear.write_bytes(content * 3)
        against(one_by_one, "Da ma hoa")
        assert secret.read_bytes() == caesar(ENCRYPT, "3", content * 3)
        nobody = CliClient("--service", "VAULT", "127.0.0.1", free_port())
        nobody.send(1, 3, clear, "")
        nobody.wait_for("Khong ket noi duoc")
        nobody.close()
        assert sorted(path.name for path in home.iterdir()) == [
            "battle plan.bin", "battle plan.bin.dec", "battle plan.bin.enc", "data"]
        print("[PASS] Clear messages; a failed transfer changes nothing; an early answer causes no deadlock")

        def pilot(number):
            folder = home / f"pilot{number}"
            folder.mkdir()
            (folder / "plan.txt").write_bytes(f"Plan of pilot {number}: ".encode() * 5000)
            client = CliClient("--service", "VAULT", "127.0.0.1", service.port)
            client.send(1, number, folder / "plan.txt", "")
            client.wait_for("Da ma hoa")
            client.close()
            source, result = (folder / name for name in ("plan.txt", "plan.txt.enc"))
            return result.read_bytes() == caesar(ENCRYPT, str(number), source.read_bytes())

        with ThreadPoolExecutor(10) as pool:
            assert all(pool.map(pilot, range(1, 11)))
        print("[PASS] Ten clients send a file of the same name at once: ten correct results")


def beside_the_game(engine):
    with workspace() as root, game_server(root, ("--services", "random", "--vault-engine", engine, "--local")) as port:
        assert transform(service_port(port, "VAULT"), ENCRYPT, "3", b"abc") == b"def"
    print("[PASS] The game server starts the service with the chosen engine")


def full_disk(engine):
    if WINDOWS or subprocess.run(["unshare", "-Urm", "true"], stderr=subprocess.DEVNULL).returncode:
        print("[SKIP] A full disk needs Linux with user namespaces")
        return
    for megabytes, size in ((150, 1), (216, FILE_MAX)):     # full from the start; full in the middle of the work
        with workspace() as root:
            wrapper = root / "server.sh"
            wrapper.write_text(f"#!/bin/sh\nexec unshare -Urm sh -c 'mount -t tmpfs -o size={megabytes}m none data && "
                               f"exec \"$0\" \"$@\"' '{SERVER_BIN}' \"$@\"\n")
            wrapper.chmod(0o755)
            proc, port = start_service("VAULT", "--engine", engine, "--local", workdir=root, binary=wrapper)
            try:
                assert transform(port, ENCRYPT, "3", bytes(size)) is None, megabytes
                if megabytes > 200:
                    assert transform(port, ENCRYPT, "3", b"abc") == b"def"
            finally:
                stop(proc)
    print("[PASS] No file is accepted, and none is finished, when less than 200 MB of disk would remain")


PARTS = (exchange, refusals, crowd, vanishing, idle, fairness, menu, beside_the_game, full_disk)

if __name__ == "__main__":
    run_parts(__file__, {f"{part.__name__} {engine}": partial(part, engine)
                         for part in PARTS for engine in ("threads", "poll")}, "ALL VAULT TESTS PASSED!")
