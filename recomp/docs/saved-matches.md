# Saving a match with friends

"Other" in the menu of a match with friends has "Quick save", as in a match played alone. After "With friends" and the
choice of rules, the game then offers to go on with the match before it asks how many play.

Each saved match is a file in the `saved-matches` folder beside `Config.toml`, named after when it was saved, and can be
copied to another computer. The menu offers the newest one for the rules you choose. Saving a match that went on from
a file replaces that file, and playing it to the end deletes it. To go back to an older match, move the newer files
elsewhere. A damaged file is never loaded. The file also holds the dice rolls so far. The quick saves of matches played
alone stay in the game's own save.

## How it is made

- `runtime/src/hle/fs_saved_matches.cpp`: quick save for matches with friends. To the game, a file looks like one of the
  places for quick saves in its own save.
- `runtime/src/hle/fs_match_state.cpp`: the state of a match as bytes, checked before it is put back, and a hash of it to
  compare two machines. For saved matches and online play.
