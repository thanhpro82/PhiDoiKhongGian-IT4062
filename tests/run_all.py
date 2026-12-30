#!/usr/bin/env python3
"""
Run the test suites side by side; only the one with the browser runs alone, at the end.

Usage (from the repository root):
    make test                               # build + run everything
    python3 tests/run_all.py                # Linux / macOS, after `make all server_fast`
    python  tests/run_all.py                # Windows
    python3 tests/run_all.py test_combat    # only some suites
    python3 tests/run_all.py --save-logs    # also replace the logs of this system in docs/test-logs/

Each suite starts its own servers on free ports with disposable data, so they do not disturb each other.
A suite that cannot run here (for example without Chrome) exits with code 77 and is reported as SKIPPED.
"""

from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import datetime
from pathlib import Path
import platform
import subprocess
import sys
import time

from harness import CORES, SLOWDOWN

ROOT = Path(__file__).resolve().parents[1]
TESTS = ROOT / "tests"
LOG_DIR = ROOT / "docs" / "test-logs"
SKIPPED = 77

# The longest suites first: they decide how long the whole run takes
SUITES = [
    ("test_e2e.py", "End-to-end integration, network robustness (#4)"),
    ("test_ui.py", "Web gateway, LAN mode and timed battle turns"),
    ("test_expiry.py", "Server timers with short limits (#13, #15, #16)"),
    ("test_battle.py", "Challenge and battle (#9, #10)"),
    ("test_sessions.py", "Accounts, sessions and lobby (#15-#17)"),
    ("test_recovery.py", "Lost connections and parallel sign-in (#15, #16)"),
    ("test_combat.py", "Defence, first mover, clock, battle log, live feed (#18)"),
    ("test_records.py", "Statistics, leaderboards, results, rematch (#19, #20)"),
    ("test_economy.py", "Chests and shop (#7, #8)"),
    ("test_client.py", "CLI client: menus, tables, automatic reconnection (#4, #15, HW8.1)"),
    ("test_team.py", "Team module (#5, #6)"),
    ("test_monkey.py", "Random play checked by an independent model"),
    ("test_docs.py", "The documents match the program"),
    ("test_demo.py", "The demo script, typed step by step"),
    ("test_services.py", "The five services start and end with the game server"),
    ("test_portal.py", "PORTAL service: fork per visitor, login windows (HW5.1, HW6.2)"),
    ("test_observer.py", "OBSERVER service: live viewers with select (HW7.2)"),
    ("test_vault.py", "VAULT service: Caesar cipher over Opcode/Length/Payload (HW6.1, HW7.1)"),
    ("test_beacon.py", "BEACON service: names and discovery over UDP (HW8.2)"),
    ("test_archive.py", "ARCHIVE service: reliable file transfer over UDP (HW5.2)"),
    ("test_plan.py", "A battle plan through VAULT and ARCHIVE, between two pilots"),
    ("test_lan.py", "Two computers simulated with network namespaces (#15)"),
    ("test_browser.py", "Web interface in a real browser (#12, #14)"),
]
# Ten pages of Chrome need the whole computer: a page that gets no processor time for 8 s is taken for a closed one
ALONE = "test_browser.py"


def run_suite(script):
    start = time.monotonic()
    try:
        proc = subprocess.run([sys.executable, "-X", "utf8", str(TESTS / script)], cwd=TESTS, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                              timeout=600 * SLOWDOWN)
        code, output = proc.returncode, proc.stdout
    except subprocess.TimeoutExpired as error:
        partial = error.stdout or ""
        code, output = 1, (partial if isinstance(partial, str) else partial.decode("utf-8", "replace")) + "\nTIMEOUT"
    status = "PASSED" if code == 0 else "SKIPPED" if code == SKIPPED else f"FAILED (exit {code})"
    return status, time.monotonic() - start, output


def main():
    save_logs = "--save-logs" in sys.argv
    chosen = [name.removesuffix(".py") for name in sys.argv[1:] if name != "--save-logs"]
    suites = [(script, title) for script, title in SUITES if not chosen or script.removesuffix(".py") in chosen]
    if len(suites) < len(chosen):
        sys.exit("Unknown suite. Available: " + ", ".join(script for script, _ in SUITES))
    system = platform.system().lower() or "unknown"
    header = (f"# Run at {datetime.now().isoformat(timespec='seconds')} on "
              f"{platform.system()} {platform.release()} ({platform.machine()}), Python {platform.python_version()}\n")
    if save_logs:
        LOG_DIR.mkdir(parents=True, exist_ok=True)

    started, results = time.monotonic(), {}
    for alone in (False, True):
        with ThreadPoolExecutor(max(1, min(8, CORES // 2))) as pool:
            jobs = {pool.submit(run_suite, script): (script, title) for script, title in suites
                    if (script == ALONE) == alone}
            for job in as_completed(jobs):
                script, title = jobs[job]
                status, elapsed, output = results[script] = job.result()
                print(f"{status:16} {elapsed:6.1f}s  {script:20} {title}", flush=True)
                if save_logs:
                    log = LOG_DIR / f"{Path(script).stem}.{system}.log"
                    log.write_text(f"{header}# Suite: {title}\n# Result: {status} in {elapsed:.1f}s\n\n{output}",
                                   encoding="utf-8", newline="\n")

    failed = [script for script, _ in suites if results[script][0].startswith("FAILED")]
    for script in failed:
        print(f"\n=== {script}\n{results[script][2].rstrip()}")
    skipped = [script for script, _ in suites if results[script][0] == "SKIPPED"]
    for script in skipped:
        print(f"{script} was skipped: {(results[script][2].strip().splitlines() or ['no reason given'])[-1]}")
    print(f"\n{len(suites) - len(failed) - len(skipped)} passed, {len(failed)} failed, {len(skipped)} skipped "
          f"in {time.monotonic() - started:.0f}s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
