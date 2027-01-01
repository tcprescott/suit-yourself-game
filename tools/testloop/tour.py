#!/usr/bin/env python3
"""tour.py REF [--stops 0,1,2 | all] [--turns N] [--no-results] [--display :50]

Visit the game's boards, characters, square effects, minigames and result screens, to gather the shaders they
use into WORK/shaders.db.

Copy that file beside the program as initial_pipeline_cache.db, or give it to recomp/setup.sh as SHADER_LIST, and
the game prepares every shader on it at startup. Each stop starts with the list so far, so the number of shaders
it adds shows how much is still missing. The list is made from your disc: never commit or share it."""
import argparse
import fcntl
import os
import random
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from games import Recomp  # noqa: E402
from play import BOARDS, MAIN_MENU, MATCH, OPPONENTS, RULES, SAVES, WALKING, Failure, Player  # noqa: E402

G_BOARD, SQUARE, TARGET, BANK = 0x8054CE18, 0x54, 0x540C, 1
LOADED_TYPE, TYPE = 0x00, 0x4D  # in each square: as loaded (2 bytes), and in use (1 byte)
# Square types to land on: venture, suit change, break, boon, boom, stockbroker, roll on, arcade, vacant plot.
EFFECTS = [0x02, 0x11, 0x07, 0x0B, 0x11, 0x0C, 0x0D, 0x0E, 0x02, 0x10, 0x11, 0x30]
STOPS = 18


