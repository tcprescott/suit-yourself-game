#!/usr/bin/env python3
"""seats.py BUILD SCENARIO...: let seats change hands during a match, and see that it never gets stuck.

BUILD is a folder that build.sh printed. Each scenario starts its own match:
  swaps    one person; the computer takes the seat over and gives it back at random moments, --swaps times
  two      the same with two people
  once     the computer makes single decisions for the person
  concede  one person concedes: the match ends and that player is last
  leave    of two people, one concedes; the match goes on, and ends when the other does too
  menu     concedes through the game's own menu
  offers   offers a trade twice in one turn, which the limit on trade offers refuses
The pictures and logs are in WORK/seats/SCENARIO. Exit code 1 when a scenario failed."""
import argparse
import collections
import glob
import json
import os
import random
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import games
import matchlog
import play

PROGRESS, FLAGS, WISH, PLAYERS = 0x80817708, 0x8081727C, 0x81880000, 0x8054CE18 + 0x2FA0
HAND_OVER, TAKE_BACK, ONCE, CONCEDE = 1, 2, 3, 4
PLACE, OFFERS = 0x54, range(0x99, 0xAE)    # the size of a square, and the modes of buying and selling a shop
MENU, VICTORY, OVER, BUSY = 4, (0x75, 0x76), 0xB5, 1500


class Match(play.Player):
    def __init__(self, game, folder, people, seed):
        super().__init__(game, folder, lambda text: None)
        self.chance, self.modes, self.way = random.Random(seed), collections.Counter(), "RIGHT"
        # The memory that the game doesn't know of, 2 MB from 0x81800000, is a block of its own.
        self.extra = next(os.open(fd, os.O_RDWR) for fd in glob.glob("/proc/%d/fd/*" % game.p.pid)
                          if "guest-ram" in os.readlink(fd) and os.stat(fd).st_size == 2 << 20)
        self.to_title(); self.to_match()
        # The seats are in the order of play by now, so the person can be in any of them.
        self.people = [i for i in range(4) if self.info(i, 0x54) == 0]
        for seat in [i for i in range(4) if self.info(i, 0x54) == 1][:people - 1]:    # opponents that become people
            self.people.append(seat)
            for at, value in ((0x54, 0), (0x58, 0), (0x60, 0)): self.set_info(seat, at, value)

    def info(self, seat, at): return self.g.s32(self.g.u32(FLAGS) + 0x218 + seat * 0x84 + at)
    def set_info(self, seat, at, value): self.g.write(self.g.u32(FLAGS) + 0x218 + seat * 0x84 + at, value.to_bytes(4, "big"))
    def seat(self, at=0x408): return self.g.s32(self.g.u32(PROGRESS) + at)
    def turns(self): return sum(p["turns"] for p in self.g.board()["players"])

    def wish(self, wish, seat):
        self.modes[(wish, self.g.mode())] += 1
        self.note("wish %d for seat %d; mode %02x, seat %d's turn" % (wish, seat, self.g.mode(), self.seat()))
        os.pwrite(self.extra, (wish * 16 + seat + 1).to_bytes(4, "big"), WISH - 0x81800000)
        self.frames(6)

    def choose(self, mode, row):
        """Pick a row of the game's menu, once it is open."""
        end = self.g.frame() + BUSY
        menu = self.g.u32(self.g.u32(PROGRESS) + 0x314)
        while self.g.mode() == mode:
            if self.g.frame() > end: raise play.Failure("stuck", "row %d of the menu could not be picked, mode %02x" % (row, mode))
            if self.g.s32(menu + 0x164) != 2: self.frames(4)
            else: self.press("A" if self.g.s32(menu + 0x168) == row else "DOWN", 30)

    def note(self, text):
        with open(self.folder + "/notes.txt", "a") as f: f.write("%7d %s\n" % (self.g.frame(), text))

    def step(self):
        """One press of a person who says yes to everything."""
        if self.g.mode() in (*play.WALKING, 0x1A):    # 0x1A: picking a venture card, some of which are taken
            if self.chance.random() < 0.45: self.way = self.chance.choice(["UP", "RIGHT", "DOWN", "LEFT"])
            self.press(self.way, 12)
        self.press(self.chance.choice("AAAAAB"), 12)

    def play(self, frames, press=True):
        """Go on for this many frames. The match counts as stuck when nothing about it changes for a while."""
        end = self.g.frame() + frames
        while self.g.frame() < end:
            self.watch()
            if self.g.scene() != play.MATCH: return
            self.step() if press else self.frames(10)

    def watch(self):
        now = (self.g.board(), self.g.mode(), self.seat())
        if now != getattr(self, "last", None): self.last, self.changed = now, self.g.frame()
        elif self.g.frame() - self.changed > 4 * BUSY:
            self.g.shot(self.folder + "/stuck.png")
            raise play.Failure("stuck", "nothing changed for %d frames in mode %02x, seat %d's turn, relief %d" %
                               (4 * BUSY, self.g.mode(), self.seat(), self.seat(0x1BC)))

    def until_turns(self, turns, press):
        while self.turns() < turns and self.g.scene() == play.MATCH: self.play(60, press)


