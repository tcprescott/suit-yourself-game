# Test mode

The game can press its own buttons and save its own pictures and sound, so it can be tested without
controlling or recording the desktop. Each part is off unless its environment variable is set:

| Variable | Effect |
| --- | --- |
| `FS_TEST_SHOTS=FOLDER` | saves the finished picture once a second as `FOLDER/00123.png` (12.3 seconds after the first) |
| `FS_TEST_STATE=FILE` | writes what the game is doing to `FILE`: the screen, the words in the picture, whose turn it is and everyone's cash. `tools/state.py` reads it |
| `FS_TEST_KEYS=FILE` | presses the buttons that `tools/press.py` writes to `FILE` |
| `FS_TEST_REMOTE=1` | with `FS_TEST_KEYS`: its presses count as a Wii Remote's, so the original button pictures show, to compare with the original game. Without it they count as the keyboard's. The menu bar then only comes with F10, so the picture fills the window |
| `FS_TEST_LEND=FOLDER` | plays every match on the custom board in `FOLDER`, whichever board was chosen, as a tournament does with its own board |
| `FS_TEST_INPUT=FILE` | gives the game a mouse, keys and controllers of its own, which `tools/input.py` uses through `FILE` |
| `FS_TEST_JUMP=FILE` | goes straight to a board, an arcade game, a square or a saved moment when `tools/jump.py` asks through `FILE`; see [Test menu](test-menu.md) |
| `FS_TEST_AUDIO=NAME` | saves the sound as `NAME.32000.s16` (16-bit stereo, no header; the number is the sample rate) |
| `FS_TEST_MATCH_STATE=1` | opening "Other" in a match takes the match's state and puts it back, also with damaged ones, and logs `Match state test: passed` |

```sh
python3 recomp/tools/press.py FILE A          # press A
python3 recomp/tools/press.py FILE DOWN 10    # hold down for 10 frames
python3 recomp/tools/input.py FILE click 0.5 0.3    # click there: 0 to 1 across the window, from the top left
python3 recomp/tools/input.py FILE key F10          # press a key; run it alone to see the other commands
python3 recomp/tools/input.py FILE pad             # connect a controller, and then: button a, stick 1 0
```

Follow the game with `state.py`, on any system, and look at a picture only when the look is what you are checking:

```sh
python3 recomp/tools/state.py FILE                             # what the game shows now, with a * at what a menu has selected
python3 recomp/tools/state.py FILE --until text="Buy this shop?"    # wait for something
python3 recomp/tools/state.py FILE --until screen=match --press KEYS A   # press A until then
```

The file has a line of JSON for each change. It has the words of the game's own layouts only: not the numbers over the
board, the menu bar or the windows beside the game. The place of each text is about its middle, across the whole window
with the menu bar and any black bars, so `input.py FILE click` takes it as it is. The menus inside a match don't show
what is selected. For what the rules did, read the match log.

Use a different `FILE` for each. With `FS_TEST_INPUT`, the real mouse is neither read nor moved, and the window can stay
in the background or behind others, but not minimised. `input.py` returns when the game has the input; the picture that
shows the result can be a second or two behind. Prefer it to `press.py` for anything a player does: those buttons skip the
keys, and reach the game even while the menu bar is open. Neither reaches the windows beside the game.

The folder must already exist. The pictures and sound come from the game, so never commit or share them.

## How it is made

- `runtime/include/fs_test_mode.h`, `patches/test-mode.patch`, `patches/aurora-test-mode.patch`,
  `patches/aurora-test-input.patch`, `tools/press.py`, `tools/input.py`: the test mode.
