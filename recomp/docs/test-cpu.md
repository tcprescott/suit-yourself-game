# The computer decides for people in tests

Start the game with `FS_TEST_CPU=1`, and its own computer player decides for every person who plays on this copy. A test
then needs no script for the match: nobody has to press anything from the first turn to the results. It works on every
system, and is off unless the variable is set.

The seats stay people's seats, as with "Out for lunch" in the game's own turn menu. In an online match, each copy decides
for its own seat and sends the decision as it would a person's. So start every copy with it, and each plays for itself:

```sh
FS_TEST_CPU=1 FS_TEST_STATE=FILE Suit-Yourself      # on Windows, set the variables first
python3 recomp/tools/state.py FILE --watch 600      # follow the match for 10 minutes
```

With `FS_TEST_JUMP` as well, `tools/jump.py` starts the match, and its other commands happen in the next turn, whoever has
it. See [Test menu](test-menu.md).

What it doesn't test:

- **Menus and buttons.** The computer's decisions skip them. Up to the match, a script still has to press buttons or use
  `jump.py`, which doesn't work online. The windows inside a match, and keys, mouse and phones, need tests of their own.
- **The time limit online**, which only counts for a person who has to decide.
- **Moves that the computer never makes**, such as what only a person would try. `online.py --cheat` sends some.

## How it is made

- `runtime/src/hle/fs_test_cpu.cpp`: hands the seats over through `FsSeats`, see [Seats](seats.md).
- `tools/testloop/cpu.py`: plays a match to its end without a press, and prints which decisions came up.
- `tools/testloop/online.py --cpu`: the same with several copies online, which have to agree at the end.
