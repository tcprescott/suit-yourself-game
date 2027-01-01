"""jump.py FILE COMMAND...: jump straight to a spot in a game running with FS_TEST_JUMP=FILE.

  jump.py FILE match BOARD[, NAME=VALUE]...   a new match. BOARD is a name or 1 to 18; NAME=VALUE is one of
                                              rules=standard|easy  target=N  cash=N  people=0 to 4  bankruptcies=1 to 3
                                              characters=mario/peach/...  vacant=none|some|half|all  mods=on|off  speed=1 to 3
  jump.py FILE arcade GAME       round-the-blocks, memory-block, dart-of-gold or slurpodrome
  jump.py FILE land SQUARE       the player stops there. SQUARE is a number from 0, or a kind, such as bank or stockbroker
  jump.py FILE stand SQUARE      the player is there and still has the turn
  jump.py FILE card N            play venture card N
  jump.py FILE roll N            the next roll of the die is N
  jump.py FILE cash PLAYER N     PLAYER, 1 to 4, has this much ready cash
  jump.py FILE target N          the target amount is N
  jump.py FILE win [PLAYER]      the match ends, and PLAYER wins
  jump.py FILE save NAME         keep this moment of the match
  jump.py FILE load NAME         go back to it, from anywhere
  jump.py FILE title             leave the match

Waits until the game has done it, for at most --wait SECONDS (120), given before the command. All but match, load and
title happen in a person's turn menu, and start a match when none is being played. The exit code is 1 if it didn't work.
A command that is written before the game starts skips the opening, too."""
import os
import sys
import time


def last(path):
    try:
        with open(path) as f:
            return int(f.read().split()[0])
    except (FileNotFoundError, IndexError, ValueError):
        return 0


def send(path, command):
    """Write the command, and give the number that its answer will have."""
    number = max(last(path), last(path + ".done")) + 1
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        f.write(f"{number} {command}\n")
    # The game reads the file every frame, and Windows refuses to replace a file while it is open.
    for attempt in range(100):
        try:
            os.replace(path + ".tmp", path)
            return number
        except PermissionError:
            time.sleep(0.005)
    raise OSError(f"could not update {path}")


def answer(path, number):
    """What the game said about that command: "done" or what is wrong, or None as long as it says nothing."""
    try:
        with open(path + ".done", encoding="utf-8") as f:
            words = f.read().strip().partition(" ")
    except (FileNotFoundError, PermissionError):
        return None
    return words[2] if words[0] == str(number) else None


def jump(path, command, wait=120):
    number, end = send(path, command), time.monotonic() + wait
    while time.monotonic() < end:
        said = answer(path, number)
        if said is not None:
            return said
        time.sleep(0.02)
    return f"not done within {wait:g} s; was the game started with FS_TEST_JUMP={path}, and is it waiting for a button?"


def main():
    arguments, wait = sys.argv[1:], 120
    if "--wait" in arguments[:2]:
        at = arguments.index("--wait")
        wait = float(arguments[at + 1])
        del arguments[at:at + 2]
    if len(arguments) < 2:
        sys.exit(__doc__)
    said = jump(arguments[0], " ".join(arguments[1:]), wait)
    if said != "done":
        sys.exit(said)


if __name__ == "__main__":
    main()
