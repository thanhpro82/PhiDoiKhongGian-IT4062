#!/usr/bin/env python3
"""docs/DEMO.md works as written: every step of its tables is typed into real clients, in order."""

import queue
import re

from harness import ROOT, SERVER_BIN, CliClient, game_server, workspace

HEADER = "| Bước | Cửa sổ | Gõ | Phải thấy |"
WINDOWS = re.compile(r"T(\d)(?: – T(\d))?")
ANSWERS = {question: answer for _, question, answer in
           (row.split("|") for row in (ROOT / "data/questions.txt").read_text(encoding="utf-8").splitlines()
            if row and not row.startswith("#"))}


def windows(text):
    first, last = WINDOWS.match(text).groups()
    return range(int(first), int(last or first) + 1)


def steps(document):
    in_table = False
    for row in document.splitlines():
        if row == HEADER:
            in_table = True
        elif not row.startswith("|"):
            in_table = False
        elif in_table and not row.startswith("|---"):
            yield [cell.strip() for cell in row.strip("|").split("|")]


def expected(cell, who):
    """[(window, text)]; a prefix like "T4:" says in whose window the next texts appear."""
    found = []
    for prefix, text in re.findall(r"(T\d(?: – T\d)?):|`([^`]+)`", cell):
        if prefix:
            who = windows(prefix)
        else:
            found += [(window, text) for window in who]
    return found


def type_all(client, window, cell):
    if "*đóng hẳn cửa sổ*" in cell:
        client.close()
    for text, enter in re.findall(r"`([^`]+)`|(\*Enter\*)", cell):
        if text == "<đáp án đúng>":
            question = client.wait_for("Cau hoi: ")[-1].split("Cau hoi: ")[1]
            text = ANSWERS[question]
        client.send("" if enter else text.replace("pilotN", f"pilot{window}"))


def forget_output(client):
    while True:
        try:
            client.lines.get_nowait()
        except queue.Empty:
            return


def main():
    document = (ROOT / "docs/DEMO.md").read_text(encoding="utf-8")
    options = re.search(r"^\./server 5500(.*)$", document, re.M)[1].split()
    done = 0
    with workspace("".join(f"pilot{i} 123456 500 1000 0 1 50 0 0 0 0\n" for i in range(1, 7))) as root:
        with game_server(root, ("--services", "random", *options), SERVER_BIN) as port:
            clients = {window: CliClient("127.0.0.1", port) for window in range(1, 8)}
            try:
                for number, who, typed, seen in steps(document):
                    for client in clients.values():
                        forget_output(client)
                    for window in windows(who):
                        if "*mở lại cửa sổ*" in typed:
                            clients[window] = CliClient("127.0.0.1", port)
                        type_all(clients[window], window, typed)
                    for window, text in expected(seen, windows(who)):
                        try:
                            clients[window].wait_for(text.replace("pilotN", f"pilot{window}"))
                        except AssertionError as problem:
                            raise AssertionError(f"step {number}, window T{window}: {problem}") from None
                    done += 1
            finally:
                for client in clients.values():
                    client.close()
    assert done > 40, f"only {done} steps found in DEMO.md"
    print(f"{done} steps of docs/DEMO.md behave as described.")


if __name__ == "__main__":
    main()
