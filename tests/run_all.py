#!/usr/bin/env python3
"""
Run every test suite and save its output under docs/test-logs/.

Usage (from the repository root, after `make`):
    python3 tests/run_all.py            # Linux / macOS
    python  tests/run_all.py            # Windows
    make test                           # build + run everything
"""

from datetime import datetime
from pathlib import Path
import platform
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
TESTS = ROOT / "tests"
LOG_DIR = ROOT / "docs" / "test-logs"

SUITES = [
    ("test_sessions.py", "Accounts, sessions and lobby (#15-17)"),
    ("test_team.py", "Team module (issues #5, #6)"),
    ("test_economy.py", "Chest & shop (issues #7, #8)"),
    ("test_battle.py", "Challenge & battle (issues #9, #10)"),
    ("test_client.py", "CLI client smoke test (issue #4)"),
    ("test_e2e.py", "End-to-end integration (issue #4)"),
    ("test_ui.py", "Web gateway, LAN mode and timed battle turns"),
]


def main():
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    system = platform.system().lower() or "unknown"
    header = (f"# Run at {datetime.now().isoformat(timespec='seconds')} on "
              f"{platform.system()} {platform.release()} ({platform.machine()}), "
              f"Python {platform.python_version()}\n")
    failed = []
    for script, title in SUITES:
        print(f"=== {title}: {script}")
        start = time.monotonic()
        proc = subprocess.run([sys.executable, str(TESTS / script)], cwd=TESTS,
                              capture_output=True, text=True, timeout=300)
        elapsed = time.monotonic() - start
        output = proc.stdout + (("\n--- stderr ---\n" + proc.stderr) if proc.stderr.strip() else "")
        status = "PASSED" if proc.returncode == 0 else f"FAILED (exit {proc.returncode})"
        log = LOG_DIR / f"{Path(script).stem}.{system}.log"
        log.write_text(f"{header}# Suite: {title}\n# Result: {status} in {elapsed:.1f}s\n\n{output}",
                       encoding="utf-8")
        print(output.rstrip())
        print(f"=== {status} in {elapsed:.1f}s -> {log.relative_to(ROOT)}\n")
        if proc.returncode != 0:
            failed.append(script)

    if failed:
        print("FAILED SUITES: " + ", ".join(failed))
        return 1
    print(f"ALL {len(SUITES)} TEST SUITES PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
