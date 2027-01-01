#!/usr/bin/env python3
"""bigmatch.py BUILD SCENARIO...: what large boards need besides a match of computer players (cpu.py --boards).

  overview  the districts at the stockbroker: eight shops, then on a small board again as before
  wheels    every switch of Nine Wheels turns the rings, and a player walks on afterwards
  resume    a quick save on Big Grid, and the match goes on after the game was started again, with what a mod remembers
  state     takes the match apart and puts it together again, with a quick save that is packed
BUILD is a folder that build.sh printed. The boards come from bigboards.py. Pictures and logs are in WORK/bigmatch."""
import argparse
import glob
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "recomp", "tools")]
import bigboards
import features
import games
import jumps
import matchlog
import play


def start(m, board, more=""):
    m.go("match %s, people=2, speed=3%s" % (board, more), limit=9000)
    m.until(m.my_turn, "the turn menu", press=True)


def overview(m, shape):
    for board in ("Big Loops", "Nine Wheels", "Alltrades Abbey"):    # the last is an original one
        start(m, board, ", cash=9000")
        m.go("land stockbroker", limit=9000)
        for _ in range(12):
            m.frames(60)
            said = features.words(m)
            if any("District" in w for w in said) and len(said) > 20: break
            m.press("A", 40)
        else: m.expect(False, "the districts of " + board)
        m.frames(120)
        m.note("%s: mode %02x, %s" % (board, m.g.mode(), said))
        m.checkpoint("overview-%s-%s" % (shape, board.replace(" ", "-")), settle=60)
        m.press("DOWN", 60)
        m.checkpoint("overview-%s-%s-2" % (shape, board.replace(" ", "-")), settle=60)


def wheels(m, _):
    start(m, "Nine Wheels")
    places = lambda: [m.g.read(jumps.BOARD + n * jumps.PLACE + 2, 4) for n in range(m.g.board()["squares"])]
    first = places()
    seen = []
    for turn in range(4):
        before = places()
        m.go("land switch")
        m.until(lambda: places() != before, "the next layout", press=True)
        m.checkpoint("turning-%d" % turn, settle=0)
        m.frames(200)
        seen.append(places())
        m.next_turn()
    m.expect(seen[3] == first, "four switches turn the rings all the way round")
    m.expect(len({tuple(s) for s in seen}) == 4, "and they are in four places")


def state(m, _):
    for board in ("Big Loops", "Big Grid", "Nine Wheels", "Castle Trodain"):
        start(m, board)
        m.next_turn()
        m.frames(60)
        m.press("UP"); m.press("A", 80)
        m.frames(120)
        log = open(glob.glob(m.g.folder + "/*.log")[0], encoding="utf-8", errors="replace").read()
        said = [l for l in log.splitlines() if "Match state test" in l]
        m.note("%s: %s" % (board, said[-2:]))
        m.expect(said and "passed" in said[-1], "the state of " + board)
        m.press("B", 80)


def to_board(m, name):
    """Through the list of boards to this one."""
    for _ in range(60):    # presses get lost on a busy computer
        if any(name in w for w in features.words(m)): return
        m.press("LEFT" if "Get more boards" in features.words(m) else "RIGHT", 100)    # the last one: one too far
    raise play.Failure("menu", "no board %s in the list" % name)


# Rolls 1 in the first turn, 2 in the second and so on, from what it remembers.
COUNTER = """game.on("turn_begins", function()
	game.memory.turns = (game.memory.turns or 0) + 1
end)
game.on("dice", function(player, kind, number)
	if kind == "move" and #game.squares == 128 then return game.memory.turns end
end)
"""