def swaps(m, people, count):
    for n in range(count):
        seat = m.chance.choice(m.people)
        m.play(m.chance.randrange(20, 500))
        m.wish(HAND_OVER, seat)
        end = m.g.frame() + BUSY
        while m.info(seat, 0x54) != 1:
            if m.g.frame() > end: raise play.Failure("seat", "seat %d was not handed over" % seat)
            m.frames(2)
        if people == 1:                 # nobody presses anything while the computer plays
            m.play(m.chance.randrange(20, 900), press=False)
            if n % 5 == 0: m.until_turns(m.turns() + 5, press=False)
        else: m.play(m.chance.randrange(20, 500))
        m.wish(TAKE_BACK, seat)
        end = m.g.frame() + 4 * BUSY
        while m.info(seat, 0x54) != 0:
            if m.g.frame() > end: raise play.Failure("seat", "seat %d never came back" % seat)
            m.play(20, press=people > 1)
        if n % 10 == 0: m.g.shot("%s/swap-%03d.png" % (m.folder, n))


def once(m, people, count):
    done, me = 0, m.people[0]
    while done < count:
        m.play(m.chance.randrange(10, 250))
        if m.seat() != me or m.info(me, 0x54) != 0: continue
        m.wish(ONCE, me)
        done += 1
        end = m.g.frame() + 4 * BUSY
        while m.info(me, 0x54) != 0:
            if m.g.frame() > end: raise play.Failure("seat", "the one decision was never made")
            m.play(10, press=False)


def results(m, last):
    """The match ends, and the players who conceded come last."""
    end = m.g.frame() + 2 * BUSY
    while m.g.mode() not in VICTORY:
        if m.g.frame() > end: raise play.Failure("end", "the match did not end")
        m.frames(10)
    m.checkpoint("victory", settle=200)
    winner = m.seat(0x410)
    if winner in last: raise play.Failure("end", "seat %d conceded and won" % winner)
    end = m.g.frame() + 6000
    while m.g.mode() in VICTORY:
        if m.g.frame() > end: raise play.Failure("end", "the victory never ended")
        m.press("A", 60)
    ranking = [m.g.s32(0x8054CE18 + 0x571C + i * 4) for i in range(4)]    # seats, the best first
    n = 0
    while m.g.scene() == play.MATCH:
        if m.g.frame() > end: raise play.Failure("end", "the results never closed")
        m.press("AB"[n % 2], 100)    # A goes to the table, B closes it
        if n < 12: m.g.shot("%s/results-%02d.png" % (m.folder, n))
        n += 1
    m.note("winner %d, ranking %s, conceded %s" % (winner, ranking, last))
    if set(ranking[-len(last):]) != set(last): raise play.Failure("end", "who conceded is not last")
    if ranking[0] != winner: raise play.Failure("end", "the winner is not first")


