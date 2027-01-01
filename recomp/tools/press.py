"""press.py KEYS_FILE BUTTON[+BUTTON...] [FRAMES]: press Wii Remote buttons in a game running with FS_TEST_KEYS=KEYS_FILE."""
import os
import sys
import time

BUTTONS = {"LEFT": 0x1, "RIGHT": 0x2, "DOWN": 0x4, "UP": 0x8, "PLUS": 0x10, "2": 0x100, "1": 0x200,
           "B": 0x400, "A": 0x800, "MINUS": 0x1000}


def press(path, buttons, frames=4):
    mask = 0
    for name in buttons.upper().split("+"):
        if name not in BUTTONS:
            sys.exit(f"unknown button {name}; use {', '.join(BUTTONS)}")
        mask |= BUTTONS[name]
    try:
        with open(path) as f:
            sequence = int(f.read().split()[0]) + 1
    except FileNotFoundError:
        sequence = 1
    with open(path + ".tmp", "w") as f:
        f.write(f"{sequence} {mask:x} {frames}\n")
    # The game reads the file every frame, and Windows refuses to replace a file while it is open.
    for attempt in range(100):
        try:
            os.replace(path + ".tmp", path)
            return
        except PermissionError:
            time.sleep(0.005)
    sys.exit(f"could not update {path}")


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    press(*sys.argv[1:3], *map(int, sys.argv[3:]))
