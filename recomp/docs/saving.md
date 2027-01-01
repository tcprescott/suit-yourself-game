# Saving

While the game saves, the Suit Yourself card turns in the bottom right corner for a second or so. You can go on playing.
The original stops for three seconds each time, with "Saving in progress. Please do not touch the Power Button or RESET."
That window is gone, and so is the wait. The same goes for the windows while a save file is created or a damaged one is deleted.

The first start creates the save file without asking. It only does so when there is none, and shows no card.

Whatever needs you still shows the game's own messages: a damaged or incomplete save, a full disk and a failed write.

**Closing the game while it saves** is safe for your save: you keep the old one or have the new one. A save is first written to
a file beside it, `user.dat.nandsafe.tmp`, which takes its place once all of it is on the disk. If the game is stopped before that,
the next save throws the unfinished file away.

## How it is made

- `runtime/src/hle/fs_saving.cpp`: leaves out the windows and their waits. The game still waits until the file is written.
- `runtime/src/fs_saving_sign.cpp`: draws the card over the finished picture. It is read from your disc, as for the main menu's button.
- WiiCompiled's `nand_async.cpp` writes the file beside the save and swaps the two.
- `tools/testloop/saving.py` checks how long a save takes, that no window shows, and what is left when the game is killed halfway.
