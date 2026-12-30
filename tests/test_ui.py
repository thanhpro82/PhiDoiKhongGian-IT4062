"""The web gateway play.mjs without a browser: HTTP rules, live events, sessions, texts (#12 - #15)."""

from contextlib import contextmanager
import base64
import gzip
import http.client
import json
import queue
import re
import shutil
import subprocess
import sys
import threading
import time

from harness import (DETERMINISTIC, PASSWORD_LIMIT, ROOT, TestClient, account, expect, form_squads, free_port,
                     game_server, run_parts, sign_in, start_match, stop, workspace)

NODE = shutil.which("node")
SILENCE = 8.0       # the gateway gives up a page that has not answered for this long (SILENCE_MS in play.mjs)


def request(port, path, body=None, headers=None, host="127.0.0.1"):
    connection = http.client.HTTPConnection(host, port, timeout=PASSWORD_LIMIT)
    try:
        connection.request("GET" if body is None else "POST", path, body, headers or {})
        response = connection.getresponse()
        return response.status, response.read().decode()
    finally:
        connection.close()


class Tab:
    """One open page: receives the event stream, answers every heartbeat and numbers its commands."""

    def __init__(self, port, host="127.0.0.1", headers=None, alive=True, source=""):
        self.port, self.host, self.alive, self.serial = port, host, alive, 0
        self.events = queue.Queue()
        self.stream = http.client.HTTPConnection(host, port, timeout=PASSWORD_LIMIT, source_address=(source, 0))
        self.stream.request("GET", "/events", headers=headers or {})
        response = self.stream.getresponse()
        assert response.status == 200, response.status
        threading.Thread(target=self._listen, args=(response,), daemon=True).start()
        self.first = self.next_event()
        self.id = self.first.get("id")

    def _listen(self, response):
        try:
            while line := response.readline():
                if not line.startswith(b"data: "):
                    continue
                event = json.loads(line[6:])
                if "beat" not in event:
                    self.events.put(event)
                elif self.alive:
                    request(self.port, "/alive", "", {"X-Session": self.id}, self.host)
        except (OSError, ValueError, AttributeError, http.client.HTTPException):
            pass
        self.events.put(None)       # the stream has ended

    def next_event(self, timeout=PASSWORD_LIMIT):
        event = self.events.get(timeout=timeout)
        assert event is not None, "the stream ended before the event arrived"
        return event

    def note(self, *fragments):
        while True:
            message = self.next_event().get("message", "")
            if all(fragment in message for fragment in fragments):
                return message

    def ended(self, timeout):
        """Did the gateway end the stream in this time?"""
        deadline = time.monotonic() + timeout
        try:
            while self.events.get(timeout=max(0, deadline - time.monotonic())) is not None:
                pass
            return True
        except queue.Empty:
            return False

    def post(self, body, serial=None, **headers):
        if serial is None:
            self.serial += 1
        headers = {name.replace("_", "-"): value for name, value in headers.items()}
        return request(self.port, "/command", body, {"X-Session": self.id, "X-Command": str(serial or self.serial),
                                                     **headers}, self.host)

    def send(self, body, expected, *fragments, **headers):
        status, line = self.post(body, **headers)
        assert status == 200 and line.startswith(f"{expected} "), (body, status, line)
        assert all(fragment in line for fragment in fragments), (body, line)
        return line

    def close(self):
        self.stream.sock and self.stream.sock.close()
        self.stream.close()


@contextmanager
def gateway(game_port, *options):
    port = free_port()
    process = subprocess.Popen([NODE, str(ROOT / "play.mjs"), *options, "127.0.0.1", str(game_port), str(port)],
                               stdout=subprocess.PIPE, text=True)
    try:
        assert "Space Squadron" in process.stdout.readline()
        yield port, process
    finally:
        stop(process)


def two_tabs(port, *names, host="127.0.0.1"):
    tabs = [Tab(port), Tab(port, host)]
    for tab, name in zip(tabs, names):
        tab.send(f"LOGIN {name} pw", 200)
    return tabs


