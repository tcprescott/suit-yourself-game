# Match log

Press F10, choose Tools > Match log and tick "Write a log of each match", or set `enabled = true` under `[match_log]` in
`Config.toml`. It is off otherwise. Each match then leaves two files in the `match-logs` folder beside `Config.toml`:

- `.txt`, to read: every roll, square, payment, purchase, stock trade, venture card and promotion, with what it changed,
  and the standings at each turn. A salary is split into its base, promotion bonus, tenth of the shop value and
  whatever mods added.
- `.jsonl`, for tools: the same with one event in each line, plus every decision of every player, the random seed, the
  match settings and a hash of each mod. Players count from 1, squares and districts from 0.

The log compares the board before and after each rule instead of trusting the rule, so it also shows what a mod or a bug
changed. A change that belongs to no known rule is listed as "Other changes". `tools/testloop/matchlog.py` adds a log
up again and says what does not fit. Going back a step or a turn is logged too, not erased.

The files hold the players' names. In code, wrap a rule in a `MatchLog::Step` to give its changes a name of their own;
see `runtime/include/fs_match_log.h`.

## Replays

Suit Yourself > Replays in the main menu lists the last ten logged matches and starts the one you choose. "Match log" lists them too: pick one, then start any Free Play match: it becomes that match,
with its board, players and rules, and plays itself. Nobody's buttons or computer players decide anything until the
recording ends; then the players take over from there. A match that ended in a quick
save stops just before it. This also works with the log of a match that crashed.

The mods must be the ones the match was played with, except in a tournament match, whose log has them; the log's `start` line has their names and hashes. Only a log that
was on from the start of the match can be played, so matches that went on from a quick save are not listed.

A replay never changes the player's save, not even after the players took over: no quick save (their own stays), no
records and no unlocks. The save data in memory and the settings chosen in the menus come back when the menus open.

What an arcade game hides is laid out from one number, which the log keeps, so a replay plays arcade games again too.

If the match goes another way than the recording, the players take over after two minutes, or half a minute in an arcade
game, and a window says so. To check a replay, compare
its own log with the first one. `FS_TEST_REPLAY=LOG.jsonl` plays a log in the first match after the start, without the
menu.

## How it is made

- `runtime/src/hle/fs_match_log.cpp`: writes the match log and has the wrapped rules.
- `runtime/src/hle/fs_replay.cpp`: plays a match again by giving the game its decisions through the log that network
  matches use.
