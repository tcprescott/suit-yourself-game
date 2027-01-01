#!/usr/bin/env python3
"""features.py BUILD SCENARIO...: play the parts of a match that a short test match never reaches.

BUILD is a folder that build.sh printed. Each scenario starts its own game:
  cards    every venture card from --first to --last; one that gets stuck is noted, and the next begins a new match
  whole    a match of computer players on --board, to its end, and what they did: auctions, trades, stocks and so on
  broke    a player who can't pay goes bankrupt, which ends the match
  mods     dice scripts that are added, changed, broken and removed in the middle of a match
  boards   own boards with Easy Rules and several layouts
  replay   plays the match log --log again, and compares what happened with the first time
  tour     a Tour match from the main menu, won, and what the game shows after it
The logs are in WORK/features/SCENARIO, with a few small pictures. Exit code 1 when a scenario failed."""
import argparse
import glob
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "recomp", "tools")]
import games
import jumps
import matchlog
import play
import state as eyes

AUCTION = 0x70

class Person(jumps.Jumper):
    """Also bids in auctions, where people who share the controls have A, 1 and 2. A few times only, or it never ends."""
    bids = waited = 0
    def step(self):
        # A press between two turns would choose "Roll" in the next one, and send the player for a walk.
        if self.g.mode() not in (3, 0x7E): self.waited = 0
        elif self.waited < 20:
            self.waited += 1
            return self.frames(6)
        if self.g.mode() != AUCTION: self.bids = 0
        elif not any(w.startswith("+") for w in words(self)): return self.press(self.chance.choice("A12"), 20)    # who takes part, and what the auctioneer says
        elif self.bids == 6: return self.frames(20)
        else:
            self.bids += 1
            return self.press("A12"[self.bids % 3], 20)
        super().step()


def log_of(folder):
    """The newest match log of a game, with something in it."""
    logs = [f for f in glob.glob(folder + "/WiiCompiled/match-logs/*.jsonl") if os.path.getsize(f)]
    return max(logs, key=os.path.getmtime) if logs else None


def add_up(m):
    problems = []
    for log in sorted(glob.glob(m.g.folder + "/WiiCompiled/match-logs/*.jsonl")):
        found, counts = matchlog.check(log)
        m.note("%s: %s" % (os.path.basename(log), ", ".join("%s %d" % c for c in counts.most_common())))
        problems += found
    m.expect(not problems, "the match log adds up: " + "; ".join(problems[:5]))


def cards(m, a):
    stuck, start = [], "match 2, people=4, speed=3, cash=9000, target=200000"
    def begin():
        """A match in which everybody has shops, because many cards do nothing without."""
        moment = os.path.join(a.work, "features", "shops-" + os.path.basename(os.path.abspath(a.build)))
        here = m.g.folder + "/WiiCompiled/test-moments"
        if os.path.isdir(moment):
            shutil.copytree(moment, here, dirs_exist_ok=True)
            return m.go("load shops", limit=12000)
        m.go(start, limit=12000)
        for square in range(1, 24):
            m.go("land %d" % square, press=False)
            m.next_turn(limit=12000)
        with open(log_of(m.g.folder), encoding="utf-8") as log:
            m.note("shops bought: %d" % sum('"event":"buy_shop"' in line for line in log))
        m.go("save shops")
        shutil.copytree(here, moment)
    begin()
    for card in range(a.first, a.last + 1):
        try:
            m.go("card %d" % card, press=False)
            m.next_turn(limit=12000)
        except play.Failure as failure:
            if not m.g.alive(): raise
            stuck.append(card)
            m.note("card %d: %s" % (card, failure))
            begin()
    add_up(m)
    m.expect(not stuck, "cards that got stuck: %s" % stuck)


def whole(m, a):
    m.go("match %s, people=0, speed=3" % a.board)
    turns = lambda: sum(p["turns"] for p in m.g.board()["players"])
    m.until(lambda: turns() >= 1, "the first turn", limit=9000, press=True)    # the sign with the target waits for OK
    seen, since = turns(), m.g.frame()
    while m.g.mode() not in jumps.VICTORY:
        m.frames(60)
        if turns() != seen: seen, since = turns(), m.g.frame()
        m.expect(m.g.frame() - since < 30000, "a turn ends (turn %d)" % seen)
        m.expect(m.g.scene() == play.MATCH, "the match goes on")
    m.note("the match ended after %d turns" % seen); m.checkpoint("victory", settle=200)
    m.until(lambda: m.g.scene() != play.MATCH, "the end of the results", limit=9000, press=True)
    add_up(m)