def http_rules():
    """Only this page may talk to the gateway, and only with commands a player may send."""
    with workspace(account("nova")) as root, game_server(root) as game, gateway(game) as (port, _):
        page = request(port, "/")[1]
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=PASSWORD_LIMIT)
        connection.request("GET", "/")
        answer = connection.getresponse()
        assert "HttpOnly; SameSite=Strict" in answer.headers["Set-Cookie"] and "frame-ancestors 'none'" in answer.headers["Content-Security-Policy"]
        connection.close()
        for name in set(re.findall(r'(?:src|href)="/?([\w.]+)"', page)) | {"protocol.js", "ui.js", "records.js", "art.js"}:
            assert request(port, "/" + name)[0] == 200, name
        for path in ("/?from=chat", "/ui.js?v=2"):      # some programs add a tail to a link that is shared
            assert request(port, path)[0] == 200, path
        for path in ("/data/accounts.txt", "/../data/accounts.txt", "/play.mjs", "/%2e%2e/play.mjs", "/command"):
            assert request(port, path)[0] == 404, path
        assert request(port, "/", headers={"Host": f"untrusted.example:{port}"})[0] == 403
        assert request(port, "/events", headers={"Origin": "https://example.org"})[0] == 403
        assert request(port, "/events", headers={"Sec-Fetch-Site": "cross-site"})[0] == 403

        tab = Tab(port)
        assert request(port, "/command", "PING", {"X-Session": "unknown", "X-Command": "1"})[0] == 409
        for body, status in (("LOGOUT\nQUIT", 400), ("STATUS\0", 400), ("", 400), ("x" * 2047, 413), ("AUTH nova pw", 403),
                             ("WATCH 1", 403), ("TICKET_CHECK " + "0" * 48, 403), ("LEADERBOARD", 403), ("stats nova", 403)):
            assert tab.post(body)[0] == status, body[:30]
        tab.send("LOGIN nova pw", 200)
        tab.send("LEADERBOARD", 200)

        # The browser itself repeats a POST whose connection broke: the second copy must not act again
        coins = tab.send("SHOP_LIST", 200)
        assert "AMMO30" in coins
        assert tab.post("STATUS", serial=tab.serial)[0] == 409
        assert tab.post("STATUS", serial=tab.serial - 1)[0] == 409
        tab.send("TEAM_CREATE Red\u2028Blue".encode(), 201, "Red\u2028Blue")
        tab.send("LOGOUT", 200)
        assert tab.post("LEADERBOARD")[0] == 403
        tab.close()
        print("[PASS] Files, hosts, origins, commands of the services and repeated commands")


def options():
    """Mistyped options are explained; at port 80 an address has no port number."""
    for wrong in (["--help"], ["--wan"], ["5500", "--lan", "-v"], ["127.0.0.1", "5500", "8080", "9"], ["5500", "0"]):
        done = subprocess.run([NODE, str(ROOT / "play.mjs"), *wrong], capture_output=True, text=True, timeout=30)
        assert done.returncode == 1 and done.stderr.startswith("Usage: node play.mjs"), (wrong, done)
    process = subprocess.Popen([NODE, str(ROOT / "play.mjs"), "127.0.0.1", str(free_port()), "80"],
                               stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    try:
        line = process.stdout.readline()
        if line:
            assert "http://127.0.0.1 |" in line, line
            for host in ("127.0.0.1", "localhost"):
                assert request(80, "/", headers={"Host": host})[0] == 200, host
            assert request(80, "/", headers={"Host": "untrusted.example"})[0] == 403
    finally:
        stop(process)
    print("[PASS] Wrong options" + (", port 80" if line else "; port 80 is not free on this computer"))


def crowd():
    """One address gets at most half of the connections of the gateway."""
    with workspace() as root, game_server(root) as game, gateway(game) as (port, _):
        def visit(address):
            connection = http.client.HTTPConnection("127.0.0.1", port, PASSWORD_LIMIT, source_address=(address, 0))
            connection.request("GET", "/ui.js")
            connection.getresponse().read()
            return connection       # stays open

        greedy = [visit("127.0.0.1") for _ in range(300)]
        try:
            visit("127.0.0.1")
            raise AssertionError("one address holds more than 300 connections")
        except (OSError, http.client.HTTPException):
            pass
        visit("127.0.0.2").close()
        for connection in greedy:
            connection.close()
        deadline = time.monotonic() + 5
        while True:
            try:
                visit("127.0.0.1").close()
                break
            except (OSError, http.client.HTTPException):
                assert time.monotonic() < deadline, "the address stays shut out after its connections have ended"
                time.sleep(0.05)
        print("[PASS] An address with 300 open connections gets no more, others still do")


def slow_links():
    """Everything the page needs is small, and a reload in the middle of a match only asks whether something changed."""
    with workspace() as root, game_server(root) as game, gateway(game) as (port, _):
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=PASSWORD_LIMIT)

        def fetch(name, **headers):
            connection.request("GET", name, headers={key.replace("_", "-"): value for key, value in headers.items()})
            answer = connection.getresponse()
            return answer, answer.read()

        first = 0
        for path in sorted((ROOT / "src/client/web").iterdir()):
            answer, body = fetch("/" + path.name, Accept_Encoding="gzip, deflate")
            first += len(body)
            zipped = answer.headers["Content-Encoding"] == "gzip"
            assert answer.status == 200 and zipped == (path.suffix != ".webp"), (path.name, answer.status, zipped)
            assert (gzip.decompress(body) if zipped else body) == path.read_bytes(), path.name
            assert fetch("/" + path.name)[1] == path.read_bytes(), path.name    # a browser that cannot unpack
            again, nothing = fetch("/" + path.name, If_None_Match=answer.headers["ETag"])
            assert again.status == 304 and not nothing, (path.name, again.status)
            assert fetch("/" + path.name, If_None_Match='"older"')[0].status == 200, path.name
        assert first < 220_000, first
        # Opening a new connection while the picture fills a slow line takes so long that the page counts as gone
        assert answer.headers["Keep-Alive"] == "timeout=30", answer.headers["Keep-Alive"]
        connection.close()
        print(f"[PASS] The first visit takes {first // 1000} KB, a reload almost nothing")


