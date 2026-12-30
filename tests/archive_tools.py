"""What test_archive.py needs: the protocol of ARCHIVE in Python, a bad network, a stand-in for the game server.

The format follows docs/services/ARCHIVE.md, not the C code, so the two implementations check each other.
"""

from collections import namedtuple
from contextlib import closing, contextmanager
from pathlib import Path
import heapq
import os
import random
import select
import socket
import struct
import subprocess
import threading
import time
import zlib

import harness
from harness import EXE, ROOT, SLOWDOWN, CliClient, start_service, stop

WINDOWS = os.name == "nt"
LIMIT = 15.0 * SLOWDOWN         # the next packet; the real client gives up after ten seconds

# === THE PROTOCOL ===

OPEN, COOKIE, DATA, END, ACK, RESULT, RESET = range(1, 8)
BLOCK = 1200
Packet = namedtuple("Packet", "kind session seq ack payload")


def pack(kind, session, seq=0, ack=0, payload=b""):
    head = struct.pack(">2sBBIIIH", b"ST", 1, kind, session, seq, ack, len(payload))
    return head + struct.pack(">I", zlib.crc32(head + payload)) + payload


def unpack(data):
    magic, version, kind, session, seq, ack, length, crc = struct.unpack(">2sBBIIIHI", data[:22])
    assert (magic, version, length) == (b"ST", 1, len(data) - 22) and length <= BLOCK, data[:22].hex()
    assert crc == zlib.crc32(data[:18] + data[22:]), "wrong CRC32 from the service"
    return Packet(kind, session, seq, ack, data[22:])


def blocks_of(content):
    """Kind and payload of every block of a file, END included."""
    blocks = [(DATA, content[at:at + BLOCK]) for at in range(0, len(content), BLOCK)]
    return blocks + [(END, struct.pack(">I", zlib.crc32(content)))]


class Download:
    """The receiving side of one session."""

    def __init__(self):
        self.blocks, self.missing, self.end = {}, 0, None

    def take(self, p):
        """Store a DATA or END packet; the whole file once nothing is missing, otherwise None."""
        assert p.kind in (DATA, END), p
        self.blocks[p.seq] = p.payload
        if p.kind == END:
            self.end = p
        while self.missing in self.blocks:
            self.missing += 1
        if not self.end or self.missing <= self.end.seq:
            return None
        content = b"".join(self.blocks[i] for i in range(self.end.seq))
        assert len(content) == self.end.ack and zlib.crc32(content) == struct.unpack(">I", self.end.payload)[0]
        return content

    def confirmation(self):
        later = sum(1 << i for i in range(64) if self.missing + 1 + i in self.blocks)
        return dict(kind=ACK, ack=self.missing, payload=struct.pack(">Q", later))


