"""state.py FILE [--watch SECONDS] [--until FIELD=VALUE] [--press KEYS BUTTON]: what a game running with FS_TEST_STATE=FILE is doing.

  state.py FILE                       the screen, the match and the words in the picture, now
  state.py FILE --watch 60            each change, for 60 seconds
  state.py FILE --until screen=match  wait for something, then show it; several must all be true at once
  state.py FILE --until text=Roll --press KEYS A
                                      also press A in FS_TEST_KEYS=KEYS every second until then

FIELD is screen, mode, player, turn (names or numbers), or text or selected: part of the words in the picture, or of the
ones a menu has selected, in capitals or not. Shown as "words" x,y with x and y as input.py takes them; * is selected.
The exit code is 0, or 1 when --until was not reached in --timeout seconds (60)."""
import argparse
import json
import os
import signal
import sys
import time

from press import press

SCREENS = {-1: "match", 1: "title", 2: "opening", 4: "rules", 7: "boards", 12: "main-menu", 13: "saves", 31: "opponents"}
MODES = {3: "turn-begins", 4: "turn-menu", 5: "die", 7: "walking", 8: "walking", 11: "buy-shop", 25: "auction",
         124: "arcade", 132: "message"}


def read(path):
    """The last whole line of the file, or None before the game has written one."""
    try:
        with open(path, "rb") as f:
            f.seek(max(0, os.path.getsize(path) - 65536))
            lines = f.read().split(b"\n")
    except FileNotFoundError:
        return None
    return json.loads(lines[-2]) if len(lines) > 1 else None


def selected(state):
    return [words for words, size in state["texts"] if 1.05 < size < 1.15]


def matches(state, field, value):
    if field in ("text", "selected"):
        words = selected(state) if field == "selected" else [t[0] for t in state["texts"]]
        return any(value.lower() in w.lower() for w in words)
    names = {"screen": SCREENS, "mode": MODES}.get(field, {})
    now = state.get(field)
    return value in (str(now), names.get(now))


def show(state):
    screen = state["screen"]
    out = "screen=%s" % SCREENS.get(screen, screen)
    if "mode" in state:
        mode = state["mode"]
        out += " turn=%d player=%d mode=%s roll=%d target=%d | " % (
            state["turn"], state["player"], MODES.get(mode, mode), state["roll"], state["target"])
        out += " | ".join("P%d cash %d worth %d level %d square %d" % (i + 1, p["cash"], p["worth"], p["level"], p["square"])
                          for i, p in enumerate(state["players"]))
    chosen = selected(state)
    for (words, _), (x, y) in zip(state["texts"], state["places"]):
        out += "\n  %s\"%s\" %.2f,%.2f" % ("*" if words in chosen else "", words, x, y)
    return out


def condition(text):
    field, _, value = text.partition("=")
    if field not in ("screen", "mode", "player", "turn", "text", "selected") or not value:
        raise argparse.ArgumentTypeError("%r is not FIELD=VALUE" % text)
    return field, value


def main():
    a = argparse.ArgumentParser(usage=__doc__)
    a.add_argument("file")
    a.add_argument("--watch", type=float)
    a.add_argument("--until", type=condition, action="append", default=[])
    a.add_argument("--press", nargs=2)
    a.add_argument("--timeout", type=float, default=60)
    a = a.parse_args()
    end = time.time() + (a.timeout if a.until else a.watch or 0)
    last, pressed = None, 0
    while True:
        state = read(a.file)
        if state and state != last and a.watch:
            print(show(state), flush=True)
        last = state or last
        reached = bool(a.until and state and all(matches(state, *c) for c in a.until))
        if reached or time.time() >= end:
            if last is None:
                sys.exit("the game has not written %s" % a.file)
            if not a.watch:
                print(show(last))
            if a.until and not reached:
                sys.exit("not reached in %g seconds" % a.timeout)
            return
        if a.press and time.time() - pressed >= 1:
            press(*a.press)
            pressed = time.time()
        time.sleep(0.05)


if __name__ == "__main__":
    if hasattr(signal, "SIGPIPE"):
        signal.signal(signal.SIGPIPE, signal.SIG_DFL)    # so that "| head" ends it quietly
    main()
