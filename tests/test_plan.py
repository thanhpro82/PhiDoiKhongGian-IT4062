#!/usr/bin/env python3
"""A battle plan travels from one pilot to another: enciphered by VAULT, kept by ARCHIVE, deciphered by VAULT."""

import re

from harness import CliClient, account, game_server, workspace

PLAN = "Rally at sector 7, then strike the zenith!\nLuot 1: pilot2 ban ten lua.\n" * 200


def caesar(text, key):
    def shift(letter):
        first = ord("A" if letter[0].isupper() else "a")
        return chr((ord(letter[0]) - first + key) % 26 + first)
    return re.sub("[A-Za-z]", shift, text)


def open_archive(port, name):
    client = CliClient("127.0.0.1", port)
    client.send("2", name, "pw")
    client.wait_for(f"Dang nhap thanh cong! Xin chao phi cong '{name}'")
    client.send("39")
    return client


def main():
    with workspace(account("ann") + account("bob")) as root, game_server(root, ("--services", "random")) as port:
        (root / "plan.txt").write_text(PLAN, encoding="ascii", newline="")
        ann, bob = open_archive(port, "ann"), open_archive(port, "bob")
        try:
            ann.send("5", root / "plan.txt", "3", "")
            ann.wait_for("201 Da luu shared/ann/plan.txt.enc")
            stored = (root / "data/shared/u_ann/plan.txt.enc").read_bytes().decode()
            assert stored == caesar(PLAN, 3), "the server must keep the plan enciphered"

            bob.send("6", "shared/ann/plan.txt.enc", "3", root / "right.txt")
            bob.wait_for("Da luu")
            assert (root / "right.txt").read_bytes().decode() == PLAN

            bob.send("6", "1", "4", root / "wrong.txt")
            bob.wait_for("Da luu")
            assert (root / "wrong.txt").read_bytes().decode() == caesar(PLAN, -1), "the wrong key must not open the plan"
        finally:
            ann.close()
            bob.close()
        left = [path.name for path in root.rglob("*") if path.suffix == ".part" or path.name.startswith("upload-")]
        assert not left, f"temporary files left: {left}"
    print("Battle plan passed: enciphered on the server, readable only with the right key, no temporary files left.")


if __name__ == "__main__":
    main()