def battle():
    """Two pages play one match; the clock of the server ends a turn without any command."""
    with workspace(account("nova") + account("orion")) as root:
        with game_server(root, (*DETERMINISTIC, "--turn-seconds", "5")) as game, gateway(game) as (port, _):
            a, b = two_tabs(port, "nova", "orion")
            a.send("TEAM_CREATE Stars", 201)
            a.send("TEAM_INVITE orion", 200)
            b.note("TEAM_ACCEPT_INVITE Stars")
            b.send("TEAM_LIST UI", 200, "Stars nova 1 0 1 0 0")
            b.send("TEAM_ACCEPT_INVITE Stars", 200)
            a.note("orion")
            b.send("TEAM_LEAVE", 200)
            b.send("TEAM_CREATE Comets", 201)
            a.send("CHALLENGE_SEND Comets", 200)
            b.note("CHALLENGE |")
            b.send("CHALLENGE_ACCEPT Stars", 409)
            a.send("TEAM_READY 1", 200)
            b.send("TEAM_READY 1", 200)
            b.send("CHALLENGE_ACCEPT Stars", 200)
            a.note("BATTLE_START |")                    # the squad that accepts reads it in the answer
            for tab in (a, b):
                tab.note("BATTLE_TURN 1 Stars nova")
            a.send("ATTACK orion CANNON30 1", 200)
            b.note("BATTLE_HIT |")
            a.send("ATTACK orion CANNON30 2", 409)
            b.send("BATTLE_STATUS UI", 200, "orion 800 0", "TURN 2 orion")
            b.send("DEFEND 2", 200)
            a.note("BATTLE_DEFEND 2 orion 400")
            a.send("BATTLE_PASS 2", 409)                # a click that comes too late
            for tab in (a, b):
                tab.note("BATTLE_TIMEOUT 3 nova")       # nobody sent anything
                tab.note("BATTLE_TURN 4 Comets orion")
            b.send("BATTLE_SURRENDER", 200)
            for tab in (a, b):
                tab.note("BATTLE_RESULT 1 ", " SURRENDER Stars ")
            a.close()
            b.close()
            print("[PASS] Squads, readiness, turns, shield, timeout and result reach both pages")


