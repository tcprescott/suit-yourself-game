"""input.py FILE COMMAND...: use a mouse, a keyboard and game controllers in a game running with FS_TEST_INPUT=FILE.

The game gets a mouse of its own. The real one is not used, and the window may be covered or in the background.

  input.py FILE move X Y              point there: X and Y from 0 to 1 across the window, from the top left
  input.py FILE click [X Y] [BUTTON]  move there first, if given; BUTTON is left (default), middle, right, back or forward
  input.py FILE drag X Y X2 Y2 [FRAMES]   hold the left button from one place to another, in ten steps of so many frames
  input.py FILE wheel STEPS           turn the wheel up, or down if negative
  input.py FILE key NAME [FRAMES]     press a key by SDL's name for it: F10, Return, "Left Shift"; held for 4 frames
  input.py FILE pad [KIND] [N]        connect a controller: xbox (default), playstation or nintendo; N from 0 to 3
  input.py FILE unplug [N]            and take it away
  input.py FILE button NAME [N]       press a button by SDL's name: a (the lower one), b, x, y, back, start,
                                      leftshoulder, rightshoulder, dpup, dpdown, dpleft, dpright
  input.py FILE stick X Y [N]         push the left stick and let go: from -1 to 1, down and right are positive
  input.py FILE leave                 take the mouse off the window

A place in a picture from FS_TEST_SHOTS, divided by its size, gives X and Y. Returns once the game has done it.
"""
import os
import sys
import time

BUTTONS = {"left": 1, "middle": 2, "right": 3, "back": 4, "forward": 5}


def move(x, y):
    return [f"move {float(x):.5f} {float(y):.5f}"]


def press(button="left"):
    return [f"down {BUTTONS[button]}", "wait 3", f"up {BUTTONS[button]}"]


def click(*args):
    if len(args) >= 2:
        return move(*args[:2]) + ["wait 3"] + press(*args[2:])
    return press(*args)


def drag(x, y, x2, y2, frames=1):
    x, y, x2, y2 = map(float, (x, y, x2, y2))
    lines = move(x, y) + ["wait 3", "down 1", "wait 3"]
    for i in range(1, 11):
        lines += move(x + (x2 - x) * i / 10, y + (y2 - y) * i / 10) + [f"wait {int(frames)}"]
    return lines + ["wait 3", "up 1"]


def key(name, frames=4):
    return [f"keydown {name}", f"wait {int(frames)}", f"keyup {name}"]


def pad(kind="xbox", n=0):
    return [f"pad {int(n)} {kind}", "wait 10"]


def button(name, n=0):
    return [f"paddown {int(n)} {name}", "wait 4", f"padup {int(n)} {name}"]


def stick(x, y, n=0):
    return [f"padaxis {int(n)} leftx {float(x):g}", f"padaxis {int(n)} lefty {float(y):g}", "wait 4",
            f"padaxis {int(n)} leftx 0", f"padaxis {int(n)} lefty 0"]


COMMANDS = {"move": move, "click": click, "drag": drag, "key": key, "pad": pad, "button": button, "stick": stick,
            "unplug": lambda n=0: [f"unplug {int(n)}"],
            "wheel": lambda steps: [f"wheel {float(steps):g}"], "leave": lambda: ["leave"]}


def send(path, lines, timeout=30):
    """Adds the lines to the file and waits until the game has carried them out."""
    with open(path, "ab") as f:
        f.write("".join(line + "\n" for line in lines).encode())
        end = f.tell()
    limit = time.monotonic() + timeout
    while time.monotonic() < limit:
        try:
            with open(path + ".done") as f:
                if int(f.read()) >= end:
                    return
        except (OSError, ValueError):    # not there yet, or being written
            pass
        time.sleep(0.01)
    raise TimeoutError(f"the game did not take the input within {timeout} s; was it started with FS_TEST_INPUT={path}?")


def main():
    if len(sys.argv) < 3 or sys.argv[2] not in COMMANDS:
        sys.exit(__doc__)
    try:
        lines = COMMANDS[sys.argv[2]](*sys.argv[3:])
    except (TypeError, ValueError, KeyError):
        sys.exit(__doc__)
    try:
        send(sys.argv[1], lines)
    except TimeoutError as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
