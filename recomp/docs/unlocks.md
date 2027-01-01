# Boards and characters

Every board and every character can be played from the start, also when nobody has chosen a save. The original keeps the
last tour's boards and some of the characters locked until you win enough.

Options > Unlock all boards and characters in the menu bar turns this off, and so does `everything = false` under
`[unlock]` in `Config.toml`. The menus follow the next time they open.

Your save isn't touched. Winning still unlocks things in it as in the original, so after turning this off you have what
you have won so far. While it is on, nothing is marked as new when you win it, because you had it already.

It doesn't cover what the shop sells for your Mii, or the trophies.

## How it is made

- `runtime/src/hle/fs_unlock.cpp`: answers the menus' question whether something is unlocked, and lets the save keep its
  own answer. `tools/testloop` turns it off, so that its menus look like the original's.