def sessions():
    """Reload, dead pages, too many tabs."""
    with workspace(account("nova") + account("orion")) as root, game_server(root) as game, gateway(game) as (port, _):
        a, b = two_tabs(port, "nova", "orion")
        # The old event stream still looks alive to the gateway when the page returns
        ticket = a.send("SESSION", 200).split()[2]
        page = Tab(port)
        page.send("RESUME " + ticket, 200, "SESSION", X_Previous_Session=a.id)
        # The answer got lost on its way: until the page sends a command, the old ticket has to work once more
        time.sleep(2.5)
        lost, page = page, Tab(port)
        page.send("RESUME " + ticket, 200, "SESSION", X_Previous_Session=lost.id)
        page.send("STATUS", 200, "User: nova")
        assert a.ended(3)
        page.send("LOGOUT", 200)
        page.send("STATUS", 401)

        silent = Tab(port, alive=False)
        started = time.monotonic()
        assert silent.ended(2 * SILENCE) and time.monotonic() - started > SILENCE / 2, "a dead page keeps its connection"
        b.send("STATUS", 200, "User: orion")            # a page that answers the heartbeat stays

        cookie = {"Cookie": "browser=one-browser"}
        tabs = [Tab(port, headers=cookie) for _ in range(5)]
        assert all(tab.id for tab in tabs)
        assert Tab(port, headers=cookie).first == {"full": True}
        assert Tab(port, headers={"Cookie": "browser=other"}).id
        for tab in (page, b, *tabs):
            tab.close()

        # There are 100 places, 50 for one address. A new page gets the place of the oldest that has not signed in.
        pilot = Tab(port)
        pilot.send("LOGIN nova pw", 200)
        near = [Tab(port) for _ in range(49)]
        far = [Tab(port, source="127.0.0.2") for _ in range(50)]
        assert Tab(port).id and near[0].ended(5)
        assert Tab(port, source="127.0.0.2").id and far[0].ended(5)
        assert Tab(port, source="127.0.0.3").id and near[1].ended(5) and not far[1].ended(0.5)
        pilot.send("STATUS", 200, "User: nova")
        print("[PASS] Take-over after a reload, silent pages, five tabs per browser, a hundred pages")


def local_network():
    """--lan accepts the addresses of this computer; without it only the computer itself may connect."""
    with workspace(account("nova") + account("orion")) as root, game_server(root) as game:
        with gateway(game, "--lan") as (port, process):
            share = process.stdout.readline()
            assert share.startswith(("Share: http://", "LAN/VPN mode:")), share
            if not share.startswith("Share:"):
                print("[PASS] --lan starts; this computer has no network address to try")
                return
            address = re.search(r"http://([\d.]+):", share)[1]
            assert request(port, "/", headers={"Host": f"untrusted.example:{port}"})[0] == 403
            a, b = two_tabs(port, "nova", "orion", host=address)
            a.send("TEAM_CREATE Stars", 201)
            a.send("TEAM_INVITE orion", 200)
            b.note("TEAM_ACCEPT_INVITE Stars")
            a.close()
            b.close()
        with gateway(game) as (port, _):
            assert request(port, "/", headers={"Host": f"{address}:{port}"})[0] == 403
            try:
                request(port, "/", host=address)
                raise AssertionError("reachable from the network without --lan")
            except OSError:
                pass
        print("[PASS] --lan serves the address it prints, and nothing is open without it")


def in_page(expression, data):
    """The value of a JavaScript expression that uses `data` and the functions of protocol.js."""
    # As a data URL: older versions of Node take a .js file outside a package for CommonJS
    module = base64.b64encode((ROOT / "src/client/web/protocol.js").read_bytes()).decode()
    script = f"""
        import * as page from "data:text/javascript;base64,{module}";
        let input = '';
        for await (const chunk of process.stdin) input += chunk;
        const data = JSON.parse(input);
        console.log(JSON.stringify({expression}));"""
    done = subprocess.run([NODE, "--input-type=module", "-e", script], input=json.dumps(data), capture_output=True,
                          text=True, encoding="utf-8", timeout=30)
    assert done.returncode == 0, done.stderr
    return json.loads(done.stdout)


def texts():
    """Every refusal and every notice for people in the source of the server has an English sentence in the page."""
    refusals, notices, reasons = set(), set(), set()
    for source in sorted((ROOT / "src/server").glob("*.c")):
        code = re.sub(r'"\s*\n\s*"', "", source.read_text(encoding="utf-8"))        # strings split over two lines
        # A final %s stands for " Con cho: ...", the pilots who are not ready, which the page translates one by one
        refusals |= {text.removesuffix("%s") for text in re.findall(r'"(?:4\d\d|50\d) (.*?)\\n', code)}
        notices |= set(re.findall(r'"210 (.*?)\\n', code))
        reasons |= set(re.findall(r'"(da (?:het han|bi huy|vao tran|giai tan)[^"%\\]*)"', code))
    for text in [text for text in notices if text.endswith(" %s.")]:        # an offer that is over, and why
        notices.remove(text)
        notices |= {f"{text[:-3]}{reason}." for reason in reasons if ("bi huy" in text) != reason.startswith(("da het", "da bi"))}
    # What happens in a battle and in the lobby is shown by the page itself; "%s" alone is the name of such an event
    notices = {text.replace(") %s doi", ") thach dau doi") for text in notices
               if not re.match(r"%s|FEED|LOBBY|BATTLE(?!_START)", text)}
    assert len(refusals) > 100 and len(notices) > 15, (len(refusals), len(notices))
    for table, texts in (("errors", refusals), ("notices", notices)):
        samples = [re.sub(r"%l*[du]", "7", text.replace("%s", "Ann")) for text in sorted(texts)]
        missing = in_page(f"data.filter(text => !page.translate(page.{table}, text))", samples)
        assert not missing, f"not in `{table}`:\n" + "\n".join(missing)
    print(f"[PASS] {len(refusals)} refusals and {len(notices)} notices of the server have an English text")


