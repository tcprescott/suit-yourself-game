#!/usr/bin/env python3
"""jumps.py BUILD SCENARIO...: use every jump of the test menu in the running game, and see that the match goes on.

BUILD is a folder that build.sh printed. Each scenario starts its own game:
  matches  several boards, rules and players, one straight after another, from the middle of a match too
  squares  landing on every kind of square, standing on one, and a chosen roll
  cards    some venture cards
  arcade   the four arcade games
  moments  saves a moment, goes on, and goes back to it from the same match, another match and the title screen
  computers  the same while the computer plays for the people, and with a moment that has no person in it
  custom   the same on a custom board, from --board FOLDER
  ends     a player's victory with the results, and leaving for the title screen
The pictures and logs are in WORK/jumps/SCENARIO. Exit code 1 when a scenario failed."""
import argparse
import os
import random
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "recomp", "tools")]
import games
import jump
import play

BOARD, PLACE, PLAYERS, PLAYER = 0x8054CE18, 0x54, 0x8054CE18 + 0x2FA0, 0x4DC
TURN_MENU, BUY_STOCKS, VICTORY = 4, 0x52, (0x75, 0x76)
ARCADE = range(0x7B, 0x7E)
KINDS = ("shop bank venture spade heart diamond club change-of-suit take-a-break boon boom stockbroker roll-on arcade").split()


class Jumper(play.Player):
    def __init__(self, game, folder):
        super().__init__(game, folder, lambda text: None)
        self.chance, self.way = random.Random(1), "RIGHT"

    def note(self, text):
        print("  %7d %s" % (self.g.frame(), text), flush=True)

    def go(self, command, wrong=None, press=False, limit=9000):
        """Jump, and expect "done", or the start of what is wrong."""
        number, start = jump.send(self.g.jumps, command), self.g.frame()
        while (said := jump.answer(self.g.jumps, number)) is None:
            if self.g.frame() - start > limit: raise play.Failure("jump", "%s: no answer in mode %02x, screen %d" % (command, self.g.mode(), self.g.scene()))
            if press: self.step()
            else: self.frames(2)
        self.note("%s: %s (%d frames)" % (command, said, self.g.frame() - start))
        if said != "done" if wrong is None else wrong not in said: raise play.Failure("jump", "%s: %s" % (command, said))

    def progress(self, at): return self.g.s32(self.g.u32(games.PROGRESS) + at)
    def settings(self, at): return self.g.read(self.g.u32(0x8081727C) + 0x214 + at, 1)[0]
    def current(self): return self.g.s32(BOARD + 0x5448)
    def player(self, n, at): return self.g.s32(PLAYERS + n * PLAYER + at)
    def person(self, n): return self.g.u32(self.g.u32(0x8081727C) + 0x218 + n * 0x84 + 0x54) == 0

    def money(self):
        """The ready cash that the panels in the corners show, by player: what is there now, and what it runs to."""
        panels = [self.g.u32(self.g.u32(games.PROGRESS) + 0x348) + i * 0x1288 for i in range(4)]
        return {self.g.s32(p + 0x91C): tuple(int(x) for x in struct.unpack(">2f", self.g.read(p + 0xE8, 8))) for p in panels}

    def until(self, wanted, what="", *rest, limit=3000, press=False, **more):
        """Wait for something of the match, or, as Player does, for a screen."""
        if not callable(wanted): return super().until(wanted, what, *rest, limit=limit, **more)
        end = self.g.frame() + limit
        while not wanted():
            if self.g.frame() > end: raise play.Failure("stuck", "%s: mode %02x, screen %d" % (what, self.g.mode(), self.g.scene()))
            self.step() if press else self.frames(1)

    def expect(self, true, what):
        if not true: raise play.Failure("wrong", "%s: mode %02x, screen %d, board %s" % (what, self.g.mode(), self.g.scene(), self.g.board()))

    def step(self):
        """One press of a person who says yes to everything."""
        if self.g.mode() in (*play.WALKING, 0x1A) or self.chance.random() < 0.1:
            if self.chance.random() < 0.45: self.way = self.chance.choice(["UP", "RIGHT", "DOWN", "LEFT"])
            self.press(self.way, 12)
        if self.chance.random() < 0.1: self.press("1", 12)    # on to a shop that can be picked
        self.press(self.chance.choice("AAAAAB"), 12)

    def my_turn(self): return self.g.scene() == play.MATCH and self.g.mode() == TURN_MENU and self.person(self.current())

    def next_turn(self, limit=60000):
        """Play on until the next turn menu of a person."""
        turns = sum(p["turns"] for p in self.g.board()["players"])
        while True:
            self.until(lambda: self.my_turn() and sum(p["turns"] for p in self.g.board()["players"]) != turns, "the next turn", limit=limit, press=True)
            self.frames(100)
            if self.my_turn(): return    # or the last press has already chosen something in the menu


