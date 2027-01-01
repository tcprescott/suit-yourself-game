# More records

The results ledger has a fourth button under "Statistics": "More records". It opens five pages:

- **Overview**: matches played, victories, longest winning streak, average place, highest net worth, quickest victory and the average length of a match
- **Boards**: games, victories and best net worth on each board, community boards too
- **Opponents**: how often you finished ahead of each opponent, and they ahead of you. People are known by their name, computer players by their character
- **Dice**: how often you rolled each number, beside what a fair die gives. Rolls that a card chose or limited, and rolls for a prize, are left out
- **Matches**: every match, the latest first. OK or a click opens one, with its standings and everyone's dice; Up and Down then go to the next one

Left and Right, the keys for the next and previous tab (E and Q) and clicks change the page. The mouse wheel scrolls.
"Easy rules", "Standard rules" and "Player details" are the original's pages, unchanged.

## What counts

- The same matches as in the original's records: those played to the end, for the player whose save is open. Matches in "With friends" and [online](online-play.md) aren't counted yet, because the game closes the save before them
- Replays, matches from the board editor or the test menu, and matches that you only watch don't count
- Counting starts with the first match that is finished in a version with these pages. The original keeps only totals, so earlier matches can't be added
- A match that was suspended keeps its time and dice in `dice-of-last-match.txt`. When that is gone, its time stays out of the average, and its page says that the first rolls are missing

## Where it is kept

In `finished-matches.txt` beside `Config.toml`, one line for each match, with the names of its players. It stays on this
computer: the game never sends it anywhere. Delete the file to start again, or a line to take out one match. The original's
records are in the save and don't change.

## How it is made

- `runtime/src/fs_statistics.cpp`: the line for a match, and everything that is worked out from them. It doesn't need the game;
  `tests/unit/statistics.cpp` tries it. Unknown fields in a line are skipped, so more can be added
- `runtime/src/hle/fs_statistics_match.cpp` notes the match when the results begin (from `fs_results_page.cpp`), right after the
  game has written its own records. A save is known by its place and the date it was begun
- `runtime/src/hle/fs_statistics_page.cpp`: the pages, and the list with four buttons that takes the place of
  `Game::RecordScene` (in `FS_CreateScene`, `fs_game_menu.cpp`)
- `patches/59-statistics.patch` draws them

`tests/statistics.sh` runs the pages without the game, with made-up matches, and draws pictures.
