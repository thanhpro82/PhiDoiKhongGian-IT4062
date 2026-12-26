"""Smoke-test the local web gateway with two distinct TCP sessions."""
import http.client
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile

from test_economy import ROOT, connect
from test_team import SERVER_BIN


class BrowserSession:
    def __init__(self, port, host="127.0.0.1"):
        self.port = port
        self.host = host
        self.stream = http.client.HTTPConnection(host, port, timeout=5)
        self.stream.request("GET", "/events")
        self.events = self.stream.getresponse()
        self.id = self.read_event()["id"]

    def read_event(self):
        while line := self.events.readline():
            if line.startswith(b"data: "):
                return json.loads(line[6:])
        raise AssertionError("Disconnected before the event arrived")

    def event_matching(self, fragment):
        while True:
            message = self.read_event()["message"]
            if fragment in message:
                return message

    def send(self, body, expected):
        status, line = request(self.port, "/command", body, {"X-Session": self.id}, self.host)
        assert status == 200 and line.startswith(str(expected) + " "), line
        return line

    def close(self):
        self.events.close()
        self.stream.close()


def request(port, path, body=None, headers=None, host="127.0.0.1"):
    connection = http.client.HTTPConnection(host, port, timeout=5)
    try:
        connection.request("GET" if body is None else "POST", path, body, headers or {})
        response = connection.getresponse()
        return response.status, response.read().decode()
    finally:
        connection.close()


def run():
    with tempfile.TemporaryDirectory() as folder:
        workdir = Path(folder)
        (workdir / "data").mkdir()
        shutil.copyfile(ROOT / "data/questions.txt", workdir / "data/questions.txt")
        with connect(Path(SERVER_BIN), workdir) as probe, socket.socket() as unused:
            unused.bind(("127.0.0.1", 0))
            port = unused.getsockname()[1]
            unused.close()
            tcp = probe.sock.getpeername()[1]
            with subprocess.Popen(
                ["node", str(ROOT / "play.mjs"), "--lan", "127.0.0.1", str(tcp), str(port)],
                stdout=subprocess.PIPE
            ) as gateway:
                try:
                    assert b"Space Squadron" in gateway.stdout.readline()
                    # LAN mode recognizes the host computer's IPv4 addresses.
                    share = gateway.stdout.readline().decode().strip()
                    assert share.startswith(("Share: http://", "LAN/VPN mode:")), share
                    address = "127.0.0.1"
                    if share.startswith("Share:"):
                        address = share.split("http://")[1].rsplit(":", 1)[0]
                        assert request(port, "/", headers={"Host": f"{address}:{port}"})[0] == 200
                    assert request(port, "/", headers={"Host": f"untrusted.example:{port}"})[0] == 403
                    assert "/game.js" in request(port, "/")[1]
                    assert request(port, "/data/accounts.txt")[0] == 404
                    assert request(port, "/events", headers={"Origin": "https://example.org"})[0] == 403
                    remote = os.environ.get("SPACE_TEST_LAN_ADDRESS", "127.0.0.1")
                    if remote == "auto":
                        remote = address
                    a, b = BrowserSession(port), BrowserSession(port, remote)
                    try:
                        assert a.id != b.id
                        for tab, name in ((a, "Nova"), (b, "Orion")):
                            tab.send(f"REGISTER {name} p", 201)
                            tab.send(f"LOGIN {name} p", 200)
                        assert request(port, "/command", "LOGOUT\nQUIT", {"X-Session": a.id})[0] == 400
                        a.send("TEAM_CREATE Stars", 201)
                        a.send("TEAM_INVITE Orion", 200)
                        assert "TEAM_ACCEPT_INVITE Stars" in b.read_event()["message"]
                        assert "Stars Nova 1 0 1 0 0" in b.send("TEAM_LIST UI", 200)
                        b.send("TEAM_ACCEPT_INVITE Stars", 200)
                        assert "Orion" in a.read_event()["message"]
                        assert "User: Nova" in a.send("STATUS", 200)
                        assert "User: Orion" in b.send("STATUS", 200)
                        b.send("TEAM_LEAVE", 200)
                        assert "Orion" in a.read_event()["message"]
                        b.send("TEAM_CREATE Comets", 201)
                        a.send("CHALLENGE_SEND Comets", 200)
                        assert b.read_event()["message"].startswith("CHALLENGE |")
                        assert "Comets Orion 1 0 0 0 1" in a.send("TEAM_LIST UI", 200)
                        b.send("CHALLENGE_ACCEPT Stars", 409)
                        a.send("TEAM_READY 1", 200)
                        b.send("TEAM_READY 1", 200)
                        b.send("CHALLENGE_ACCEPT Stars", 200)
                        assert a.read_event()["message"].startswith("BATTLE_START |")
                        assert a.send("BATTLE_STATUS UI", 200).startswith(
                            "200 BATTLE_STATUS Stars 1 Nova 1000 0 Comets 1 Orion 1000 0 TURN 1 Nova "
                        )
                        a.send("ATTACK Orion CANNON30", 200)
                        assert b.event_matching("BATTLE_HIT |").startswith("BATTLE_HIT |")
                        assert "Orion 800 0" in b.send("BATTLE_STATUS UI", 200)
                        a.send("ATTACK Orion CANNON30", 409)
                        assert "TURN 2 Orion" in b.send("BATTLE_STATUS UI", 200)
                        b.send("BATTLE_PASS", 200)
                        assert "TURN 3 Nova" in a.send("BATTLE_STATUS UI", 200)
                        # No command is sent during the timeout. The poll loop must
                        # advance the turn by itself and notify the waiting browser.
                        b.stream.sock.settimeout(15)
                        assert "BATTLE_TURN 4 Comets Orion" in b.event_matching("BATTLE_TURN 4")
                        assert "TURN 4 Orion" in b.send("BATTLE_STATUS UI", 200)
                        a.send("BATTLE_PASS", 409)
                        b.send("BATTLE_SURRENDER", 200)
                        assert "'Stars' CHIEN THANG!" in a.event_matching("BATTLE_END")
                        assert "'Stars' CHIEN THANG!" in b.event_matching("BATTLE_END")
                        a.send("BATTLE_STATUS UI", 404)
                        # Simulate a browser that lost its LAN link while its
                        # previous gateway event stream is still connected.
                        ticket = a.send("SESSION", 200).split()[2]
                        replacement = BrowserSession(port)
                        try:
                            headers = {"X-Session": replacement.id, "X-Previous-Session": a.id}
                            for _ in range(3):
                                status, line = request(port, "/command", "RESUME " + ticket, headers)
                                assert status == 200
                                if line.startswith("200 SESSION "):
                                    break
                                assert line.startswith("401 ")
                            assert "User: Nova" in replacement.send("STATUS", 200)
                        except BaseException:
                            replacement.close()
                            raise
                        a.close()
                        a = replacement
                        a.send("LOGOUT", 200)
                        a.send("STATUS", 401)
                        b.send("QUIT", 221)
                    finally:
                        a.close()
                        b.close()
                finally:
                    gateway.terminate()
    print("Web gateway smoke tests passed.")


if __name__ == "__main__":
    run()
