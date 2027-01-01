# Dice rolls in the results

After a match, the results have one more page: press Down on the last page. The mouse wheel and clicks on the arrows
turn the pages too. The new page counts how often each player rolled each number, with the number of rolls and their
average beside what a fair die gives. Rolls that a card chose or limited, and rolls for a prize, are left out of these
counts.

"Copy results" there (+, or R on the keyboard) puts the standings and every roll in order on the clipboard as plain
text, to paste in a chat. The rolls are kept whether the match log is on or not.

A suspended match keeps its rolls in `dice-of-last-match.txt` beside `Config.toml`, which holds the players' names and how long
it was played. When
that file is gone or belongs to another match, the copied text says that the first rolls are missing.

The page is the game's own assets page with other words and numbers in it; see `runtime/src/hle/fs_results_page.cpp`.

## How it is made

- `runtime/src/hle/fs_dice.cpp`, `fs_results_page.cpp`: every roll of the match, and its page in the results.