class Tour(Player):
    def pick(self, stop):
        """Free Play with a different board, opponents and rules at each stop."""
        self.until(SAVES, "A", "the saved games"); self.frames(300)
        self.until(RULES, "A", "the choice of rules"); self.frames(200)
        if stop % 2: self.press("RIGHT")
        self.until(MAIN_MENU, "A", "the main menu", every=250); self.frames(330)
        self.press("DOWN")
        self.until(OPPONENTS, "A", "the choice of opponents", every=250); self.frames(200)
        for _ in range(stop // 4 % 3): self.press("DOWN", 60)
        for _ in range(stop % 4 * 3): self.press("RIGHT", 60)
        for _ in range(3):
            self.press("A", 120)
            self.press("RIGHT", 60)
        self.checkpoint("opponents-chosen")
        self.until(BOARDS, "A", "the choice of board", every=250); self.frames(200)
        for _ in range(stop): self.press("RIGHT", 70)  # one too soon after another is ignored
        self.checkpoint("boards", settle=60)
        self.press("A", 200)
        self.until(MATCH, "A", "a match", every=250)
        end = self.g.frame() + 3000
        while self.g.mode() < 0 or not self.g.board()["squares"]:
            if self.g.frame() > end: raise Failure("stuck", "the match never loaded")
            self.frames(10)
        self.checkpoint("match-start", settle=300, map=self.g.board()["map"])

    def poke(self, address, value, size=4): self.g.write(address, value.to_bytes(size, "big"))

    def play(self, turns, minutes):
        """Take turns. After the first two, most squares become special ones, so that their effects are seen."""
        count = self.g.board()["squares"]
        kinds = [self.g.read(G_BOARD + n * SQUARE + TYPE, 1)[0] for n in range(count)]
        end, last, changed = time.time() + minutes * 60, -1, False
        rng = random.Random(1)
        while time.time() < end:
            total = sum(p["turns"] for p in self.g.board()["players"])
            if total != last:
                last = total
                self.checkpoint("turn-%02d" % total)
                if total >= turns: return
                if total >= 2 or changed:
                    changed = True
                    for n, kind in enumerate(kinds):
                        if kind == BANK: continue
                        kind = rng.choice(EFFECTS) if rng.random() < 0.8 else kind
                        self.poke(G_BOARD + n * SQUARE + LOADED_TYPE, kind, 2)
                        self.poke(G_BOARD + n * SQUARE + TYPE, kind, 1)
            self.act(rng)

    def act(self, rng):
        """One press: a direction while walking or when nothing has changed for long, otherwise yes."""
        mode, now = self.g.mode(), self.g.frame()
        if mode != getattr(self, "mode", None): self.mode, self.since, self.way = mode, now, "RIGHT"
        lost = now - self.since > 900
        if mode in WALKING or (lost and rng.random() < 0.4):
            if rng.random() < 0.45: self.way = rng.choice(["UP", "RIGHT", "DOWN", "LEFT"])
            self.press(self.way, 20)
        else: self.press("B" if lost and rng.random() < 0.3 else "A", 30)

    def finish(self, minutes):
        """Lower the target so that the next player to reach the bank wins, then watch the results."""
        self.poke(G_BOARD + TARGET, 100)
        end = time.time() + minutes * 60
        while time.time() < end and self.g.scene() == MATCH:
            self.act(random)
        if self.g.scene() != MATCH:
            for n in range(12):
                self.checkpoint("results-%02d" % n, settle=60)
                self.press("A", 60)

    def menus(self):
        """The five round buttons under the main menu, and what is behind the first buttons of each."""
        self.until(SAVES, "A", "the saved games"); self.frames(300)
        self.until(RULES, "A", "the choice of rules"); self.frames(200)
        self.until(MAIN_MENU, "A", "the main menu", every=250); self.frames(330)
        for icon in range(5):
            for way in ("DOWN", "DOWN") if icon == 0 else ("RIGHT",): self.press(way)   # coming back keeps the place
            self.press("A", 200)
            for n in range(14):
                self.press(["A", "RIGHT", "DOWN", "A", "LEFT", "B", "DOWN"][n % 7], 80)
                if n % 4 == 0: self.checkpoint("menu-%d-%02d" % (icon, n))
            for _ in range(12):
                if self.g.scene() == MAIN_MENU: break
                self.press("B", 150)
            if self.g.scene() != MAIN_MENU: raise Failure("stuck", "no way back from button %d" % icon)
            self.frames(200)


def visit(build, work, stop, turns, display, results=True):
    out = "%s/tour/%s" % (work, stop)
    shutil.rmtree(out, ignore_errors=True)
    shutil.copytree(build + "/build", out + "/build")
    shaders = work + "/shaders.db"
    if os.path.exists(shaders): shutil.copy(shaders, out + "/build/initial_pipeline_cache.db")
    game = Recomp(out + "/build", work + "/disc", out + "/game", work + "/save", display, unlock=True)
    ending = "finished"
    try:
        game.start()
        end = time.time() + 240  # the game draws nothing until the list is prepared
        while os.path.exists(shaders) and time.time() < end and "] prepared " not in open(out + "/game/run.log", errors="replace").read():
            time.sleep(1)
        tour = Tour(game, out + "/pictures", say=lambda s: None)
        tour.to_title()
        if stop == "menus": tour.menus()
        else:
            tour.pick(int(stop))
            tour.play(turns, 5)
            if results: tour.finish(4)
    except (Failure, RuntimeError) as e: ending = "%s after %s" % (e, getattr(locals().get("tour"), "at", "startup"))
    finally: game.stop()
    log = open(out + "/game/run.log", errors="replace").read()
    met = sum(int(n) for n in re.findall(r"waited \d+ ms for (\d+) shaders", log))
    with open(shaders + ".lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        lists = [f for f in (shaders, out + "/game/WiiCompiled/Cache/pipeline_cache.db") if os.path.exists(f)]
        said = subprocess.run([sys.executable, HERE + "/../../recomp/tools/shader_list.py", shaders] + lists,
                              stdout=subprocess.PIPE, text=True, check=True).stdout.strip().splitlines()
    maps = [c.get("map") for c in tour.checkpoints if "map" in c] if "tour" in locals() else []
    print("stop %s (map %s): %s; %d waited for; %s; %s" % (stop, maps, ending, met, said[-2], said[-1]), flush=True)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("ref"); a.add_argument("--work", default=os.path.expanduser("~/testloop"))
    a.add_argument("--stops", default="all", help="'menus', or board numbers in the order the game lists them")
    a.add_argument("--turns", type=int, default=16, help="turns in all, shared by the four players")
    a.add_argument("--no-results", action="store_true", help="leave after the turns, without ending the match")
    a.add_argument("--display", default=":50", help="use different ones to run two tours side by side")
    o = a.parse_args()
    work = os.path.abspath(o.work)
    build = subprocess.run([HERE + "/build.sh", o.ref, work], stdout=subprocess.PIPE, text=True, check=True).stdout.strip().splitlines()[-1]
    for stop in ["menus"] + [str(n) for n in range(STOPS)] if o.stops == "all" else o.stops.split(","):
        visit(build, work, stop, o.turns, o.display, not o.no_results)


if __name__ == "__main__":
    main()