def broke(m, _):
    """Somebody without shops or stocks can't pay, and one bankruptcy ends the match."""
    m.go("match 2, people=4, speed=3, cash=3000, target=60000, bankruptcies=1")
    owner = lambda: m.g.s32(jumps.BOARD + jumps.PLACE + 0x20)    # of square 1
    while owner() < 0: m.go("land 1", press=False); m.next_turn(limit=12000)
    while m.current() == owner(): m.next_turn(limit=12000)
    who = m.current()
    m.go("cash %d 1" % (who + 1)); m.go("land 1", press=False)
    m.until(lambda: m.g.mode() in jumps.VICTORY or m.g.scene() != play.MATCH, "the end of the match", limit=9000, press=True)
    m.note("in mode %02x: %s" % (m.g.mode(), m.g.board()["players"])); m.checkpoint("broke", settle=200)
    m.until(lambda: m.g.scene() != play.MATCH, "the end of the results", limit=9000, press=True)
    add_up(m)


def as_played(events):
    """The events of an online match as its replay has them: without the turns that began again, and what only the log of an online match says."""
    turns, kept, going_back = {}, [], False
    for event in events:
        name = event["event"]
        if name == "decision": going_back = False
        if name == "other" and going_back: continue    # the memory is set back to the start of the match and then to the turn
        if name == "shared_turn": turns[event["decisions"]] = len(kept)
        elif name == "shared_back":
            if event["decisions"] not in turns: break
            at = turns[event["decisions"]]
            kept[at:] = [e for e in kept[at:] if e["event"] == "turn"]    # written once, however often the turn begins
            going_back = True
        elif not name.startswith("shared_"): kept.append(event)
    online = any(e["event"].startswith("shared_") for e in events)
    return [e for e in kept if not online or e["event"] not in ("restored", "hand_over", "take_back", "time_up")]


def without_noise(events):
    """Without what differs between an online match and its replay, though both play the same: messages that close by themselves, presses
    while an auction runs (its bids have lines of their own), and when a
    die that a venture card has fixed is noted. The game rolls it once more, but the replay takes the number from the decision, so there it
    is only taken back at the end of the turn."""
    kept = []
    for event in events:
        if event["event"] == "decision" and event["mode"] in (112, 132): continue
        if "changes" in event:
            changes = [c for c in event["changes"] if c["what"] != "next_roll"]
            event = {k: v for k, v in event.items() if k != "changes"} | ({"changes": changes} if changes else {})
        if event["event"] == "roll" and kept and kept[-1]["event"] == "roll": kept.pop()
        kept.append(event)
    return kept


def replay(m, a):
    """The game was started with FS_TEST_REPLAY, so the first match is the logged one."""
    m.to_title(); m.to_match()
    turns, last = -1, m.g.frame()
    lines = sum(1 for _ in open(a.log, encoding="utf-8"))
    while m.g.scene() == play.MATCH and m.g.mode() not in jumps.VICTORY:
        m.press("A", 60)    # the intro waits for OK; during the replay nobody's buttons count
        now = sum(p["turns"] for p in m.g.board()["players"])
        if now != turns: turns, last = now, m.g.frame()
        if m.g.frame() - last > 20000: break
        if sum(1 for _ in open(log_of(m.g.folder), encoding="utf-8")) > lines: break    # then others decide
    # Compare what the rules did. The pictures draw random numbers too, so those differ between decisions. The number of
    # a roll is in its decision: the log of the replay can have another one for the rolls of venture cards.
    def events(path): return [{k: v for k, v in json.loads(line).items() if k not in ("frame", "time", "random", "value")} for line in open(path, encoding="utf-8")][1:]
    first, second = events(a.log), events(log_of(m.g.folder))
    if any(e["event"].startswith("shared_") for e in first): first, second = without_noise(as_played(first)), without_noise(second)
    for i, (was, now) in enumerate(zip(first, second)):
        m.expect(was == now, "event %d is the same: %s, now %s" % (i, was, now))
    m.note("%d of %d events are the same" % (min(len(first), len(second)), len(first)))
    m.expect(len(second) >= len(first) - 3, "the whole match was played")