def rewards():
    """The page works out the reward from the damage. It has to be what the server really paid."""
    accounts = (account("ann", missiles=1) + account("bob", hp=150) + account("cat") + account("dan", hp=101) +
                account("eve", armor=500))
    with workspace(accounts) as root, game_server(root) as port:
        ann, bob, cat, dan, eve = sign_in(port, "ann", "bob", "cat", "dan", "eve")
        balance, paid = [0], []

        def match(winners, losers, *orders):
            squads = ("Winners", winners), ("Losers", losers)
            form_squads(*squads)
            start_match(*squads)
            for pilot, order in orders:
                expect(pilot, order, 200)
            balance.append(int(re.search(r"Coins: (\d+)", expect(ann, "STATUS", 200))[1]))
            paid.append(balance[-1] - balance[-2])
            for pilot in winners + losers:
                expect(pilot, "TEAM_LEAVE", 200)

        gun, wait = (ann, "ATTACK eve CANNON30"), (eve, "BATTLE_PASS")
        match([ann, cat], [bob, dan], (ann, "ATTACK bob CANNON30"), (dan, "BATTLE_PASS"), (cat, "ATTACK dan CANNON30"))
        match([ann], [eve], (ann, "ATTACK eve MISSILE"), wait, gun, wait, gun, wait, gun)
        match([ann], [cat], (cat, "BATTLE_SURRENDER"))
        assert paid == [125, 1000, 0], paid     # (150 + 101) / 2, then 1500 with a limit of 1000, then no damage at all
        shown = in_page("""page.parseHistory(data.history).map(
            record => page.rewardFor(record, page.parseShop(data.shop).REWARD_WIN.cost))""",
                        {"history": expect(ann, "HISTORY 3", 200)[4:], "shop": expect(ann, "SHOP_LIST", 200)[4:]})
        assert shown == paid[::-1], (shown, paid)
    print("[PASS] The page shows the reward that the server pays")


def clean_checkout():
    """`node play.mjs` in a fresh copy of the repository builds the server and serves the game."""
    if not (shutil.which("gcc") or shutil.which("C:/msys64/ucrt64/bin/gcc.exe")):
        print("[SKIP] no gcc on this computer")
        return
    with workspace(account("nova")) as root:
        for folder in ("common", "src"):
            shutil.copytree(ROOT / folder, root / folder, ignore=shutil.ignore_patterns("*.o", "*.obj"))
        shutil.copyfile(ROOT / "play.mjs", root / "play.mjs")
        game, web = free_port(), free_port()
        process = subprocess.Popen([NODE, str(root / "play.mjs"), str(game), str(web)], stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, text=True)
        try:
            line = process.stdout.readline()
            assert "Space Squadron" in line, process.stderr.read()
            Tab(web).send("LOGIN nova pw", 200)
            expect(TestClient("cli", game), "STATUS", 401)
        finally:
            stop(process)
        deadline = time.monotonic() + 5         # its game server ends with it (Windows frees the files a moment later)
        while time.monotonic() < deadline:
            try:
                TestClient("late", game).close()
                time.sleep(0.05)
            except OSError:
                break
        else:
            raise AssertionError("the game server outlived play.mjs")
        time.sleep(0.3)
    print("[PASS] A fresh copy builds itself, plays, and stops its server with Ctrl+C")


if __name__ == "__main__":
    if not NODE:
        print("Node.js is not installed")
        sys.exit(77)
    run_parts(__file__, {part.__name__: part for part in (
        http_rules, options, crowd, slow_links, battle, sessions, local_network, texts, rewards, clean_checkout)},
              "Web gateway tests passed.")
