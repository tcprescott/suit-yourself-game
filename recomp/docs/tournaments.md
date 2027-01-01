# Tournaments

"Tournament", behind the Suit Yourself button of the main menu, plays a match by a preset: a file that fixes the board,
the rules, the target, the ready cash, the speed, the trade offers and the mods for everyone. "Make a preset" sets one
up, on [a panel with tabs](own-menus.md#panels), and saves it in the `tournaments` folder beside `Config.toml`. The
organiser sends that file, and the players put it in the same folder.
Renaming the file renames the preset. It is a text file; [`libs/matchsetup`](../../libs/matchsetup/README.md) explains it.

The [list](list-panels.md) shows what each preset has, with the organiser's notes, and plays, changes or deletes it. "Play" asks for the players and their characters, as Free Play does, and then starts the match without the list of
boards and the match settings. Afterwards everything of the player's own is back.

- A custom board travels inside the file, so nobody has to install it, and it doesn't join the list of boards. It has to
  be made for the rules that the preset asks for. Its own music and background stay out: whoever has the same board
  installed gets theirs, and the others an original board's.
- Script mods travel inside too. Only those run during the match, not the player's own. Mods that replace files of the
  disc can't be switched while the game runs, so a preset never has them; whoever has any is warned before the match.
- The time for a turn only counts [online](online-play.md). When it is up, a player who has [extra time](online-play.md) gets it, and
  otherwise the computer finishes the turn. A preset says how long the extra time is and how often players get it; `extra_seconds: 0` is none.
- A quick save of such a match goes on with the board and the rules, but with the player's own speed, trade
  offers and mods. If the
  board came in the file, it can't go on at all.
- The match log keeps the whole preset, and a replay uses it.

`runtime/include/fs_match_setup.h` is the way in for other features: `Use` plays the next match by a setup, and
`Current` has the one being played.

## How it is made

- `runtime/src/hle/fs_match_setup.cpp`, `runtime/src/hle/fs_tournament.cpp`, `patches/match-setup.patch`: matches by a
  preset, and the tournament screens. `setup.sh` copies `libs/matchsetup` into the build.