def mods(m, _):
    """Scripts that come, change, break and go in the middle of a match."""
    # A match from the test menu keeps the scripts it began with, so this is one from Free Play.
    m.to_title(); m.to_match()
    m.until(lambda: sum(p["turns"] for p in m.g.board()["players"]) >= 1, "the first turn", limit=9000, press=True)
    script = m.g.folder + "/WiiCompiled/mods/dice.luau"
    def rolls():
        with open(log_of(m.g.folder), encoding="utf-8") as log:
            return [e["value"] for e in map(json.loads, log) if e["event"] == "roll"]
    def next_rolls(what, fine):
        m.frames(200)    # the game looks once a second
        # The one being rolled may still be the old script's.
        seen = len(rolls()) + 1
        m.until(lambda: len(rolls()) >= seen + 4, "four more rolls", limit=20000)
        m.note("%s: %s" % (what, rolls()[seen:]))
        m.expect(fine(rolls()[seen:]), what)
    def write(text):
        with open(script + ".new", "w") as f: f.write(text)
        os.replace(script + ".new", script)
    always = 'game.on("dice", function(player, kind, number) return %d end)\n'
    write(always % 3); next_rolls("a new script: always 3", lambda r: set(r) == {3})
    write(always % 2); next_rolls("a changed script: always 2", lambda r: set(r) == {2})
    write("game.on("); next_rolls("a script with a mistake: the last good one plays on", lambda r: set(r) == {2})
    os.remove(script); next_rolls("no script: the game's own dice", lambda r: set(r) != {2} and max(r) <= 6)
    add_up(m)


# Boards made here from the disc's own, as if somebody had made them: name, rules and layouts.
BOARDS = (("Two layouts", "Standard", ("volcano0", "volcano1")), ("Four layouts", "Standard", ("angel0", "angel1", "angel2", "angel3")),
          ("Easy board", "Easy", ("o_circuit",)), ("Easy with four", "Easy", ("o_angel0", "o_angel1", "o_angel2", "o_angel3")))


def make_boards(folder, disc):
    for name, rules, layouts in BOARDS:
        here = os.path.join(folder, name)
        os.makedirs(here)
        for layout in layouts: shutil.copy(os.path.join(disc, "files/param", layout + ".frb"), here)
        with open(os.path.join(here, name + ".yaml"), "w") as f:
            f.write("name: {en: %s}\ndesc: {en: A test}\nruleSet: %s\ntheme: Mario\ninitialCash: 1500\ntargetAmount: 9000\nbaseSalary: 200\n"
                    "salaryIncrement: 100\nmaxDiceRoll: 6\nfrbFiles: [%s]\nbackground: bg001\n"
                    "tourMode: {opponent1: Mario, opponent2: Slime, opponent3: Peach}\n" % (name, rules, ", ".join(layouts)))


def boards(m, _):
    """Own boards with Easy Rules and with several layouts: every switch leads to the next layout, and round again."""
    squares = lambda: b"".join(m.g.read(jumps.BOARD + n * jumps.PLACE, 8) for n in range(m.g.board()["squares"]))
    for name, rules, layouts in BOARDS:
        m.go("match %s, rules=%s, people=4, speed=3" % (name, rules.lower()), limit=6000)
        m.until(m.my_turn, "the turn menu", press=True)
        leads = {}    # from one layout to the next. Players who walk may stop at a switch, too.
        while len(layouts) > 1 and len(leads) < len(layouts):
            before = squares()
            m.go("land switch")
            m.until(lambda: squares() != before, "the next layout", press=True); m.frames(60)
            m.expect(leads.setdefault(before, squares()) == squares(), "the same way as before")
            m.next_turn()
        at = first = next(iter(leads), None)
        for n in range(len(leads)):
            at = leads[at]
            m.expect((at == first) == (n == len(leads) - 1), "round all the layouts")
        m.note("%s: %d squares, %d layouts, one after another" % (name, m.g.board()["squares"], max(1, len(leads))))
        m.next_turn()
    add_up(m)


def words(m): return [t[0] for t in (eyes.read(m.g.folder + "/state") or {}).get("texts", [])]


