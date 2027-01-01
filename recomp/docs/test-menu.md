# Test menu

Tools > Test menu in the menu bar jumps straight to what you want to try, without playing up to it. Scripts can do the
same, see below.

- **Match**: any of the game's boards or your own, with the rules, target, ready cash, characters and number of people
  you choose. The players come in that order, so player 1 begins. Your script mods run in it.
- **Within a match**: an arcade game, landing on a kind of square or on one by its number, a venture card, the next roll
  of the die, a player's ready cash, the target, or the victory of a player. This happens in the next turn menu of a
  person. If no match is being played, one starts, the last one that you chose here.
- **Saved moments**: keeps the match as it is in a turn menu, under a name, and goes back to it as often as you like. The
  file has everything in it, also a custom board, so you can give it to somebody else. They are in the folder
  `test-moments` beside `Config.toml`.

Good to know:

- "Land" is stopping there. What passing a square does, such as collecting a suit, doesn't happen. For that, stand on a
  square before it, choose the next roll and roll. The bank is the exception: it offers its stocks, after a promotion if
  the player has all the suits.
- If the board has no square of that kind, the one where the player stands becomes one until the turn ends.
  Squares that lead somewhere, such as cannons, only work on boards that have them.
- A match that starts here has no quick save, and leaves records and unlocks alone. A jump in any other match changes that
  match, and what you win there counts.
- A moment from a match of computer players only goes on without anybody, too. So does one that was saved with
  `FS_TEST_CPU=1`, if it is loaded that way.
- "Wins now" puts that player first in the results, whoever has more.
- After a jump, the match can't be played again from its match log.
- An arcade game has to end before the next jump.
- With phones connected ("With friends"), the phone at place 1 plays for the first player, and so on. So a phone can be
  tried on any arcade game or square at once.
- The first time, it asks you to confirm that it is for development and may break the game.
- It doesn't work in online matches, nor in the room before one. [Online play](online-play.md) says what the others notice
  when somebody changes their own copy of the game.

## From a script

Start the game with `FS_TEST_JUMP=FILE`, and use `tools/jump.py`. It returns once the game is there:

```sh
python3 recomp/tools/jump.py FILE match Alltrades Abbey, target=5000, people=2, characters=mario/slime
python3 recomp/tools/jump.py FILE arcade dart-of-gold
python3 recomp/tools/jump.py FILE land stockbroker
python3 recomp/tools/jump.py FILE save before the auction
python3 recomp/tools/jump.py FILE load before the auction
```

Run it alone to see every command. The first one can come before the game starts, and it also skips the opening.
[Test mode](test-mode.md) has the other tools for scripts.

## How it is made

- `runtime/src/hle/fs_jump.cpp`: the commands, the window and saved moments. The window makes the same commands as a script.
- `runtime/src/hle/fs_test_play.cpp`: the way into a match, which "Test play" in the board editor uses too.
- `runtime/src/hle/fs_match_state.cpp`: the state of a match as bytes, for moments.
- `tools/jump.py`: the commands for scripts.
- `tools/testloop/jumps.py`: tries every jump in the running game.