def resume(m, _):
    """Started from the menus, since a match from the test menu has no quick save."""
    # The script takes the first rules on the list, which are the easy ones.
    settings = m.g.folder + "/WiiCompiled/boards/Big Grid/big-grid.yaml"
    with open(settings) as f: text = f.read()
    with open(settings, "w") as f: f.write(text.replace("ruleSet: Standard", "ruleSet: Easy"))
    m.to_title(); m.to_match(choose_board=lambda: to_board(m, "Big Grid"))
    m.next_turn()
    for _ in range(8):    # presses get lost on a busy computer
        m.press("UP"); m.press("A", 200)
        if "Quick save" in features.words(m):
            for _ in range(3): m.press("UP", 100)    # from the first line, past the last two
            m.press("A", 300)
            if "Yes" in features.words(m) and not any("Give up" in w for w in features.words(m)): break
        m.press("B", 200)
    m.note("the question: %s" % features.words(m))
    m.checkpoint("quick-save")
    before = m.g.board()
    for _ in range(12):
        if m.g.scene() != play.MATCH: break
        m.press("A", 150); m.note("%d %s" % (m.g.scene(), features.words(m)[:12]))
    kept = rolls(m)
    m.expect(len(kept) > 1 and kept == list(range(1, len(kept) + 1)), "the mod counts turns: %s" % kept)
    m.g.stop(); m.g.launch()
    m.to_title()
    for _ in range(25):
        if m.g.scene() == play.MAIN_MENU and "Free Play" in features.words(m) and "Yes" not in features.words(m): m.press("DOWN", 80)
        m.press("A", 200); m.note("%d %s" % (m.g.scene(), features.words(m)[:12]))
        if m.g.scene() == play.MATCH and m.g.board()["squares"]: break
    m.until(m.my_turn, "the turn menu again", press=True)
    after = m.g.board()
    m.expect(before == after, "the same match goes on, before: %s" % before)
    m.next_turn()
    m.expect(rolls(m)[:1] == [len(kept) + 1], "the mod goes on counting after %s: %s" % (kept, rolls(m)))


def rolls(m):
    """Of the match that is being played, as every start of the game has a log of its own."""
    with open(features.log_of(m.g.folder), encoding="utf-8") as log:
        return [e["value"] for e in map(json.loads, log) if e["event"] == "roll"]


SCENARIOS = {"overview": overview, "wheels": wheels, "state": state, "resume": resume}


def run(build, name, work, display, scale, shape):
    folder = os.path.join(os.path.abspath(work), "bigmatch", name + ("" if shape == "standard" else "-" + shape))
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    bigboards.main(folder + "/boards")
    if name == "resume":    # what a mod remembers is in the same place as the match
        os.makedirs(folder + "/mods")
        with open(folder + "/mods/counter.luau", "w") as f: f.write(COUNTER)
    os.environ["FS_TEST_JUMP"] = folder + "/jump"
    game = games.Recomp(os.path.join(build, "build"), os.path.join(work, "disc"), folder + "/game", os.path.join(work, "save"), display, scale=scale,
                        extra={"FS_TEST_MATCH_STATE": "1"}, chat="none", boards=folder + "/boards",
                        mods=folder + "/mods" if name == "resume" else None, unlock=True)
    game.jumps, problem = folder + "/jump", None
    player = features.Person(game, folder)
    try:
        game.start()
        SCENARIOS[name](player, shape)
    except play.Failure as failure:
        problem = "%s: %s" % (failure.kind, failure)
        if game.alive(): game.shot(folder + "/failure.png")
    finally:
        game.stop()
    for log in glob.glob(folder + "/game/WiiCompiled/match-logs/*.jsonl"):
        problems, _ = matchlog.check(log)
        problem = problem or (problems and "match log: " + problems[0]) or None
    print("%s: %s" % (name, problem or "ok"), flush=True)
    return problem is None


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("scenarios", nargs="+", choices=sorted(SCENARIOS))
    ap.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ap.add_argument("--display", default=":66")
    ap.add_argument("--scale", type=float, default=0.5)
    ap.add_argument("--shape", default="standard", help="a name for the pictures")
    a = ap.parse_args()
    sys.exit(0 if all([run(a.build, name, a.work, a.display, a.scale, a.shape) for name in a.scenarios]) else 1)