def matches(m, _):
    m.go("match no such board", wrong="There is no board")
    m.go("match 1, people=9", wrong="can't be used")
    m.go("match Castle Trodain, target=12300, cash=4321, people=2, characters=yoshi/mario/slime/peach")
    b = m.g.board()
    m.expect(b["target"] == 12300 and all(p["cash"] == 4321 for p in b["players"]), "the target and the cash")
    m.expect([m.person(i) for i in range(4)] == [True, True, False, False] and m.current() == 0, "the players")
    m.until(m.my_turn, "the turn menu"); m.frames(100); m.checkpoint("first")
    m.next_turn()
    m.go("match 18, rules=easy")
    m.expect(m.g.board()["map"] == 38, "the board"); m.until(m.my_turn, "the turn menu"); m.frames(100); m.checkpoint("second")
    m.press("A", 60)     # while the die is there
    m.go("match 5, mods=off, vacant=half")
    m.expect(m.g.board()["map"] == 4, "the board")
    m.go("match 3, people=0")    # only computer players
    m.until(lambda: sum(p["turns"] for p in m.g.board()["players"]) >= 3, "the computer players' turns", limit=20000)
    m.checkpoint("computers")


def squares(m, _):
    m.go("land no-such-kind", wrong="A square is")
    m.go("match 2, people=4, speed=3")
    for kind in KINDS:
        me = m.current()
        m.go("land " + kind)
        if kind == "bank": m.until(lambda: m.g.mode() == BUY_STOCKS, "the bank's stocks")
        m.frames(150)
        m.checkpoint("land-" + kind)
        m.expect(m.g.mode() != TURN_MENU or m.current() != me, "landing did something")
        m.note("mode %02x on square %d, type %02x" % (m.g.mode(), m.player(me, 0x40C), m.g.read(BOARD + m.player(me, 0x40C) * PLACE + 0x4D, 1)[0]))
        m.next_turn()
    types = m.g.read(BOARD, PLACE * m.g.board()["squares"])
    m.go("stand 7")
    me = m.current()
    m.until(m.my_turn, "the turn menu again"); m.frames(60); m.checkpoint("stand-7")
    m.expect(m.current() == me and m.player(me, 0x40C) == 7, "standing on square 7")
    for roll in (1, 6):
        m.go("roll %d" % roll)
        m.until(lambda: m.g.mode() in play.WALKING, "walking", press=True)
        m.frames(5)
        m.expect(m.g.s32(BOARD + 0x5734) == roll, "the roll %d, not %d" % (roll, m.g.s32(BOARD + 0x5734)))
        m.next_turn()
    m.go("cash 2 77"); m.go("target 9000")
    m.expect(m.player(1, 0x408) == 77 and m.g.board()["target"] == 9000, "the cash and the target")
    m.go("land 500", wrong="This board has squares")
    m.go("land cannon", wrong="no square like that")


def cards(m, _):
    m.go("card 200", wrong="1 to 128")
    m.go("card 45")    # starts a match by itself. The card moves the player, before anybody has walked
    for card in (45, 46, 1, 5, 28, 64, 100, 128):
        if card != 45: m.go("card %d" % card)
        m.frames(120)
        m.note("mode %02x" % m.g.mode()); m.checkpoint("card-%d" % card)
        m.next_turn()


def arcade(m, _):
    m.go("match 1, people=4")
    for kind, game in enumerate("round-the-blocks memory-block dart-of-gold slurpodrome".split()):
        m.go("arcade " + game)
        m.frames(700); m.checkpoint("arcade-" + game)
        m.expect(m.g.mode() in ARCADE, "the arcade game")
        m.next_turn()


def moments(m, _, match="match 6, people=2, speed=3"):
    m.go("save", wrong="needs a name")
    m.go("save x", wrong="There is no match")
    m.go("load x", wrong="There is no moment")
    m.go(match)
    m.until(m.my_turn, "the turn menu")
    for _ in range(3): m.next_turn()
    board = lambda: (m.g.board()["players"], m.current(), [m.g.read(BOARD + n * PLACE + 0x20, 1) for n in range(m.g.board()["squares"])])
    kept = board()
    m.go("save the third turn"); m.checkpoint("saved")
    m.expect(board() == kept and m.g.mode() == TURN_MENU, "saving changes nothing")
    def back(name):
        m.until(m.my_turn, "the turn menu"); m.frames(60); m.checkpoint(name)
        m.note("then %s, now %s" % (kept[:2], board()[:2]))
        same = lambda b: ([{k: v for k, v in p.items() if k != "turns"} for p in b[0]], b[1:])
        m.expect(same(board()) == same(kept), "the moment is the same again")
        m.expect(m.money() == {i: (p["cash"], p["cash"]) for i, p in enumerate(kept[0])}, "the money shown: %s" % m.money())
    for _ in range(2): m.next_turn()
    m.go("load the third turn"); back("back-in-the-match")
    m.next_turn()
    m.go("match 1, rules=easy"); m.until(m.my_turn, "the turn menu"); m.next_turn()
    m.go("load the third turn"); back("back-from-another")
    m.next_turn()
    m.go("title"); m.until(lambda: m.g.scene() == play.TITLE, "the title screen")
    m.go("load the third turn"); back("back-from-the-title")
    m.next_turn()