def concede(m, people, count):
    m.play(1500)
    m.wish(CONCEDE, m.people[0])
    results(m, m.people)


def leave(m, people, count):
    stays, leaves = m.people
    m.play(1500)
    m.wish(CONCEDE, leaves)
    m.until_turns(m.turns() + 8, press=True)
    if m.g.scene() != play.MATCH or m.g.mode() in VICTORY: raise play.Failure("end", "the match ended too early")
    m.wish(TAKE_BACK, leaves)
    m.play(300)
    if m.info(leaves, 0x54) != 1: raise play.Failure("seat", "a player who conceded came back")
    m.wish(CONCEDE, stays)
    results(m, m.people)


def menu(m, people, count):
    end = m.g.frame() + 8 * BUSY
    while not (m.seat() == m.people[0] and m.g.mode() == MENU):
        if m.g.frame() > end: raise play.Failure("stuck", "the turn menu never came")
        m.play(20, press=m.seat() != m.people[0])    # leave the person's own menu alone
    m.frames(60)
    m.checkpoint("turn-menu")
    m.note("turn menu, mode %02x" % m.g.mode())
    m.press("UP"); m.press("A", 80)
    m.note("Other, mode %02x" % m.g.mode())
    m.checkpoint("other-menu")
    m.press("UP"); m.checkpoint("other-menu-concede"); m.press("A", 80)
    m.checkpoint("question")
    m.note("the question, mode %02x" % m.g.mode())
    for tries in range(10):    # the window takes a moment to open
        if m.info(m.people[0], 0x54) == 1: break
        m.press("A", 60)
    results(m, m.people)


def offers(m, people, count):
    """The person makes offers in one turn until one is refused, which has to be before anybody gets a second one."""
    me, end = m.people[0], m.g.frame() + 60 * BUSY
    square = lambda: m.g.s32(PLAYERS + me * 0x4DC + 0x40C)
    owner = lambda: m.g.read(0x8054CE18 + square() * PLACE + 0x20, 1)[0]
    while not (m.seat() == me and m.g.mode() == MENU and owner() < 4):
        if m.g.frame() > end: raise play.Failure("stuck", "the person never began a turn on somebody's shop")
        # One press at a time: a second one could already roll the die in the menu that this waits for.
        if m.g.mode() == MENU: m.frames(20)
        if m.seat() == me and m.g.mode() == MENU and owner() < 4: break
        m.play(1)
    asked = []
    for n in range(4):
        m.frames(200)    # the shop may just have changed hands
        sells = owner() == me
        m.choose(MENU, 2)    # Manage shops
        m.choose(0x5E, 1 if sells else 2)
        proc, rows, end = m.g.u32(m.g.u32(PROGRESS) + 0x248), set(), m.g.frame() + 4 * BUSY
        to = None
        while m.g.mode() not in (MENU, 0x5E) or m.g.frame() < end - 4 * BUSY + 200:
            if m.g.frame() > end: raise play.Failure("stuck", "the deal never ended, mode %02x" % m.g.mode())
            menu = m.g.u32(m.g.u32(PROGRESS) + 0x314)
            if m.g.mode() in OFFERS and m.g.s32(menu + 0x164) == 2:
                if m.g.s32(menu + 0x178) not in rows: m.note("deal %d, mode %02x, %d rows" % (n, m.g.mode(), m.g.s32(menu + 0x178)))
                if m.g.s32(menu + 0x178) == 1 and 1 not in rows: m.frames(30); m.g.shot(m.folder + "/refused.png")
                rows.add(m.g.s32(menu + 0x178))
            if to is None and m.g.mode() in OFFERS and m.g.s32(proc + 0x58) == 1: to = m.g.s32(proc + 0x4C)
            if m.g.mode() == 0xA5 and to is None and not rows - {0}: m.press("1", 20)    # on to a shop that can be bought
            m.press("A", 6)
        m.note("deal %d: %s, offered to %s, rows %s" % (n, "sells" if sells else "buys", to, sorted(rows)))
        if to is None: break
        if to in asked: raise play.Failure("offer", "a second offer to seat %d went out" % to)
        asked.append(to)
        if m.g.mode() != MENU:
            m.press("B", 80)
        if m.seat() != me: raise play.Failure("end", "the turn was over too early")
    if not asked: raise play.Failure("offer", "the first offer never went out")
    if 1 not in rows: raise play.Failure("offer", "nothing said why")
    m.play(1000)    # and the match goes on


