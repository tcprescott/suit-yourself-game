#!/usr/bin/env python3
"""logos.py FOLDER [--work DIR] [--display :70]: how long the company logos at startup take.

FOLDER is what build.sh printed. Starts the game four times: without a press, and with one press during the first
logo's fade, while the first logo stands, and during the second logo. Fails when the logos take longer than they
should, or when the game does not go on to the opening. Takes about two minutes."""
import argparse
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from games import Recomp  # noqa: E402

LOGOS = 0x8047EF48    # the vtable of Strap::CompanyLogo
NAMES = {1: "wait", 2: "first logo", 3: "first fades out", 4: "second logo", 5: "second fades out", 6: "end"}
# when to press: the state, how long into it, and how many seconds all of it may take at most
RUNS = {"no press": (None, 0, 4.0), "press in the fade": (2, 0.1, 2.0), "press at the first": (2, 0.7, 2.5),
        "press at the second": (4, 0.6, 3.8)}


def find(game):
    """Where the logos are: the object that starts with their vtable and has a sensible state."""
    for block, start, size in ((0x80000000, 0x00500000, 0x01300000), (0x90000000, 0, 0x08000000)):
        try: data = game.read(block + start, size)
        except OSError: continue
        at = data.find(LOGOS.to_bytes(4, "big"))
        while at >= 0:
            state = int.from_bytes(data[at + 0x188:at + 0x18C], "big")
            if at % 4 == 0 and state <= 6: return block + start + at
            at = data.find(LOGOS.to_bytes(4, "big"), at + 1)
    return 0


def run(name, build, work, folder, display):
    state, after, most = RUNS[name]
    game = Recomp(build, work + "/disc", folder, work + "/save", display, scale=0.5).start()
    try:
        logos, limit = 0, time.time() + 60
        while not logos and time.time() < limit:
            logos = find(game)
        if not logos: return "the logos never came"
        seen, pressed = [], state is None
        while time.time() < limit:
            now, at = time.time(), game.u32(logos + 0x188)
            if at not in range(7): break    # freed
            if at and (not seen or seen[-1][0] != at): seen.append((at, now))
            if not pressed and seen and seen[-1][0] == state and now - seen[-1][1] >= after:
                game.press("A")
                pressed = True
            if at == 6: break
            time.sleep(0.005)
        parts = ["%s %.2f" % (NAMES[a], end - start) for (a, start), (_, end) in zip(seen, seen[1:])]
        if not seen or seen[-1][0] != 6: return "the logos never ended: " + ", ".join(parts)
        shown = [start for a, start in seen if a == 2]
        if not shown: return "looked too late: " + ", ".join(parts)
        total = seen[-1][1] - shown[0]
        print("%-20s %.2f s (%s)" % (name, total, ", ".join(parts)))
        while game.scene() != 2 and time.time() < limit and game.alive(): time.sleep(0.05)
        if game.scene() != 2: return "the opening never came"
        return "" if total <= most else "%.2f s, and %.1f at most was expected" % (total, most)
    finally:
        game.stop()


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument("folder")
    a.add_argument("--work", default=os.path.expanduser("~/testloop"))
    a.add_argument("--display", default=":70")
    o = a.parse_args()
    failed = 0
    for i, name in enumerate(RUNS):
        folder = os.path.join(o.work, "runs", "logos-%d" % i)
        shutil.rmtree(folder, ignore_errors=True)
        problem = run(name, os.path.join(o.folder, "build"), os.path.abspath(o.work), folder, o.display)
        if problem: print("FAILED %s: %s" % (name, problem))
        failed += bool(problem)
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
