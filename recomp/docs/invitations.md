# Links to rooms

The host of an online room can copy a link and send it to friends. Whoever opens it comes to a page of the website, whose
button opens the game with a question: "You're invited to a room". After "Join" they are in the room.

- **Copy it:** in the room, choose the row "Code". The link has the room's code in it, so whoever has the link can join, just
  as with the code
- **Without the game:** the page says what Suit Yourself is, where to get it, and that it needs the player's own disc. The
  link works again afterwards
- **During the first set-up:** the link waits until the game is made, and the game then asks
- **While the game runs:** it comes to the front. In the main menu and in Suit Yourself's own menus it asks at once. Anywhere
  else, a line says to go to the main menu, and a match is never interrupted
- **In another room:** the game asks before it leaves it, or closes it if it is the player's own
- **The room is full, closed or in a match, or its host has another version of the game:** the game says so after "Join", with
  the same words as for a code that was typed
- **Links open rooms on Suit Yourself's own server only.** On [a server of one's own](own-server.md) the row copies the code. If a
  player who chose another server opens a link, the game asks before it changes back

The game always asks, and nobody hears of an invitation until the player says yes. The question doesn't show the room's code,
because viewers of a stream could use it. The link's page doesn't get it either: what comes after `#` stays in the browser.

To get the original back: nothing happens unless somebody opens a link. "Play Online" and typed codes work as before.

## The links

    https://suit-yourself.synack.live/join#CODE     the page
    suit-yourself://join/CODE                       its button, which opens the game

`CODE` is a room's code, or the longer ID of a room in the [public list](room-list.md). `suit-yourself://` alone starts the game
or brings it to the front. Any other word than `join` gets the answer that the link needs a newer version, so new kinds can be
added later; `make` is set aside for rooms that a Discord bot arranges.

## How it is made

- `installer/app/suit_yourself/links.py`: the system starts the setup program with a link. It writes the link to `invitation.txt`
  in the player's folder. A game that runs takes it within a third of a second and deletes the file; if the file stays, the
  program starts the game, or the setup
- The installer on Windows, `Info.plist` on macOS and the menu entry on Linux tell the system about `suit-yourself://`. On Linux
  the entry is written when the game has started once. A portable copy on Windows that was never installed gets no links
- macOS gives links to the program that runs. In the game they come through SDL as if a file had been dropped on the window
- `fs_invitation_link.h` reads a link, `hle/fs_invitation.cpp` asks the player. The main menu is opened by its own button
  "Play Online", which the game presses itself
- The page is in the website's repository

Links come from strangers. The setup program passes on only what has the form of one, and ignores everything after it on its command line.
The game reads only a word and a code from it. A link can't name a server, a file or a player.

Other parts of the game can use `FsInvitation::Take` with a link or a code, at any time and from any thread.

Tests: `recomp/tests/unit/invitation_link.cpp`, `installer/tests/test_links.py`, and `recomp/tests/room_list.sh`, which
joins rooms on a server on the same computer.