def tour(m, _):
    def say(what): m.note("%s: screen %d, %s" % (what, m.g.scene(), words(m)))
    m.to_title()
    m.until(play.SAVES, "A", "the saved games"); m.frames(500)
    m.until(play.RULES, "A", "the choice of rules"); m.frames(300)
    m.until(play.MAIN_MENU, "A", "the main menu", every=250); m.frames(330)
    for way in ("RIGHT", "UP", "DOWN", "LEFT", "DOWN", "LEFT") * 2:
        if "tour" in " ".join(map(str, eyes.selected(eyes.read(m.g.folder + "/state")) or [])).lower(): break
        m.press(way, 80)
    say("main menu")
    last = None
    end = m.g.frame() + 12000
    while m.g.scene() != play.MATCH:
        if m.g.scene() != last: last = m.g.scene(); m.frames(200); say("on the way"); m.checkpoint("before-%d" % last)
        if m.g.frame() > end: raise play.Failure("stuck", "no match, but screen %d: %s" % (m.g.scene(), words(m)))
        m.press("A", 200)
    m.until(m.my_turn, "the turn menu", limit=12000, press=True); m.frames(100); m.checkpoint("tour-match")
    m.next_turn()
    me = m.current()
    m.go("win %d" % (me + 1))
    m.until(lambda: m.g.mode() in jumps.VICTORY, "the victory"); m.checkpoint("victory", settle=300)
    m.until(lambda: m.g.scene() != play.MATCH, "the end of the results", limit=12000, press=True)
    # The best place on each board, by rules: 0 is first.
    m.note("places in the save, by slot: %s" % [m.g.read(0x804AC788 + 32 + slot * 59264 + 504, 40).hex() for slot in range(3)])
    last, end = None, m.g.frame() + 9000
    while m.g.scene() != play.MAIN_MENU:
        if m.g.scene() != last: last = m.g.scene(); m.frames(300); say("after the match"); m.checkpoint("after-%d" % last)
        if m.g.frame() > end: raise play.Failure("stuck", "never back at the main menu: %s" % words(m))
        m.press("B" if "Back" in words(m) else "A", 200)
    say("main menu again"); m.checkpoint("main-menu-again")


SCENARIOS = {f.__name__: f for f in (cards, whole, broke, replay, mods, boards, tour)}


def run(name, a):
    folder = os.path.join(os.path.abspath(a.work), "features", a.name or name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    os.environ["FS_TEST_JUMP"] = folder + "/jump"
    extra = {"replay": {"FS_TEST_REPLAY": os.path.abspath(a.log or "")}, "mods": {"FS_TEST_CPU": "1"}}.get(name)
    made = folder + "/boards" if name == "boards" else a.boards
    if name == "boards": make_boards(made, os.path.join(a.work, "disc"))
    game = games.Recomp(os.path.join(a.build, "build"), os.path.join(a.work, "disc"), folder + "/game", os.path.join(a.work, "save"),
                        a.display, scale=a.scale, extra=extra, chat="none", boards=made)
    game.jumps, problem = folder + "/jump", None
    player = Person(game, folder)
    try:
        game.start()
        SCENARIOS[name](player, a)
    except play.Failure as failure:
        problem = "%s: %s" % (failure.kind, failure)
        print("on the screen:", words(player))
    finally:
        game.stop()
    print("%s: %s" % (a.name or name, problem or "ok"), flush=True)
    return problem is None


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("scenarios", nargs="+", choices=sorted(SCENARIOS))
    ap.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ap.add_argument("--display", default=":64")
    ap.add_argument("--name", help="of the folder for pictures and logs, to run a scenario twice at once")
    ap.add_argument("--board", default="Castle Trodain")
    ap.add_argument("--boards", help="a folder with folders of custom boards, for the game to have")
    ap.add_argument("--first", type=int, default=1)
    ap.add_argument("--last", type=int, default=128)
    ap.add_argument("--log", help="the .jsonl of a match, for replay")
    ap.add_argument("--scale", type=float, default=0.25, help="of the picture; 1 for pictures worth looking at")
    a = ap.parse_args()
    if "replay" in a.scenarios and not a.log: ap.error("replay needs --log")
    sys.exit(0 if all([run(name, a) for name in a.scenarios]) else 1)
