#!/usr/bin/env python3
"""Mo phong can bang tran dau theo luot (issue #18). Ket qua va ket luan nam trong docs/BALANCE.md.

Hang so doc truc tiep tu common/protocol.h, luat choi giong src/server/battle.c: hai doi thay phien, moi doi xoay
vong cac phi cong con song; khien do truoc, roi toi giap, roi toi HP; khong DEFEND trong hai luot lien tiep cua minh.
Hai ben cung dung mot chien thuat "nguoi choi kha" nen chenh lech la do luat choi, khong do tay nghe.

  python3 tools/balance_sim.py [so_tran_moi_o=1000] [hat_giong=18]
"""
from concurrent.futures import ProcessPoolExecutor
from itertools import combinations, product
from pathlib import Path
import random
import re
import sys
from typing import NamedTuple

HEADER = Path(__file__).resolve().parents[1] / "common/protocol.h"
C = {name: int(value) for name, value in re.findall(r"#define\s+(\w+)\s+(\d+)\b", HEADER.read_text(encoding="utf-8"))}
DEFAULTS = dict(C)
OLD_PRICES = dict(COST_MISSILE=1500, COST_ARMOR_REINFORCED=2000)       # Truoc issue #18, de so sanh
HP = C["SHIP_MAX_HP"]
MAX_TURNS = 600             # Tran dai hon coi nhu khong bao gio ket thuc


class Rules(NamedTuple):
    shield: int = C["DEFEND_SHIELD"]
    cooldown: bool = True           # Khong DEFEND hai luot lien tiep
    opening_percent: int = 100      # Sat thuong cua phat ban mo man
    second_shield: bool = False     # Doi di sau vao tran voi khien da bat
    laser_extra: int = C["DAM_LASER_EXTRA"]


class Ship:
    def __init__(self, lasers=0, missiles=0, basic=0, reinforced=0):
        self.hp = HP
        self.armor = basic * C["ARMOR_BASIC_VAL"] + reinforced * C["ARMOR_REINFORCED_VAL"]
        self.lasers, self.missiles = lasers, missiles
        self.ammo = C["SHIP_INIT_AMMO30"]
        self.charges = C["LASER_SHOTS_PER_POWER"] if lasers else 0
        self.shield = 0
        self.defended = False

    def life(self):
        return self.hp + self.armor + self.shield

    def weapons(self, rules):
        """Cac vu khi con dan: (sat thuong, ten truong dem dan), yeu nhat (cung la re nhat) truoc."""
        found = [(C["DAM_CANNON30"], "ammo")] if self.ammo else []
        if self.charges:
            found.append((C["DAM_LASER"] + rules.laser_extra * (self.lasers - 1), "charges"))
        if self.missiles:
            found.append((C["DAM_MISSILE"], "missiles"))
        return sorted(found)

    def take(self, damage):
        for layer in ("shield", "armor", "hp"):
            lost = min(damage, getattr(self, layer))
            setattr(self, layer, getattr(self, layer) - lost)
            damage -= lost


def random_ship(budget, rng):
    """Mua ngau nhien toi khi het tien, trong gioi han so khau phao, ten lua va lop giap cua server."""
    bought = dict(lasers=0, missiles=0, basic=0, reinforced=0)
    while True:
        shop = []
        if bought["lasers"] < C["SHIP_MAX_CANNONS"] - C["SHIP_INIT_CANNON30"]:
            shop.append(("lasers", C["COST_LASER_CANNON"] + (0 if bought["lasers"] else C["COST_LASER_POWER"])))
        if bought["missiles"] < C["SHIP_MAX_MISSILES"]:
            shop.append(("missiles", C["COST_MISSILE"]))
        if bought["basic"] + bought["reinforced"] < C["SHIP_MAX_ARMOR_LAYERS"]:
            shop += [("basic", C["COST_ARMOR_BASIC"]), ("reinforced", C["COST_ARMOR_REINFORCED"])]
        shop = [(name, cost) for name, cost in shop if cost <= budget]
        if not shop:
            return Ship(**bought)
        name, cost = rng.choice(shop)
        bought[name] += 1
        budget -= cost


