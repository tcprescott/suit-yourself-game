# matchsetup

Reads, checks and writes the settings of a match as one text, so that everyone plays by the same ones. A tournament's
organiser shares it as a file; an online host can send the same text. C++17 and yaml-cpp, no game code or files.

    cmake -S libs/matchsetup -B build && cmake --build build && ctest --test-dir build

- `read()` takes a text that may come from a stranger. It checks every size, number and name, and says what is wrong.
- `check()` says why a setup can't be used, for one that was put together by hand.
- `write()` makes a text that reads back as the same setup.

## The file

```yaml
match_setup: 1             # the version of the format
name: Winter cup
notes: Best of three.      # for the players
rules: standard            # or easy
board: Alefgard            # by its English name, or a custom board; see below
target: 20000
ready_cash: 2500           # leave it out for what the board gives
bankruptcies: 1            # how many end the match, 1 to 3
turn_order: drawn          # or as_picked
arcade: all                # or round_the_blocks
computer_trades: true      # whether computer players offer to trade or buy shops
vacant_plots: none         # some, half or all; Standard Rules only
speed: 2                   # 1 is the original, up to 3
turn_seconds: 120          # for a whole turn, in online matches; 0 is no limit
extra_seconds: 120         # added once when a player's time is up, if they have it saved; 0 is none
extra_every: 4             # how many turns a player plays until they get it again. Everyone starts with one, 3 at most
trade_offers_per_turn: 0   # that a player may make to the same player, up to 9; 0 is no limit, as in the original
chat: none                 # what the characters say: normal or fast too. Left out, it is up to each player
mods:                      # the script mods that run, in this order, and no others
  - name: double_salary.luau
    source: |
      game.on("salary", function(player, amount) return amount * 2 end)
```

Files from before version 0.2.0 can have `move_seconds` instead, the time for one decision. A turn could take four times as
long then, so that is what they give a turn now.

Only `match_setup`, `name`, `board` and `target` are needed. An unknown setting is an error, not ignored: the match
would not be the one the organiser meant. So a new setting needs a new version number, unless older copies may refuse
the files that use it.

A custom board is in the file whole, as the text of its `.yaml` file and its `.frb` files in base64:

```yaml
board:
  settings: |
    name: {en: My board}
    frbFile1: layout1
    ...
  layouts:
    layout1: STREVAAA...
```

Limits: 4 MB for the file, 255 layouts of 64 KB, 32 mods of 256 KB. Names of layouts and mods must be plain file names on
every system. YAML's aliases and deep nesting are refused.
