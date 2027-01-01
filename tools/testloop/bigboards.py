#!/usr/bin/env python3
"""bigboards.py FOLDER: make large boards of our own, to test what goes beyond the original ones.

  Big Grid      128 squares, all of them crossings, and 12 districts of eight shops
  Big Loops     128 squares, 12 districts of eight shops, and few crossings, as a real board would have
  Nine Wheels   96 squares in four layouts, with districts of seven and eight shops. Its switches turn nine rings
                around nine points
See recomp/docs/custom-boards.md."""
import os
import struct
import sys

SHOP, BANK, VENTURE, SUITS, BREAK, BOON, STOCKBROKER, ARCADE, SWITCH = 0, 1, 2, (3, 4, 5, 6), 11, 12, 14, 0x11, 0x12
NEXT_TO = ((64, 0), (-64, 0), (0, 64), (0, -64))


def layout(squares):
    """The .frb file for squares of (x, y, type, number), where a player can walk between any two that touch."""
    at = {(x, y): i for i, (x, y, _, _) in enumerate(squares)}
    assert len(at) == len(squares) <= 128
    data = b""
    for i, (x, y, kind, number) in enumerate(squares):
        around = [at[x + dx, y + dy] for dx, dy in NEXT_TO if (x + dx, y + dy) in at]
        assert around, "a square without neighbors"
        ways = b""
        for start in around: ways += bytes(([start] + ([n for n in around if n != start] or [start]) + [255] * 3)[:4])
        shop = kind == SHOP
        value = 100 + 10 * (i % 40) if shop else 0
        data += struct.pack(">HhhH16sBBHHBB", kind, x, y, 0, ways.ljust(16, b"\xff"), number, 0, value, value // 8, 0, i % 25 + 1 if shop else 0)
    count = len(squares)
    return (b"I4DT" + struct.pack(">I8x", 0x40 + 0x20 * count) + b"I4DT" + struct.pack(">I8xHHHHHHI", 0x20, 2000, 30000, 300, 150, 6, 0, 0)
            + b"I4PL" + struct.pack(">IIHH", 0x10 + 0x20 * count, 0, count, 0) + data)


def dress(places, specials, districts):
    """Districts of eight along the way, with the special squares spread between them."""
    out, shops, rest = [], 0, list(specials)
    apart = len(places) / len(specials)
    for i, (x, y) in enumerate(places):
        if rest and (len(specials) - len(rest)) * apart <= i: out.append((x, y, rest.pop(0), 0))
        else:
            out.append((x, y, SHOP, shops // 8))
            shops += 1
    assert shops == districts * 8
    return out


SPECIALS = (BANK, SUITS[0], VENTURE, STOCKBROKER, VENTURE, SUITS[1], VENTURE, BOON) + (VENTURE, BREAK, VENTURE, SUITS[2], VENTURE, ARCADE, VENTURE, SUITS[3]) + (VENTURE, BREAK) * 8


def grid():
    snake = [(64 * (x if y % 2 == 0 else 15 - x) - 480, 64 * y - 224) for y in range(8) for x in range(16)]
    return [layout(dress(snake, SPECIALS, 12))], []


def loops():
    """Two rings, one inside the other, and eight bridges between them."""
    def ring(w, h):
        top = [(x, -h) for x in range(-w, w)]
        side = [(w, y) for y in range(-h, h)]
        return top + side + [(-x, -y) for x, y in top] + [(-x, -y) for x, y in side]
    places = ring(10, 7) + ring(7, 4) + [(x, y) for x in (-5, 0, 5) for y in (-6, -5, 5, 6)] + [(x, 0) for x in (-9, -8, 8, 9)]
    return [layout(dress([(x * 64, y * 64) for x, y in places], SPECIALS, 12))], []


def wheels():
    middles = [(320 * x, 320 * y) for y in (-1, 0, 1) for x in (-1, 0, 1)]
    around = ((-1, -1), (0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0))
    links = [(mx + step, my) for mx, my in middles if mx < 320 for step in (128, 192)] + [(mx, my + step) for mx, my in middles if my < 320 for step in (128, 192)]
    kinds = [BANK, SUITS[0], VENTURE, SWITCH, SUITS[1], VENTURE, BREAK, SUITS[2], SWITCH, VENTURE, SUITS[3], STOCKBROKER] + [VENTURE, SWITCH, BOON] * 4
    made = []
    for turn in range(4):
        squares = [(x, y, kind, 4 if kind == SWITCH else 0) for (x, y), kind in zip(links, kinds, strict=True)]
        for wheel, (mx, my) in enumerate(middles):
            for i, (dx, dy) in enumerate(around):
                for _ in range(turn): dx, dy = -dy, dx
                squares.append((mx + 64 * dx, my + 64 * dy, VENTURE if i == 0 and wheel >= 4 else SHOP, 0 if i == 0 and wheel >= 4 else wheel))
        made.append(layout(squares))
    return made, middles


def main(folder):
    for name, make in (("Big Grid", grid), ("Big Loops", loops), ("Nine Wheels", wheels)):
        here = os.path.join(folder, name)
        os.makedirs(here, exist_ok=True)
        short = name.lower().replace(" ", "-")
        layouts, points = make()
        files = ["%s-%d" % (short, i) for i in range(len(layouts))]
        for file, data in zip(files, layouts):
            with open(os.path.join(here, file + ".frb"), "wb") as f: f.write(data)
        with open(os.path.join(here, short + ".yaml"), "w", encoding="utf-8") as f:
            f.write("name:\n  en: %s\ndesc:\n  en: A board for tests.\nruleSet: Standard\ntheme: Mario\ninitialCash: 2000\ntargetAmount: 30000\nbaseSalary: 300\n"
                    "salaryIncrement: 150\nmaxDiceRoll: 6\nfrbFiles: [%s]\nbackground: bg001\n" % (name, ", ".join(files))
                    + ("switchRotationOriginPoints:\n" + "".join("  - {x: %d, y: %d}\n" % p for p in points) if points else "")
                    + "tourMode: {opponent1: Mario, opponent2: Slime, opponent3: Peach}\n")
        print(name)


if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    main(sys.argv[1])