def computers(m, _):
    turns = lambda: sum(p["turns"] for p in m.g.board()["players"])
    m.go("match 6, people=2, speed=3")
    m.until(lambda: turns() >= 5, "the first turns", limit=20000)
    m.go("save with people")
    path = m.g.folder + "/WiiCompiled/test-moments/"
    with open(path + "with people.moment", "rb") as f: line, rest = f.read().split(b"\n", 1)
    words = line.split(b" ")
    m.expect(words[5:17:4] + words[17:18] == [b"1", b"1", b"0", b"0"], "who is a person in the moment: %s" % line)
    for at in range(5, 21, 4): words[at] = b"0"
    with open(path + "nobody.moment", "wb") as f: f.write(b" ".join(words) + b"\n" + rest)
    for name in ("with people", "nobody"):
        m.go("load " + name)
        start = turns()
        m.until(lambda: turns() >= start + 4, "the turns after " + name, limit=20000)


def custom(m, _): moments(m, _, "match " + open(os.path.join(m.g.folder, "board-name")).read() + ", people=2, speed=3")


def ends(m, _):
    m.go("match 1, people=1"); m.until(m.my_turn, "the turn menu"); m.next_turn()
    m.go("cash 1 9000"); m.go("win 2")    # who isn't the richest
    m.until(lambda: m.g.mode() in VICTORY, "the victory"); m.frames(200); m.checkpoint("victory")
    m.until(lambda: m.g.s32(BOARD + 0x571C) == 1, "player 2 first in the results", limit=6000, press=True); m.checkpoint("results")
    m.until(lambda: m.g.scene() != play.MATCH, "the end of the results", limit=9000, press=True)
    m.frames(200); m.note("then screen %d" % m.g.scene())
    m.go("match 4", limit=6000)
    m.until(m.my_turn, "the turn menu"); m.next_turn()
    m.go("title"); m.until(lambda: m.g.scene() == play.TITLE, "the title screen"); m.checkpoint("title-again", settle=100)
    m.go("title", wrong="No match")


SCENARIOS = {f.__name__: f for f in (matches, squares, cards, arcade, moments, computers, custom, ends)}


def run(build, name, work, display, scale, board):
    folder = os.path.join(work, "jumps", name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    os.environ["FS_TEST_JUMP"] = folder + "/jump"
    boards = None
    if name == "custom":
        boards = folder + "/boards"
        shutil.copytree(board, boards + "/board")
    game = games.Recomp(os.path.join(build, "build"), os.path.join(work, "disc"), folder + "/game", os.path.join(work, "save"), display, scale=scale, boards=boards,
                        extra={"FS_TEST_CPU": "1"} if name == "computers" else {})
    game.jumps = folder + "/jump"
    problem = None
    try:
        game.start()
        if name == "custom":
            title = next(line for path in os.listdir(board) if path.endswith(".yaml") for line in open(os.path.join(board, path), encoding="utf-8") if line.strip().startswith("en:"))
            open(game.folder + "/board-name", "w").write(title.split(":", 1)[1].strip().strip("\"'"))
        SCENARIOS[name](Jumper(game, folder), None)
    except play.Failure as failure:
        problem = "%s: %s" % (failure.kind, failure)
        if game.alive(): game.shot(folder + "/failure.png")
    finally:
        game.stop()
    print("%s: %s" % (name, problem or "ok"), flush=True)
    return problem is None


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("scenarios", nargs="+", choices=sorted(SCENARIOS))
    ap.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ap.add_argument("--display", default=":63")
    ap.add_argument("--board", help="the folder of a custom board")
    ap.add_argument("--scale", type=float, default=0.25, help="of the picture; 1 for pictures worth looking at")
    a = ap.parse_args()
    sys.exit(0 if all([run(a.build, name, os.path.abspath(a.work), a.display, a.scale, a.board) for name in a.scenarios]) else 1)
