"""Play the game by script from startup into a Free Play match, noting what happens at each checkpoint.

The script waits for the game's own state (which screen it is on, what the match is doing) and counts the game's
own frames, so it works at any speed and drives the original and the recomp the same way."""
import json
import os
import random
import time

OPENING, TITLE, SAVES, RULES, MAIN_MENU, OPPONENTS, BOARDS, MATCH = 2, 1, 13, 4, 12, 31, 7, -1
TURN_BEGINS, WALKING = 3, (7, 8)  # what a match can be doing; 4 is the turn menu, 5 the dice, 11 buying a shop
ARCADE, CARD_GRID = 124, 26
AUCTION = 112    # everybody bids
NO_PROGRESS = 40      # seconds without a new frame before the game counts as frozen
STATIC = (0, 0x2FA0)  # squares and districts in g_board: the same for everyone when a match starts


class Failure(Exception):
    def __init__(self, kind, text): super().__init__(text); self.kind = kind


class Player:
    patience = 1

    def __init__(self, game, folder, say=print):
        self.g, self.folder, self.say, self.start = game, folder, say, time.time()
        self.checkpoints, self.at = [], "startup"
        os.makedirs(folder, exist_ok=True)

    def frames(self, n):
        """Wait n game frames, and notice when the game stops or freezes."""
        end = self.g.frame() + n
        last, since = None, time.time()
        while True:
            if not self.g.alive(): raise Failure("stopped", "the game stopped by itself (exit code %s)" % self.g.p.poll())
            now = self.g.frame()
            if now >= end: return
            if now != last: last, since = now, time.time()
            elif time.time() - since > NO_PROGRESS: raise Failure("froze", "no new frame for %d seconds" % NO_PROGRESS)
            time.sleep(0.004)

    def press(self, button, after=40):
        self.g.press(button)
        self.frames(after)

    def until(self, wanted, buttons, what, limit=6000, every=60):
        """Tap the buttons in turn until the game reaches the wanted screen."""
        end, i = self.g.frame() + limit, 0
        while self.g.scene() != wanted:
            if self.g.frame() > end: raise Failure("stuck", "never reached %s" % what)
            self.press(buttons[i % len(buttons)], every)
            i += 1

    def checkpoint(self, name, settle=0, **facts):
        self.frames(settle)
        self.g.shot(os.path.join(self.folder, "%s.png" % name))
        self.at = name
        self.checkpoints.append(dict(name=name, frame=self.g.frame(), seconds=round(time.time() - self.start, 1),
                                     scene=self.g.scene(), mode=self.g.mode(), **facts))
        self.say("%6.1f s  frame %6d  %s" % (time.time() - self.start, self.g.frame(), name))

    def opening(self, seconds=90):
        """Let the opening play without skipping it, taking pictures as fast as possible."""
        self.until(OPENING, "2", "the opening", every=30)
        end, i = time.time() + seconds, 0
        while self.g.scene() != TITLE and time.time() < end:
            self.g.shot(os.path.join(self.folder, "opening-%04d.png" % i))
            self.frames(3)
            i += 1
        self.checkpoint("opening")

    # --- the route
    def to_title(self):
        self.until(TITLE, ["2", "A"], "the title screen", limit=9000)
        self.checkpoint("title", settle=100)

    def to_match(self, from_menu=False, first="DOWN", choose_board=None):
        if not from_menu:
            self.until(SAVES, "A", "the saved games")
            self.checkpoint("saved-games", settle=500)
            self.until(RULES, "A", "the choice of rules")
            self.checkpoint("rules", settle=300)
            self.until(MAIN_MENU, "A", "the main menu", every=250)
        self.frames(330)
        if first: self.press(first)
        self.checkpoint("main-menu")
        self.until(OPPONENTS, "A", "the choice of opponents", every=250)
        self.checkpoint("opponents", settle=300)
        self.press("A", 200)
        for _ in range(2):
            self.press("RIGHT")
            self.press("A", 200)
        self.checkpoint("opponents-chosen")
        # On a busy computer a press can get lost. Then A stays on somebody who is taken already.
        for _ in range(3):
            if self.g.scene() == BOARDS: break
            self.press("A", 250)
        while self.g.scene() == OPPONENTS and self.g.frame() < 60000:
            self.press("RIGHT", 30)
            self.press("A", 250)
        self.until(BOARDS, "A", "the choice of board", every=250)
        self.checkpoint("boards", settle=300)
        if choose_board: choose_board()
        self.press("A", 200)
        self.until(MATCH, "A", "a match", every=250)
        end = self.g.frame() + 3000
        while self.g.mode() < 0 or not self.g.board()["squares"]:
            if self.g.frame() > end: raise Failure("stuck", "the match never loaded")
            self.frames(10)
        self.checkpoint("match-start")
        # The squares are still being filled in until just after the first turn begins.
        while self.g.mode() != TURN_BEGINS:
            if self.g.frame() > end + 3000: raise Failure("stuck", "the first turn never began")
            self.press("A", 20)
        self.frames(10)    # the last bytes come 2 frames later
        self.checkpoint("first-turn", settle=60, board=self.g.board(), squares=self.g.read(0x8054CE18 + STATIC[0], STATIC[1]).hex())

    def play_turns(self, turns, limit=30000, until=None):
        """Play until every player has had this many turns, saying yes to everything. The same presses every run.
        Or until `until` says so, which is asked before every press."""
        end, i, last, changed = self.g.frame() + limit, 0, None, self.g.frame()
        chance, way, mode, mode_since = random.Random(1), "RIGHT", None, self.g.frame()
        log = open(os.path.join(self.folder, "match.jsonl"), "w")
        while True:
            board = self.g.board()
            done = min(p["turns"] for p in board["players"])
            if board != last:
                changed = self.g.frame()
                log.write(json.dumps(dict(frame=changed, mode=self.g.mode(), **board)) + "\n"); log.flush()
                if last is None or sum(p["turns"] for p in board["players"]) != sum(p["turns"] for p in last["players"]):
                    total = sum(p["turns"] for p in board["players"])
                    self.checkpoint("turn-%02d" % total, cash=[p["cash"] for p in board["players"]])
                last = board
            if done >= turns or (until and until()): return
            now = self.g.frame()
            if mode == ARCADE and self.g.mode() != mode: changed = now
            still = self.patience * (15000 if self.g.mode() == ARCADE else 6000)    # a race takes minutes
            if now - changed > still: raise Failure("stuck", "nothing changed in the match for %d frames" % still)
            if now > end: raise Failure("stuck", "%d turns each took more than %d frames" % (turns, limit))
            if self.g.mode() != mode: mode, mode_since = self.g.mode(), now
            lost = now - mode_since > (300 if mode == CARD_GRID else 1500)    # on the grid, the cursor may start on a taken card
            if mode == AUCTION and 1500 < now - mode_since < 3000: self.frames(30)    # or two of them would bid until nobody has any cash
            elif mode in WALKING or (lost and i % 3 == 0):
                if chance.random() < 0.45: way = chance.choice(["UP", "RIGHT", "DOWN", "LEFT"])
                self.press(way, 20)
            else:
                self.press("B" if lost and i % 3 == 1 else "A", 30)
            i += 1