class Peer:
    """A UDP socket that speaks the protocol packet by packet."""

    def __init__(self, port, address="127.0.0.1"):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.sock.bind((address, 0))
        self.sock.connect(("127.0.0.1", port))
        self.session = self.cookie = 0
        self.request = b""

    def send(self, kind, seq=0, ack=0, payload=b"", session=None):
        self.sock.send(pack(kind, self.session if session is None else session, seq, ack, payload))

    def receive(self, *kinds, timeout=LIMIT):
        """The next packet, or the next one of the given kinds."""
        deadline = time.monotonic() + timeout
        while True:
            self.sock.settimeout(max(0.001, deadline - time.monotonic()))
            p = unpack(self.sock.recv(4096))
            if not kinds or p.kind in kinds:
                return p

    def open(self, request):
        """Start a new session: ask, get the cookie, ask again with it."""
        self.session, self.cookie, self.request = random.getrandbits(32), 0, request.encode("latin-1")
        self.reopen()
        self.cookie = self.answer(COOKIE).seq
        self.reopen()

    def reopen(self):
        self.send(OPEN, ack=self.cookie, payload=self.request)

    def answer(self, *kinds):
        """Like receive(), but ask again after every second of silence: packets get lost when many clients start at once."""
        for _ in range(int(LIMIT / SLOWDOWN)):
            try:
                return self.receive(*kinds, timeout=SLOWDOWN)
            except TimeoutError:
                self.reopen()
        raise AssertionError(f"no answer to {self.request}")

    def settle(self):
        """Wait until the service has handled everything we sent; returns how many packets arrived meanwhile."""
        question, skipped = random.getrandbits(32), 0
        self.send(OPEN, payload=b"LIST", session=question)
        while (p := self.receive()).session != question:
            skipped += 1
        assert p.kind == COOKIE, p
        return skipped

    def silence(self):
        """The service has nothing more for us: it answers two new questions with no other packet in between.

        Two, because it sends DATA one round after the direct answers.
        """
        assert self.settle() + self.settle() == 0, "unexpected packet"

    def get(self, request):
        """Download; returns the content, or the refusal as text."""
        self.open(request)
        download = Download()
        while (p := self.answer()).kind != RESULT:
            content = download.take(p)
            self.send(**download.confirmation())
            if content is not None:
                return content
        return p.payload.decode()

    def put(self, name, content, ticket):
        """Upload; returns the final answer as text."""
        self.open(f"PUT {name} {len(content)} {ticket}")
        blocks, base, sent = blocks_of(content), 0, 0
        deadline = time.monotonic() + 6 * LIMIT
        while True:
            try:
                p = self.receive(ACK, RESULT, RESET, timeout=1.0)
            except TimeoutError:
                assert time.monotonic() < deadline, f"no end of the upload of {name}, {base} of {len(blocks)} blocks arrived"
                sent = base
                self.reopen()       # answered with the current state: how much has arrived, or the result
                continue
            if p.kind == RESULT:
                return p.payload.decode()
            assert p.kind == ACK, "the service has forgotten this upload"
            base = max(base, p.ack)
            for i in range(max(base, sent), min(base + 32, len(blocks))):
                self.send(blocks[i][0], i, len(content), blocks[i][1])
                sent = i + 1


# === THE SURROUNDINGS ===

class FakeGame:
    """Stands in for the game server: hands out tickets without passwords, and stops answering when told to."""

    def __init__(self):
        self.pilots = {}            # ticket -> pilot
        self.answering = threading.Event()
        self.answering.set()
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()

    def ticket(self, pilot):
        ticket = os.urandom(24).hex()
        self.pilots[ticket] = pilot
        return ticket

    def _accept(self):
        while True:
            threading.Thread(target=self._serve, args=self.listener.accept()[:1], daemon=True).start()

    def _serve(self, conn):
        pilot = None
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)      # like the game: otherwise a reply may wait 200 ms
        try:
            with conn, conn.makefile("rwb", buffering=0) as stream:
                stream.write(b"220 fake game\n")
                for line in stream:
                    self.answering.wait()
                    verb, *words = line.decode().split()
                    reply = "400 unknown"
                    if verb == "LOGIN":
                        pilot, reply = words[0], "200 welcome"
                    elif verb == "TICKET":
                        reply = "200 TICKET " + self.ticket(pilot)
                    elif verb == "TICKET_CHECK":
                        reply = "200 TICKET_CHECK " + self.pilots[words[0]] if words[0] in self.pilots else "404 unknown"
                    stream.write((reply + "\n").encode())
        except OSError:
            pass


