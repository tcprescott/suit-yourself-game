#!/usr/bin/env python3
"""cpu.py BUILD [--turns N] [--jump MATCH] [--do COMMAND]... [--mods DIR]: a match in which the game's own computer player decides for the people too.

BUILD is a folder that build.sh printed. --jump is what jump.py takes after "match"; the default is four people on
Castle Trodain with a low target, so that the match ends soon. Each --do is another command of jump.py, such as
"arcade dart-of-gold" or "card 12", for the next turn, one after another. --mods is a
folder of script mods to play with. No button is pressed until the match is over, by its
target or after N turns of everybody. It fails when the match stops or gets stuck, when somebody other than the
computer decided, or when the match log doesn't add up, and prints which decisions were made.
The logs are in WORK/cpu. See recomp/docs/test-cpu.md."""
import argparse
import collections
import glob
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "recomp", "tools")]
import games
import jump
import matchlog
import play

FLAGS, VICTORY, OVER = 0x8081727C, 0x75, 0xB5
STILL = 9000    # frames without a change of the board; an arcade game takes a few thousand


def seats(game):
    """For each seat: whether the computer decides, and whether it has been the computer's from the start."""
    info = game.u32(FLAGS) + 0x218
    return [(game.u32(info + i * 0x84 + 0x54), game.u32(info + i * 0x84 + 0x58)) for i in range(4)]


def watch(player, turns):
    """Wait until the match is over, without pressing anything."""
    game, last, changed = player.g, None, player.g.frame()
    while game.scene() == play.MATCH and game.mode() not in (VICTORY, VICTORY + 1, OVER):
        board = game.board()
        if board != last: last, changed = board, game.frame()
        if game.frame() - changed > STILL: raise play.Failure("stuck", "nothing changed in mode %02x: %s" % (game.mode(), board))
        if turns and min(p["turns"] for p in board["players"]) >= turns: break
        if any(p["turns"] for p in board["players"]) and any(not by for by, _ in seats(game)):
            raise play.Failure("seat", "a seat waits for a person: %s" % seats(game))
        player.frames(20)
    return last


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("--jump", default="Castle Trodain, people=4, target=2500, cash=2000, speed=3")
    ap.add_argument("--do", action="append", default=[], metavar="COMMAND")
    ap.add_argument("--boards", help="a folder with folders of custom boards, for the game to have")
    ap.add_argument("--mods")
    ap.add_argument("--turns", type=int, default=0)
    ap.add_argument("--work", default=os.path.expanduser("~/testloop"))
    ap.add_argument("--display", default=":64")
    o = ap.parse_args()
    folder = os.path.join(o.work, "cpu")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    jumps, problems, last = folder + "/jump", [], None
    game = games.Recomp(o.build + "/build", o.work + "/disc", folder + "/game", o.work + "/save", o.display, scale=0.25, mods=o.mods,
                        extra={"FS_TEST_JUMP": jumps, "FS_TEST_CPU": "1"}, boards=o.boards)
    try:
        number = jump.send(jumps, "match " + o.jump)
        game.start()
        player = play.Player(game, folder, lambda text: None)
        for command in [None] + o.do:
            if command: number = jump.send(jumps, command)
            end = game.frame() + STILL
            while (said := jump.answer(jumps, number)) is None:
                if game.frame() > end: raise play.Failure("jump", "%s: no answer in mode %02x" % (command or "match", game.mode()))
                player.frames(5)
            if said != "done": raise play.Failure("jump", said)
            print("%s: done, turns %s" % (command or "match", [p["turns"] for p in game.board()["players"]]), flush=True)
        people = [i for i, (_, always) in enumerate(seats(game)) if not always]
        last = watch(player, o.turns)
        print("people's seats: %s; mode %02x at the end; %s" % (people, game.mode(), last))
        if not o.turns and game.mode() not in (VICTORY, VICTORY + 1, OVER): problems.append("the match ended without a victory")
    except play.Failure as failure:
        problems.append("%s: %s" % (failure.kind, failure))
        if game.alive(): game.shot(folder + "/failure.png")
    finally:
        game.stop()
    for path in glob.glob(folder + "/game/WiiCompiled/match-logs/*.jsonl"):
        problems += matchlog.check(path)[0]
        with open(path, encoding="utf-8") as f: events = [json.loads(line) for line in f]
        made = collections.Counter((e.get("player"), e.get("mode")) for e in events if e["event"] == "decision")
        for who in sorted({p for p, _ in made if p is not None}):
            print("player %s: %s" % (who, ", ".join("%s %d" % (what, n) for (p, what), n in made.most_common() if p == who)))
        print("events: " + ", ".join("%s %d" % e for e in collections.Counter(e["event"] for e in events).most_common()))
    print("\n".join(problems) or "ok")
    return 1 if problems else 0


if __name__ == "__main__": sys.exit(main())
