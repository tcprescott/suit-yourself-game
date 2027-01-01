# Quick chat

The players of an online room can say ten ready-made phrases, such as "Nice move!", in the lobby and during a match. T opens
the list, and a number key or a click says one. The same is under "Quick chat" in the room's menu and in a match's "Suit
Yourself" list, for controllers, and in the menu bar's Game menu.

Nobody can type anything. A game sends message 108 with the number of a phrase to everybody in the room (`fs_online_room.cpp`),
and each game shows it in its own language. The server only passes it on, as it does with the match, and nothing is recorded.
The code is `runtime/src/hle/fs_quick_chat.cpp`.

- **A new phrase** goes into `Phrases()`. Its place in the list is its number, which is fine to change: only games of the same version play together.
- **The limit** is three phrases at once, and then one in three seconds. Every game counts that for each of the others, so
  a changed game can't get around it.
- **Muting** hides one player's phrases until they leave the room or the room closes.
- **Whoever sends anything else** than the number of a phrase is removed, as with everything in a match that no honest game sends.

Typed chat was built too, with recording, reports and rules, but it isn't part of the game. It can come back once
there are accounts: without them, a ban can only go by network address.

## Tests

- `recomp/tests/quick_chat.sh` runs the code against a room server without the game, also with what a changed game could send
- `tools/testloop/online.py BUILD SERVER --say` has everybody say something in a real match
