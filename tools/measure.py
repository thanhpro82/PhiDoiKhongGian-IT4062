#!/usr/bin/env python3
"""Do toc do cua chuong trinh da bien dich (make). Ket qua va dieu kien do nam trong docs/BAO_CAO.md, muc 8.3.

Client va server chay tren cung mot may, nen so do la cua chuong trinh chu khong phai cua mang. Nen chay khi may ranh.

  python3 tools/measure.py          (khoang nua phut)
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from statistics import median
import http.client
import os
import random
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
from archive_tools import FakeGame, Proxy, archive, build_tools, pilot_menu
from harness import (ROOT, TestClient, account, expect, form_squads, game_server, service_port, sign_in, start_match,
                     workspace)
from test_ui import gateway
from test_vault import ENCRYPT, transform, vault


def timed(action):
    start = time.perf_counter()
    action()
    return time.perf_counter() - start


def passwords():
    """PBKDF2 tren bon luong phu: nguoi dang nhap cham, nhung khong ai khac phai cho."""
    with workspace(account("ann")) as root, game_server(root) as port:
        ann, probe = TestClient("ann", port), TestClient("probe", port)

        def login():
            taken = timed(lambda: expect(ann, "LOGIN ann pw", 200))
            expect(ann, "LOGOUT", 200)
            return taken
        alone = median(login() for _ in range(5))

        crowd, done, pings = [TestClient(f"p{i}", port) for i in range(30)], threading.Event(), []

        def ping():
            while not done.is_set():
                pings.append(timed(lambda: expect(probe, "PING", 200)))
                time.sleep(0.005)
        watcher = threading.Thread(target=ping)
        watcher.start()
        with ThreadPoolExecutor(30) as pool:
            slowest = max(pool.map(lambda c: timed(lambda: expect(c, f"REGISTER {c.name} pw", 201)), crowd))
        done.set()
        watcher.join()
    yield "Đăng nhập khi server rảnh (PBKDF2, 600 000 vòng)", f"{alone * 1000:.0f} ms"
    yield "30 người đăng ký cùng một lúc: người cuối cùng xong sau", f"{slowest:.1f} s"
    yield "Trong lúc đó, `PING` của một người khác chậm nhất", f"{max(pings) * 1000:.1f} ms"


def commands():
    """Vong lap poll() mot luong."""
    with workspace("".join(account(f"p{i}", coins=100000) for i in range(256))) as root, game_server(root) as port:
        pilot, = sign_in(port, "p0")
        times = sorted(timed(lambda: pilot.cmd("STATUS")) for _ in range(3000))
        yield "Một lệnh `STATUS`, gửi đi và nhận về: thường gặp / 99 % không quá", \
            f"{times[1500] * 1000:.2f} / {times[2970] * 1000:.2f} ms"
        bought = median(timed(lambda: expect(pilot, "SHOP_BUY AMMO30", 200)) for _ in range(100))
        yield "Một lần mua hàng, ghi lại cả tệp 256 tài khoản", f"{bought * 1000:.1f} ms"

        crowd = [TestClient(f"c{i}", port) for i in range(100)]

        def flood(client):
            """Doc ca khoi roi moi so: tach tung dong bang Python cham hon server nhieu lan."""
            client.sock.sendall(b"PING\n" * 2000)
            expected, answers = b"200 PONG\n" * 2000, b""
            while len(answers) < len(expected):
                answers += client.sock.recv(65536)
            assert answers == expected
        with ThreadPoolExecutor(100) as pool:
            taken = timed(lambda: list(pool.map(flood, crowd)))
        yield "100 client cùng gửi dồn 200 000 lệnh `PING`: số lệnh mỗi giây", f"{200000 / taken:,.0f}".replace(",", " ")


def viewers():
    """Mot phat ban di qua server game, OBSERVER va toi moi nguoi xem."""
    names = [f"v{i}" for i in range(50)]
    with workspace("".join(map(account, ["ann", "bob", *names]))) as root, \
            game_server(root, ("--services", "random", "--first-turn", "challenger")) as port:
        ann, bob = sign_in(port, "ann", "bob")
        observer = service_port(port, "OBSERVER")       # nhan toi da 32 nguoi xem tu mot may
        fans = sign_in(observer, *names[:25]) + sign_in(observer, *names[25:], machine="127.0.0.2")
        squads = ("Red", [ann]), ("Blue", [bob])
        form_squads(*squads)
        start_match(*squads)
        for fan in fans:
            expect(fan, "WATCH ALL", 200)
        delays = []
        for shooter, target in ((ann, "bob"), (bob, "ann")) * 4:
            start = time.perf_counter()
            expect(shooter, f"ATTACK {target} CANNON30", 200)
            for fan in fans:
                fan.wait_note(" HIT ")
            delays.append(time.perf_counter() - start)
    yield "Một phát bắn tới đủ 50 người xem qua OBSERVER sau", f"{median(delays) * 1000:.1f} ms"


def files():
    big = random.Random(1).randbytes(16 << 20)
    speeds = []
    for engine in ("threads", "poll"):
        with vault(engine) as service:
            speeds.append(timed(lambda: transform(service.port, ENCRYPT, "3", big)))
    yield "VAULT mã hóa một tệp 16 MB, gửi đi và nhận về: đa luồng / `poll()`", "{:.2f} / {:.2f} s".format(*speeds)

    with tempfile.TemporaryDirectory() as folder, workspace() as root:
        os.environ["ARCHIVE_TOOLS"] = folder
        build_tools(folder)
        original, copy, game = Path(folder) / "plan.bin", Path(folder) / "copy.bin", FakeGame()
        original.write_bytes(big[:5 << 20])
        speeds = []
        with archive(root, game) as (port, _):
            for loss in (0, 0.01, 0.05):
                with pilot_menu(game.port, Proxy(port, loss).port if loss else port, "ann") as cli:
                    cli.send("2")
                    cli.wait_for("Chon")

                    def send(*typed, answer):
                        cli.send(*typed)
                        cli.wait_for(answer, 60)
                    up = timed(lambda: send("4", original, "", answer="201 Da luu"))
                    down = timed(lambda: send("3", "shared/ann/plan.bin", copy, answer="-> Da luu"))
                assert copy.read_bytes() == original.read_bytes()
                copy.unlink()
                speeds.append(f"{up:.1f} / {down:.1f} s")
    for line, speed in zip(("", ", đường truyền mất 1 % số gói", ", đường truyền mất 5 % số gói"), speeds):
        yield f"ARCHIVE truyền một tệp 5 MB{line}: gửi / nhận", speed


def page():
    """Dung luong trang web: lan dau, va khi mo lai (trinh duyet chi hoi "co gi moi khong")."""
    names = ["", *(path.name for path in (ROOT / "src/client/web").iterdir() if path.name != "index.html")]
    known = {}

    def load(port):
        total, connection = 0, http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        for name in names:
            headers = {"Accept-Encoding": "gzip", "If-None-Match": known.get(name, "")}
            connection.request("GET", "/" + name, headers=headers)
            response = connection.getresponse()
            total += len(response.read()) + len(str(response.headers))
            known[name] = response.getheader("ETag")
        return total / 1024
    with workspace() as root, game_server(root) as game, gateway(game) as (port, _):
        yield "Dung lượng trang web phải tải: lần đầu / mở lại", f"{load(port):.0f} / {load(port):.0f} KB"


if __name__ == "__main__":
    print("| Đo gì | Kết quả |\n|---|---|")
    for group in (passwords, commands, viewers, files, page):
        for what, value in group():
            print(f"| {what} | {value} |", flush=True)
