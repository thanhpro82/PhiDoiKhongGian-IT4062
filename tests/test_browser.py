"""Web interface in a real browser (#12, #14): runs test_browser.mjs, which needs Node 22 and Chrome or Edge."""

import shutil
import subprocess
import sys

from harness import ROOT

node = shutil.which("node")
if not node:
    print("Skipped: Node.js is not installed")
    sys.exit(77)
sys.exit(subprocess.run([node, str(ROOT / "tests/test_browser.mjs"), *sys.argv[1:]]).returncode)