def act(me, foes, rules, style, percent, rng):
    """Ha duoc thi ha; sap chet ma khien cuu duoc thi bat khien; con lai ban muc tieu yeu nhat.

    style: "fight" choi nhu tren, "no_shield" khong bao gio bat khien, "stall" chi co keo dai tran dau.
    """
    me.shield = 0
    may_defend = not (me.defended and rules.cooldown)
    me.defended = False
    alive = [foe for foe in foes if foe.hp > 0]
    weapons = me.weapons(rules)
    threat = max((foe.weapons(rules)[-1][0] for foe in alive if foe.weapons(rules)), default=0)
    kills = [(damage, name, foe) for damage, name in weapons for foe in alive if damage * percent // 100 >= foe.life()]
    if style == "stall" and may_defend or (style == "fight" and may_defend and not kills
                                           and threat >= me.life() > threat - rules.shield):
        me.shield, me.defended = rules.shield, True
        return
    if style == "stall" or not weapons:
        return
    if kills:
        damage, name, foe = kills[0]
    else:
        foe = min(alive, key=Ship.life)
        damage, name = weapons[-1] if rng.random() < .8 else rng.choice(weapons)
    setattr(me, name, getattr(me, name) - 1)
    foe.take(damage * percent // 100)


def play(sides, rules, styles, rng):
    """sides[0] di truoc. Tra ve (doi 0 co thang khong, so luot); (None, MAX_TURNS) neu khong phan thang bai."""
    if rules.second_shield:
        for ship in sides[1]:
            ship.shield = rules.shield
    upcoming = [0, 0]
    for turn in range(MAX_TURNS):
        side = turn % 2
        team, foes = sides[side], sides[1 - side]
        index = next(i for i in ((upcoming[side] + step) % len(team) for step in range(len(team))) if team[i].hp > 0)
        upcoming[side] = (index + 1) % len(team)
        act(team[index], foes, rules, styles[side], rules.opening_percent if turn == 0 else 100, rng)
        if all(foe.hp <= 0 for foe in foes):
            return side == 0, turn + 1
    return None, MAX_TURNS


def cell(job):
    """Mot o cua bang: (% thang cua doi di truoc, so luot trung binh, so tran khong ket thuc)."""
    size, budget, rules, styles, games, seed = job
    rng = random.Random(seed)
    wins = turns = endless = 0
    for _ in range(games):
        first, length = play([[random_ship(budget, rng) for _ in range(size)] for _ in range(2)], rules, styles, rng)
        wins += first is True
        endless += first is None
        turns += length
    return 100 * wins / max(1, games - endless), turns / games, endless


def affordable(budget):
    """Moi cach trang bi (laze, ten lua, giap co ban, giap tang cuong) ma khong cach nao cung gia hon han no."""
    found = {}
    for lasers, missiles, basic, reinforced in product(range(C["SHIP_MAX_CANNONS"] - C["SHIP_INIT_CANNON30"] + 1),
                                                       range(C["SHIP_MAX_MISSILES"] + 1),
                                                       *[range(C["SHIP_MAX_ARMOR_LAYERS"] + 1)] * 2):
        cost = (lasers * C["COST_LASER_CANNON"] + (C["COST_LASER_POWER"] if lasers else 0) + missiles * C["COST_MISSILE"]
                + basic * C["COST_ARMOR_BASIC"] + reinforced * C["COST_ARMOR_REINFORCED"])
        if cost <= budget and basic + reinforced <= C["SHIP_MAX_ARMOR_LAYERS"]:
            armor = basic * C["ARMOR_BASIC_VAL"] + reinforced * C["ARMOR_REINFORCED_VAL"]
            found[lasers, missiles, armor] = dict(lasers=lasers, missiles=missiles, basic=basic, reinforced=reinforced)
    return {key: build for key, build in found.items()
            if not any(other != key and all(x >= y for x, y in zip(other, key)) for other in found)}


def describe(key):
    names = (f"{key[0]} laze" if key[0] else "", f"{key[1]} ten lua" if key[1] else "", f"giap {key[2]}" if key[2] else "")
    return " + ".join(filter(None, names))


def duels(job):
    """Moi cach trang bi dau voi moi cach khac, moi ben di truoc mot nua so tran: {(cach, cach): % thang}."""
    size, budget, prices, games, seed = job
    C.update({**DEFAULTS, **prices})
    rng = random.Random(seed)
    builds = affordable(budget)
    scores = {}
    for mine, other in combinations(builds, 2):
        wins = 0
        for game in range(games):
            teams = [[Ship(**builds[key]) for _ in range(size)] for key in (mine, other)]
            first, _ = play(teams if game % 2 == 0 else teams[::-1], Rules(), ("fight", "fight"), rng)
            wins += first is (game % 2 == 0)
        scores[mine, other] = 100 * wins / games
        scores[other, mine] = 100 - scores[mine, other]
    return list(builds), scores


def main():
    games = int(sys.argv[1]) if len(sys.argv) > 1 else 1000
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 18
    modes = list(product((1, 2, 3), (0, 1500, 3000, 6000)))
    head = " | ".join(f"{size}v{size}, {budget}" for size, budget in modes)
    line = "|---" * (len(modes) + 1) + "|"
    fight = ("fight", "fight")

    with ProcessPoolExecutor() as pool:
        def row(rules, styles=fight):
            return list(pool.map(cell, [(size, budget, rules, styles, games, seed) for size, budget in modes]))

        print(f"{games} tran moi o, hat giong {seed}\n\n## 1. Ti le thang (%) cua doi di truoc")
        print(f"| Luat | {head} |\n{line}")
        for name, rules in (("hien tai", Rules()), ("phat mo man 50% sat thuong", Rules(opening_percent=50)),
                            ("doi di sau co san khien", Rules(second_shield=True))):
            result = row(rules)
            print(f"| {name} | " + " | ".join(f"{win:.0f}" for win, _, _ in result) + " |")
            if name == "hien tai":
                print("| (so luot trung binh) | " + " | ".join(f"{turns:.0f}" for _, turns, _ in result) + " |")

        print(f"\n## 2. Ti le thang (%) cua doi biet dung DEFEND truoc doi khong dung\n| Khien | {head} |\n{line}")
        for shield in (200, 300, 400, 500):
            rules = Rules(shield=shield)
            ahead, behind = row(rules, ("fight", "no_shield")), row(rules, ("no_shield", "fight"))
            print(f"| {shield} | " + " | ".join(f"{(a[0] + 100 - b[0]) / 2:.0f}" for a, b in zip(ahead, behind)) + " |")

        print("\n## 3. Doi chi bat khien de cau gio, 1v1 khong mua gi: so luot toi khi thua\n| Khien | duoc lien tiep"
              " | khong lien tiep |\n|---|---|---|")
        for shield in (200, 300, 400, 500):
            lengths = [cell((1, 0, Rules(shield=shield, cooldown=cooldown), ("fight", "stall"), 20, seed))
                       for cooldown in (False, True)]
            print(f"| {shield} | " + " | ".join("khong ket thuc" if endless else f"{turns:.0f}"
                                                for _, turns, endless in lengths) + " |")

        budgets = (2000, 3000, 4000, 6000)
        cells = list(product((1, 2, 3), budgets))
        print("\n## 4. Cach trang bi ap dao: thang tu 55% tro len truoc MOI cach khac cung ngan sach\n| Gia | "
              + " | ".join(f"{size}v{size}, {budget}" for size, budget in cells) + f" |\n{'|---' * (len(cells) + 1)}|")
        for name, prices in (("cu: ten lua 1500, giap tang cuong 2000", OLD_PRICES), ("hien tai", {})):
            row = []
            for builds, scores in pool.map(duels, [(size, budget, prices, 40, seed) for size, budget in cells]):
                best = [key for key in builds if all(scores[key, other] >= 55 for other in builds if other != key)]
                row.append(describe(best[0]) if best else "khong co")
            print(f"| {name} | " + " | ".join(row) + " |")

        for size, (builds, scores) in zip((1, 3), pool.map(duels, [(size, 3000, {}, 200, seed) for size in (1, 3)])):
            print(f"\n## 5. {size}v{size}, 3000 coin: ti le thang (%) cua cach o hang truoc cach o cot"
                  f"\n| | {' | '.join(map(describe, builds))} |\n{'|---' * (len(builds) + 1)}|")
            for mine in builds:
                print(f"| {describe(mine)} | " + " | ".join("-" if mine == other else f"{scores[mine, other]:.0f}"
                                                            for other in builds) + " |")


if __name__ == "__main__":
    main()