def friends(m, people, count):
    """The menu under Other in a match with friends has "Quick save" and "Concede"."""
    end = m.g.frame() + 8 * BUSY
    while not (m.seat() == m.people[0] and m.g.mode() == MENU):
        if m.g.frame() > end: raise play.Failure("stuck", "the turn menu never came")
        m.play(20, press=m.seat() != m.people[0])
    m.frames(60)
    m.g.write(0x80817EB0, (1).to_bytes(4, "big"))    # the match counts as one with friends from here on
    m.press("UP"); m.press("A", 80)
    menu = m.g.u32(m.g.u32(PROGRESS) + 0x314)
    end = m.g.frame() + BUSY
    while m.g.mode() != 0x5F or m.g.s32(menu + 0x178) == 4 or m.g.s32(menu + 0x164) != 2:    # 4 rows: still the turn menu
        if m.g.frame() > end: break
        m.frames(4)
    rows = [m.g.s32(menu + 0x124 + 4 * row) for row in range(m.g.s32(menu + 0x178))]
    m.note("Other, mode %02x, rows that answer %s" % (m.g.mode(), rows))
    m.checkpoint("other-menu")
    if rows[-3:] != [5, 6, 0x100]: raise play.Failure("menu", "rows that answer %s" % rows)


SCENARIOS = {"friends": (friends, 1), "swaps": (swaps, 1), "two": (swaps, 2), "once": (once, 1), "concede": (concede, 1), "leave": (leave, 2), "menu": (menu, 1), "offers": (offers, 1)}


def run(build, name, work, display, seed, count, scale):
    folder = os.path.join(work, "seats", name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    os.environ["FS_TEST_SEATS"] = "1"
    play_it, people = SCENARIOS[name]
    match = None
    try:
        for tries in range(3):    # a slow computer can miss a button in the menus before the match
            shutil.rmtree(folder + "/game", ignore_errors=True)
            game = games.Recomp(os.path.join(build, "build"), os.path.join(work, "disc"), folder + "/game", os.path.join(work, "save"), display, scale=scale,
                                trades=1 if name == "offers" else 0)
            game.start()
            try:
                match = Match(game, folder, people, seed)
                break
            except play.Failure:
                if tries == 2: raise
                game.stop()
        play_it(match, people, count)
        problem = None
    except play.Failure as failure:
        problem = "%s: %s" % (failure.kind, failure)
        if game.alive(): game.shot(folder + "/failure.png")
    finally:
        game.stop()
    for log in glob.glob(folder + "/game/WiiCompiled/match-logs/*.jsonl"):
        problems, counts = matchlog.check(log)
        print(name, ", ".join("%s: %d" % e for e in counts.most_common(12)))
        problem = problem or (problems and "match log: " + problems[0]) or None
    if match: print(name, "changed hands in:", " ".join("%d@%02x:%d" % (w, mode, n) for (w, mode), n in sorted(match.modes.items())))
    print("%s: %s" % (name, problem or "ok"), flush=True)
    return problem is None


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("scenarios", nargs="+", choices=sorted(SCENARIOS))
    ap.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ap.add_argument("--display", default=":61")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--scale", type=float, default=0.25, help="of the picture; 1 for pictures worth looking at")
    ap.add_argument("--swaps", type=int, default=40)
    a = ap.parse_args()
    sys.exit(0 if all([run(a.build, name, os.path.abspath(a.work), a.display, a.seed, a.swaps, a.scale) for name in a.scenarios]) else 1)
