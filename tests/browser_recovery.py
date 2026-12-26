"""Optional Chromium smoke test. Requires Python Playwright and Chromium."""
from contextlib import contextmanager
from pathlib import Path
import socket
import subprocess
from tempfile import TemporaryDirectory

from playwright.sync_api import sync_playwright
from test_battle import game_server, expect
from test_team import TestClient

ROOT = Path(__file__).resolve().parents[1]


@contextmanager
def gateway(tcp, port):
    with subprocess.Popen(["node", str(ROOT / "play.mjs"), "127.0.0.1", str(tcp), str(port)],
                          stdout=subprocess.PIPE) as proc:
        try:
            assert b"Space Squadron" in proc.stdout.readline()
            yield
        finally:
            proc.terminate()


def run():
    with TemporaryDirectory() as folder, sync_playwright() as pw:
        root = Path(folder)
        (root / "data").mkdir()
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        with game_server(root) as tcp:
            rival = TestClient("rival", tcp)
            expect(rival, "REGISTER rival pw", 201)
            expect(rival, "LOGIN rival pw", 200)
            expect(rival, "TEAM_CREATE Rivals", 201)
            expect(rival, "TEAM_READY 1", 200)
            browser = pw.chromium.launch()
            page = browser.new_page()
            page.set_default_timeout(12000)
            page.on("pageerror", lambda error: print(error))

            def click(key):
                page.locator(f'[data-action="{key}"]').first.click()

            with gateway(tcp, port):
                page.goto(f"http://127.0.0.1:{port}", wait_until="domcontentloaded")
                page.wait_for_selector("#account button[type=submit]:enabled")
                click("register")
                page.fill('[name="username"]', "nova")
                page.fill('[name="password"]', "secret")
                page.click("#account button[type=submit]")
                page.click('nav [data-value="squad"]')
                click("create")
                page.fill("#name input", "Stars")
                page.click("#name button")
                click("ready")
                page.wait_for_selector('[data-action="unready"]')
                page.click('nav [data-value="battle"]')
                click("challenge")
                page.get_by_text("Sent", exact=True).first.wait_for()
                expect(rival, "CHALLENGE_ACCEPT Stars", 200)
                page.wait_for_selector(".arena")
            page.wait_for_selector('body[data-screen="entry"]')
            with gateway(tcp, port):
                page.wait_for_selector(".arena")
                expect(rival, "BATTLE_STATUS", 200, "nova[HP 1000/1000, Armor 0]")
                print("Browser automatically restored the live battle.")
            browser.close()
            rival.close()


if __name__ == "__main__":
    run()
