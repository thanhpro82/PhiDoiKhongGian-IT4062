#!/usr/bin/env python3
"""Random play: many pilots do sensible and senseless things at once, an independent model checks the server.

Pilots send random commands, several at a time, vanish and come back. A spectator follows every match through the live
feed and recomputes shields, armor, HP, damage, turns and winners with the rules written down in docs/PROTOCOL.md.
At the end the money of every pilot, the history file and the statistics must add up to the last coin and point.

  python3 tests/test_monkey.py [seconds] [seed]
"""

from collections import Counter, defaultdict
import random
import re
import select
import sys
import time

from harness import (FAST_SERVER_BIN, ROOT, TestClient, account, expect, form_squads, game_server, run_parts, sign_in,
                     workspace)

SECONDS = 12.0
PACE = 0.02             # longest pause of a pilot between two thoughts
PILOTS = [f"p{i:02}" for i in range(24)]
SQUADS = {f"T{i}": i // 4 + 1 for i in range(12)}      # name and size at the start: four squads of one, two and three
START_COINS = 50000
DAMAGE = {"CANNON30": {200}, "LASER": {400, 500, 600}, "MISSILE": {950}}
ACTIONS = {"HIT", "DEFEND", "PASS", "TIMEOUT", "SKIP"}
ANSWERS = {question: answer for tier, question, answer in
           (row.split("|") for row in (ROOT / "data/questions.txt").read_text(encoding="utf-8").splitlines()
            if row and not row.startswith("#"))}


class Bot:
    """One pilot at one connection; knows only what the server told it."""

    def __init__(self, name, client, rng):
        self.name, self.client, self.rng = name, client, rng
        client.sock.setblocking(False)
        self.waiting = []               # commands without an answer yet
        self.ticket = self.offer = self.challenger = self.question = None
        self.refused = False            # the server did not give the seat back yet
        self.turn = 0                   # number of the current turn if it is mine
        self.rest = 0                   # no new thought before this time
        self.enemies = []
        self.spent = self.earned = self.resumed = 0

    def come_back(self, ticket):
        """Ask for the old seat, or sign in again. Like every other command it does not make the others wait."""
        self.ticket, self.refused = ticket, False
        self.send(f"RESUME {ticket}" if ticket else f"LOGIN {self.name} pw")

    def send(self, *commands):
        self.waiting += commands
        self.client.sock.sendall("".join(command + "\n" for command in commands).encode())

    def think(self, teams):
        rng, mate, squad = self.rng, self.rng.choice(PILOTS), self.rng.choice(teams)
        if self.refused:
            return self.come_back(self.ticket)
        if self.question:
            answer, self.question = self.question, None
            return self.send(f"CHEST_ANSWER {answer if rng.random() < .8 else 'nonsense'}")
        if self.turn and rng.random() < .8:
            turn = rng.choice(["", f" {self.turn}", f" {self.turn}", f" {self.turn - 1}"])
            target = rng.choice(self.enemies or PILOTS)
            weapon = rng.choice(["CANNON30", "LASER", "LASER", "MISSILE"])
            action = rng.choices([f"ATTACK {target} {weapon}", f"FIRE {rng.choice('CLM')}{rng.randint(1, 3)}", "DEFEND",
                                  "BATTLE_PASS"], [10, 4, 4, 1])[0]
            # Twice the same command in one packet: only one of them may act
            return self.send(*[action + turn] * rng.choice([1, 1, 2]), "BATTLE_STATUS UI")
        if self.offer and rng.random() < .3:
            offer, self.offer = self.offer, None
            return self.send(offer)
        if self.challenger and rng.random() < .5:
            squad, self.challenger = self.challenger, None
            return self.send(rng.choice(["CHALLENGE_ACCEPT", "CHALLENGE_ACCEPT", "CHALLENGE_DECLINE"]) + f" {squad}")
        self.send(*rng.choices(
            ["TEAM_READY 1", f"CHALLENGE_SEND {squad}", "REMATCH", f"TEAM_CREATE {squad}", f"TEAM_INVITE {mate}",
             f"TEAM_ACCEPT_INVITE {squad}", f"TEAM_REQUEST {squad}", f"TEAM_APPROVE {mate}", "TEAM_READY 0", "TEAM_LEAVE",
             f"TEAM_KICK {mate}", f"CHEST_OPEN {rng.choice(['BRONZE', 'SILVER', 'GOLD'])}", "SHIP_REPAIR 1000",
             f"SHOP_BUY {rng.choice(['AMMO30', 'LASER', 'POWER', 'MISSILE', 'ARMOR_BASIC', 'ARMOR_REINFORCED'])}",
             "STATUS", "TEAM_INFO", "TEAM_LIST UI", "BATTLE_STATUS UI", "BATTLE_LOG", "SESSION", "SHOP_LIST",
             f"STATS {mate}", "LEADERBOARD RATE", "HISTORY 16 *", f"ATTACK {mate} LASER", "DEFEND", "BATTLE_PASS 7",
             "BATTLE_SURRENDER", "x" * rng.randint(1, 3000), "\u00e9\u1ec7 \t| ;", "WATCH 0", "TICKET"],
            [30, 25, 12, 8, 6, 2, 4, 2, 1, .2, .1, 6, 12, 8, 3, 2, 2, 2, 2, 6, 1, 1, 1, 1, 1, 1, 1, .3, .5, .5, .5, .5],
            k=rng.choice([1, 1, 1, 2, 5])))

    def hear(self, line):
        if line.startswith("210 "):
            words = line.split()
            if words[1] == "BATTLE_TURN":
                self.turn = int(words[2]) if words[4] == self.name else 0
            elif found := re.search(r"Dung lenh: (TEAM_ACCEPT_INVITE|TEAM_APPROVE) (\S+)", line):
                self.offer = f"{found[1]} {found[2]}"
            elif words[1] == "CHALLENGE" and (found := re.search(r"CHALLENGE_ACCEPT (\S+)", line)):
                self.challenger = found[1]
            elif words[1] in ("BATTLE_END", "BATTLE_RESULT"):
                self.turn, self.enemies = 0, []
            return
        command = self.waiting.pop(0)
        assert re.match(r"(200|201|400|401|403|404|409|429 Ban (dang gui|ra vao)) ", line), \
            f"{self.name}: {command[:60]!r} -> {line!r}"
        verb = command.split(" ", 1)[0]
        if verb == "RESUME" and line.startswith("401"):
            self.come_back(None)
        elif verb == "RESUME" and not line.startswith("200"):
            self.refused = True         # 409: the old connection still counts, 429: too many invitations or returns
        elif verb == "LOGIN":
            assert line.startswith("200"), line
        elif verb in ("SESSION", "RESUME") and line.startswith("200"):
            self.ticket = line.split()[2]
            self.resumed += verb == "RESUME"
        elif verb == "CHEST_OPEN" and line.startswith("200"):
            self.question = ANSWERS[line.split("|", 3)[3]]
        elif verb == "CHEST_ANSWER" and (gain := re.search(r"\+(\d+) coin", line)):
            self.earned += int(gain[1])
        elif verb in ("SHOP_BUY", "SHIP_REPAIR") and (cost := re.search(r"gia (\d+) coin", line)):
            self.spent += int(cost[1])
        elif verb == "BATTLE_STATUS" and line.startswith("200"):
            a, b, *_ = parse_state(line.split()[2:])
            self.enemies = [name for name in (b if self.name in a else a)]
        elif verb == "STATUS":
            hp, armor, coins = (int(re.search(rf"{key}: (\d+)", line)[1]) for key in ("HP", "Armor", "Coins"))
            assert hp <= 1000 and armor <= 3000 and coins >= 0, line

    def receive(self):
        chunk = self.client.sock.recv(65536)
        assert chunk, f"{self.name} was disconnected while waiting for {self.waiting!r}"
        *lines, self.client.buf = (self.client.buf + chunk).split(b"\n")
        for line in lines:
            self.hear(line.decode())


def parse_state(words):
    """Fields of BATTLE_STATUS UI / FEED STATE -> ({pilot: [hp, armor]} of both squads, match id, shields, turn, pilot)."""
    squads, at = [], 0
    for _ in range(2):
        count = int(words[at + 1])
        rows = [words[at + 2 + 3 * i:at + 5 + 3 * i] for i in range(count)]
        squads.append({name: [int(hp), int(armor)] for name, hp, armor in rows})
        at += 2 + 3 * count
    assert words[at] == "TURN" and words[at + 4] == "MATCH" and words[at + 7] == "SHIELDS", words
    shields = words[at + 9:at + 9 + 2 * int(words[at + 8])]
    return *squads, words[at + 5], dict(zip(shields[::2], map(int, shields[1::2]))), int(words[at + 1]), words[at + 2]


class MatchModel:
    """Recomputes one match from its events alone."""

    def __init__(self, a, b):
        self.sides, self.ships = (a, b), {**a, **b}
        self.order = [list(a), list(b)]         # the pilots of each squad, whoever moves next stands first
        self.size, self.shields, self.damage = len(a), defaultdict(int), defaultdict(int)
        self.turn, self.pilot, self.acted, self.last_defence = 1, None, False, {}
        self.turns_of = defaultdict(int)
        assert len(a) == len(b) and all(hp > 0 for hp, _ in self.ships.values()), self.ships

    def side(self, pilot):
        return 0 if pilot in self.sides[0] else 1

    def next_turn(self, number, pilot):
        if number > 1:
            assert number == self.turn + 1 and self.acted, f"turn {number} after {self.turn}, acted: {self.acted}"
            assert self.side(pilot) != self.side(self.pilot), "the same squad twice in a row"
        # Every living pilot in his turn, with or without a connection: nobody moves for somebody else
        order = self.order[self.side(pilot)]
        assert pilot == next(name for name in order if self.ships[name][0] > 0), f"{pilot} moves, order {order}, {self.ships}"
        while order[-1] != pilot:
            order.append(order.pop(0))
        self.turn, self.pilot, self.acted = number, pilot, False
        self.turns_of[pilot] += 1
        self.shields[pilot] = 0

    def event(self, words):
        turn, _, kind, actor, *rest = words
        if kind in ACTIONS:
            assert int(turn) == self.turn and actor == self.pilot and not self.acted, (words, self.turn, self.pilot, self.acted)
            self.acted = True
        if kind == "DEFEND":
            assert self.last_defence.get(actor) != self.turns_of[actor] - 1, f"{actor} defends twice in a row"
            self.last_defence[actor], self.shields[actor] = self.turns_of[actor], 400
            assert rest == ["400"], words
        if kind != "HIT":
            return
        target, weapon, *numbers = rest
        damage, shield, armor_lost, hp_lost, hp, armor = map(int, numbers)
        ship = self.ships[target]
        assert damage in DAMAGE[weapon] and self.side(target) != self.side(actor) and ship[0] > 0, words
        expected_shield = min(damage, self.shields[target])
        expected_armor = min(damage - expected_shield, ship[1])
        expected_hp = min(damage - expected_shield - expected_armor, ship[0])
        assert (shield, armor_lost, hp_lost) == (expected_shield, expected_armor, expected_hp), (words, ship)
        self.shields[target] -= shield
        ship[1] -= armor_lost
        ship[0] -= hp_lost
        assert [hp, armor] == ship, (words, ship)
        self.damage[actor] += armor_lost + hp_lost

    def finish(self, row):
        """Check a result row; returns the reward of each pilot."""
        words = row.split()
        size, outcome, winner, names, turns = words[3], words[4], words[5], words[6:8], int(words[9])
        pilots = [entry.split(":") for entry in words[10:]]
        assert size == f"{self.size}v{self.size}" and turns == self.turn and len(pilots) == len(self.ships), row
        for side, pilot, damage, hp in pilots:
            assert self.side(pilot) == "AB".index(side), row
            assert (int(damage), int(hp)) == (self.damage[pilot], self.ships[pilot][0]), (row, dict(self.damage), self.ships)
        alive = [any(self.ships[pilot][0] > 0 for pilot in side) for side in self.sides]
        if outcome == "CANCELLED":
            assert winner == "-" and all(alive), row
            return {}
        won = names.index(winner)
        assert alive[won] and (outcome == "VICTORY") == (not alive[1 - won]), row
        total = sum(self.damage[pilot] for pilot in self.sides[won])
        return dict.fromkeys(self.sides[won], min(1000, total // self.size))


class Spectator:
    def __init__(self, client):
        self.client = client
        client.sock.setblocking(False)
        self.live, self.turns, self.rows, self.rewards = {}, {}, [], defaultdict(int)
        self.events = self.lost = 0

    def receive(self):
        chunk = self.client.sock.recv(1 << 20)
        assert chunk, "the spectator was disconnected"
        *lines, self.client.buf = (self.client.buf + chunk).split(b"\n")
        for line in lines:
            _, feed, match, kind, *words = line.decode().split()
            assert feed == "FEED", line
            if kind == "TURN" and match not in self.live:       # comes just before STATE when a match starts
                self.turns[match] = words
            elif kind == "TURN":
                self.live[match].next_turn(int(words[0]), words[1])
            elif kind == "STATE":
                a, b, number, shields, turn, pilot = parse_state(words)
                assert number == match, line
                if match in self.live:      # sent again when the clock changes: one squad left, the other may return
                    known = self.live[match]
                    assert ({**a, **b}, turn, pilot) == (known.ships, known.turn, known.pilot), line
                    assert shields == {name: left for name, left in known.shields.items() if left}, line
                    continue
                assert not shields and [str(turn), pilot] == self.turns[match][:2], line
                self.live[match] = MatchModel(a, b)
                self.live[match].next_turn(turn, pilot)
            elif kind == "LOG":
                self.events += 1
                self.lost += words[2] == "SKIP"
                self.live[match].event(words)
            else:
                assert kind == "RESULT", line
                self.rows.append(" ".join(words))
                for pilot, reward in self.live.pop(match).finish(self.rows[-1]).items():
                    self.rewards[pilot] += reward


def play(seconds, seed):
    rng = random.Random(seed)
    teams = list(SQUADS)
    away = []           # (time to come back, pilot): the bot without its connection
    answered = 0
    with workspace("".join(account(name, coins=START_COINS) for name in PILOTS)) as root:
        with game_server(root, ("--services", "off"), FAST_SERVER_BIN) as port:
            watcher = TestClient("spectator", port)
            expect(watcher, "WATCH 1", 200, "WATCH 1 0")
            spectator = Spectator(watcher)
            clients = sign_in(port, *PILOTS)
            pilots = iter(clients)
            form_squads(*((team, [next(pilots) for _ in range(size)]) for team, size in SQUADS.items()))
            bots = [Bot(name, client, rng) for name, client in zip(PILOTS, clients)]
            start = time.monotonic()
            while True:
                now = time.monotonic()
                played = [row.split()[3] for row in spectator.rows]                 # a slow computer needs longer
                enough = spectator.events >= 150 and all(played.count(mode) >= 3 for mode in ("1v1", "2v2", "3v3"))
                over = now >= start + seconds * (1 if enough else 5)
                if over and not away and not any(bot.waiting for bot in bots):
                    break
                for item in [item for item in away if item[0] <= now or over]:
                    away.remove(item)
                    bots.append(Bot(item[1].name, TestClient(item[1].name, port), rng))
                    bots[-1].spent, bots[-1].earned, bots[-1].resumed = item[1].spent, item[1].earned, item[1].resumed
                    bots[-1].come_back(item[1].ticket)
                for bot in list(bots):
                    if bot.waiting or over or now < bot.rest:
                        continue
                    # The same pace on every computer: invitations are limited per second, leaving a squad is not
                    bot.rest = now + rng.uniform(0, PACE)
                    if rng.random() < .003:     # the connection breaks, or the player leaves
                        if rng.random() < .3:
                            bot.client.sock.sendall(b"QUIT\n")
                        bot.client.sock.close()
                        bots.remove(bot)
                        away.append((now + rng.choice([.05, .5, 1.5, 2.5]), bot))
                    else:
                        bot.think(teams)
                        answered += len(bot.waiting)
                readers = {reader.client.sock: reader for reader in [spectator, *bots]}
                for sock in select.select(list(readers), [], [], 0.02)[0]:
                    readers[sock].receive()
            for bot in bots:
                bot.client.close()

            # Everybody left: the open matches end as forfeits or are cancelled
            deadline = time.monotonic() + 10
            while spectator.live and time.monotonic() < deadline:
                if select.select([watcher.sock], [], [], 0.2)[0]:
                    spectator.receive()
            assert not spectator.live, f"matches never ended: {list(spectator.live)}"
            shown = {name: expect(watcher, f"STATS {name}", 200) for name in PILOTS}

        saved = (root / "data/history.txt").read_text().splitlines()
        assert [row for row in saved if not row.startswith("#")] == spectator.rows, "history differs from the live feed"
        stats = {name: [0, 0, 0] for name in PILOTS}
        for words in map(str.split, spectator.rows):
            pilots = [entry.split(":") for entry in words[10:]]
            if words[4] == "CANCELLED" or not sum(int(damage) for _, _, damage, _ in pilots):
                continue
            for side, name, damage, _ in pilots:
                won = words[6 + "AB".index(side)] == words[5]
                stats[name][0 if won else 1] += 1
                stats[name][2] += int(damage)
        for name, (wins, losses, damage) in stats.items():
            for part in (f"Wins: {wins} |", f"Losses: {losses} |", f"Damage: {damage} |"):
                assert part in shown[name], (part, shown[name])
        for fields in map(str.split, (root / "data/accounts.txt").read_text().splitlines()):
            if fields[0].startswith("#"):
                continue
            bot = next(bot for bot in bots if bot.name == fields[0])
            expected = START_COINS + bot.earned - bot.spent + spectator.rewards[bot.name]
            assert len(fields) == 13 and int(fields[2]) == expected, f"{fields[0]}: {fields[2]} coins, expected {expected}"
    modes, outcomes = (dict(Counter(row.split()[field] for row in spectator.rows)) for field in (3, 4))
    print(f"seed {seed}: {answered} commands, {len(spectator.rows)} matches {modes} {outcomes}, {spectator.events} events, "
          f"{spectator.lost} turns lost by absent pilots, {sum(bot.resumed for bot in bots)} sessions resumed")
    assert enough, "too little happened to prove anything"


if __name__ == "__main__":
    if len(sys.argv) > 1 and re.fullmatch(r"[\d.]+", sys.argv[1]):
        play(float(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else random.randrange(1 << 30))
    else:
        run_parts(__file__, {"first": lambda: play(SECONDS, 1), "second": lambda: play(SECONDS, 2)},
                  "Random play agreed with the independent model.")