class Proxy:
    """A bad network in front of the service. Packets are lost, repeated, damaged, or so late that others overtake."""

    def __init__(self, port, loss=0.0, delay=0.0):
        self.service, self.loss, self.delay = ("127.0.0.1", port), loss, delay
        self.chance = random.Random(2024)
        self.front = self._socket()
        self.port = self.front.getsockname()[1]
        self.back = {}              # client address -> our socket towards the service
        self.waiting, self.count = [], 0
        threading.Thread(target=self._run, daemon=True).start()

    @staticmethod
    def _socket():
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        sock.setblocking(False)
        sock.bind(("127.0.0.1", 0))
        return sock

    def _forward(self, sock, address, data):
        chance, now = self.chance.random, time.monotonic()
        if chance() < self.loss:
            return
        for _ in range(2 if chance() < self.loss / 4 else 1):
            copy = bytearray(data)
            if chance() < self.loss / 10:
                copy[self.chance.randrange(len(copy))] ^= 1 << self.chance.randrange(8)
            self.count += 1
            late = chance() * 0.02 if chance() < self.loss / 2 else 0
            heapq.heappush(self.waiting, (now + self.delay + late, self.count, sock, address, copy))

    def _run(self):
        while True:
            pause = self.waiting[0][0] - time.monotonic() if self.waiting else 0.5
            owners = {self.front: None, **{sock: client for client, sock in self.back.items()}}
            for sock in select.select(list(owners), [], [], max(0, pause))[0]:
                for _ in range(64):
                    try:
                        data, sender = sock.recvfrom(4096)
                    except BlockingIOError:
                        break
                    except OSError:
                        continue    # Windows reports that an earlier packet found nobody
                    if sock is self.front:
                        self._forward(self.back.get(sender) or self._add(sender), self.service, data)
                    else:
                        self._forward(self.front, owners[sock], data)
            while self.waiting and self.waiting[0][0] <= time.monotonic():
                _, _, sock, address, data = heapq.heappop(self.waiting)
                try:
                    sock.sendto(data, address)
                except OSError:
                    pass

    def _add(self, client):
        self.back[client] = self._socket()
        return self.back[client]


@contextmanager
def archive(root, game=None, binary=None):
    """The service alone; yields its port and its process."""
    proc, port = start_service("ARCHIVE", workdir=root, game_port=game.port if game else None, binary=binary)
    try:
        yield port, proc
        assert proc.poll() is None, "the service died"
    finally:
        stop(proc)


@contextmanager
def pilot_menu(game_port, port, name, password="pw"):
    """The menu as a signed-in pilot sees it."""
    harness.CLIENT_BIN = Path(os.environ["ARCHIVE_TOOLS"]) / f"archive_driver{EXE}"
    with closing(CliClient("127.0.0.1", game_port, port, name, password)) as cli:
        cli.wait_for("-> 200")
        yield cli


def lone_menu(port):
    """The menu without a game: ./client --service ARCHIVE Host Port"""
    harness.CLIENT_BIN = ROOT / f"client{EXE}"
    return closing(CliClient("--service", "ARCHIVE", "127.0.0.1", port))


def put_file(root, folder, name, content):
    path = root / "data" / folder / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)
    return path


def unfinished(root):
    """Uploads that are still being received."""
    return list((root / "data/shared").glob("upload-*"))


def until(condition, what, timeout=LIMIT):
    deadline = time.monotonic() + timeout
    while not condition():
        assert time.monotonic() < deadline, f"still waiting for: {what}"
        time.sleep(0.02)


def build_tools(folder):
    """Compile the two helper programs against the objects that make has left behind."""
    suffix, libraries = ("obj", ["-lws2_32"]) if WINDOWS else ("o", ["-pthread"])
    objects = [str(path) for part in ("common", "src/client") for path in (ROOT / part).glob(f"*.{suffix}")
               if ".fast." not in path.name]
    archive_file = str(Path(folder) / "objects.a")
    subprocess.run(["ar", "rcs", archive_file, *objects], check=True)
    for name in ("archive_driver", "stp_simulation"):
        # Objects of a sanitizer build can only be linked with the same sanitizer
        for flags in ([], ["-fsanitize=address,undefined"], ["-fsanitize=thread"]):
            built = subprocess.run(["gcc", "-Wall", "-Wextra", "-O2", *flags, f"-I{ROOT / 'common'}", f"-I{ROOT / 'src/client'}",
                                    "-o", str(Path(folder) / (name + EXE)), str(ROOT / f"tests/{name}.c"), archive_file,
                                    *libraries], capture_output=True, text=True)
            if built.returncode == 0:
                break
        assert built.returncode == 0 and not built.stderr, built.stderr
