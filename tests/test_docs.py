#!/usr/bin/env python3
"""The documents describe the program that is really there: commands, prices, limits and links."""

import re

from harness import ROOT, TestClient, expect, game_server, workspace


def run():
    protocol = (ROOT / "docs/PROTOCOL.md").read_text(encoding="utf-8")

    dispatcher = (ROOT / "src/server/main.c").read_text(encoding="utf-8")
    commands = set(re.findall(r'strcasecmp\(cmd, "([A-Z_]+)"\)', dispatcher)) - {"EXIT"}     # EXIT = QUIT
    assert len(commands) > 40, commands
    missing = sorted(name for name in commands if not re.search(rf"`{name}\b", protocol))
    assert not missing, f"commands not described in docs/PROTOCOL.md: {missing}"

    with workspace() as root, game_server(root) as port:
        prices = expect(TestClient("reader", port), "SHOP_LIST", 200)
    assert prices in protocol, f"the SHOP_LIST example is outdated, the server says:\n{prices}"

    broken = []
    for page in [*ROOT.glob("*.md"), *(ROOT / "docs").rglob("*.md")]:
        for target in re.findall(r"\]\(([^)#\s]+)[^)]*\)", page.read_text(encoding="utf-8")):
            if not re.match(r"[a-z]+:", target) and not (page.parent / target).exists():
                broken.append(f"{page.relative_to(ROOT)}: {target}")
    assert not broken, "links that lead nowhere:\n" + "\n".join(broken)
    print(f"{len(commands)} commands documented, prices and links correct.")


if __name__ == "__main__":
    run()
