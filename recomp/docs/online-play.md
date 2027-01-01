# Online play

"Play Online" in the main menu makes a room, joins one by its code, or finds a public one ([Public rooms](room-list.md)). The host can also copy a [link](invitations.md) that opens the room in a friend's game. The host then chooses a match in Free Play as
always, and the others take the places of computer players. The game uses our server, unless
the player chose [another one](own-server.md) or `FS_TEST_RELAY` names one.

The host can set how long a turn may take. A player has that time once for the whole turn, and everybody sees it count down.
When it is up, the computer finishes the turn, from the walk to buying and investing. The player can't stop that, and has the
next turn again. A player may have begun something that the computer never would, such as buying a shop for four times its value.
Then it goes back and decides by itself, or takes the first thing that the game accepts where it can't go back.

- Only the time in which the match waits for the player counts, not the walking, the die or other animations.
- Somebody who is asked something in another player's turn, such as whether to accept a trade, has 30 seconds, and the clock of
  the turn stands still meanwhile. After that the computer answers. An auction has its own clock.
- When a turn begins again because the games no longer matched, it has its whole time again, and extra time that was used in
  it is saved again.

Players also have extra time, for when the phone rings. When somebody's time runs out and they have extra time saved, they get
2 more minutes by themselves, once in a turn, and a line tells everybody. Everyone starts with one, gets another after every
4 turns they have played, and can save up to 3. The clock shows how many the player has. The host can choose 1, 2 or 3 minutes and
2, 4, 6 or 8 turns, or none at all. Answers in another player's turn have no extra time.

Game > Pause in the menu bar (F10) pauses the match for
everybody when the host chooses it, or more than half of the players. The clock stands still meanwhile.

Others can watch without a seat: `watching.md`.

Joining players get the host's board, rules, speed, trade limit and script mods for the match, and their own back afterwards. Mods
that are changed during the match wait until it is over. Mods that replace files can't be sent, if a mod [asks the audience](modding/audience.md) only phones in the host's room vote, and a host who plays as a Mii looks like one of the game's characters to the others.

Everything goes through the server, so players don't see each other's network addresses. While a room is open
it knows the players' names and the board; afterwards it keeps only counts of matches, without names. The
[privacy policy](https://online.suit-yourself.synack.live/privacy) has the details.

## How it is made

Every computer plays the whole match, and only the players' decisions travel. The original game was made for this: a
player can be marked as playing elsewhere, and the game then takes their decisions from a log, as in a replay.

- `fs_online_room.cpp` is the room: the connection (`libs/netplay`), who is in it, the screens' data and the host's choices
- `fs_online_menu.cpp` has the screens; those for making a room and for its players are in `fs_online_listing.cpp`
- `fs_online_match.cpp` sends the decisions made here, feeds the game with the others', and starts everyone's match from the host's
- `fs_online_moves.cpp` knows what each screen of a match lets a player do. Who sends anything else is removed
- `fs_online_timer.cpp` is the time limit, and `fs_turn_clock.cpp` its rules, which `tests/unit/turn_clock.cpp` tries alone. Only the player's own copy decides that their time is up, and it hands the rest of
  the turn to its computer player (`FsSeats::FinishTurn`). The others get those decisions like any other, so all copies and a
  replay agree. Each decision says how much time is left, and whether the computer made it. A guest whose copy
  goes on for 30 seconds longer than it says, or takes twice the limit, is removed. Once their time is up, the computer there
  has a minute for each decision
- an arcade game opens other windows for a computer player than for a person, and the others have the person's open. So a
  computer that stands in for somebody plays it by pressing their buttons (`FsSeats::ArcadeOpens`)
- `fs_online_arcade.cpp` gives the arcade games their own random numbers for what they hide, the same on every computer, and
  `fs_arcade_choice.cpp` hides it again once everybody has chosen
- the host's match travels as a match setup (`libs/matchsetup`), as in a tournament preset
- the rules draw random numbers of their own during an online match, set again after each decision, because pictures and
  sounds draw from the game's too, and those differ between computers
- the computer players run on the host only. When somebody leaves, the host's computer plays on for them; when the host
  leaves, everyone plays on alone against the computer. A walk that somebody left in the middle is taken back first
  (`FsSeats::GiveAway`), because the computer has no plan for the rest of it. A line over the match says for ten seconds who has gone
- after a broken connection, or a restart of the server, the match waits until everybody is [back in it](coming-back.md)
- the room can take long to learn that a connection is gone, so the games tell each other every 15 seconds that they are
  there. After a minute of silence the host removes a player, and a player gives up on the host.
  A game that hangs with its connection alive doesn't count as gone; the time limit is for that
- before each turn every copy tells the others a hash of its match (`fs_match_state.h`), which also covers the mods that are on. A copy that differs from
  the host's says "out of step" in the log and asks for a repair. The host then sends everybody its match as it was when
  the turn began, and the turn is played again from there, with the same random numbers. A mod that had failed on one computer only is
  on again there afterwards. A player who needs that more
  than five times in a match is removed. A line over the match tells everybody that a turn starts again

The test menu and "Test play" are off while a room is open. Somebody can still change their own copy of the game, or
its memory. What the others notice then:

- a guest's changes don't count. The others only take decisions from a guest, so cash or a square that the guest gave
  themselves exists on that copy alone, and is gone after the next repair
- a host's changes do count, because everybody goes back to the host's match. The others see that line each time. The
  game can't tell a host who cheats from a copy that is out of step by accident, so only play with a host you trust

Nobody can choose or predict the die or the next venture card, not even with a changed copy of the game, because every
player's copy adds a secret part to each draw (`libs/netplay/include/netplay/fair.h`):

- the draws are counted, and each player's parts belong to them in order. So nobody can throw a part away because they
  don't like the number, and a turn that is played again after a repair brings the same numbers
- a player who throws the die says so first. Then everybody shows their part, and every copy works out the same number.
  What the thrower's copy says it was doesn't count
- the turn order, and what a square brings once somebody has stopped there, are drawn by everybody too. That covers
  what venture cards do and how an arcade game is laid out
- in the Memory Block game and the Slurpodrome somebody chooses blindly, so everybody draws once more after the last choice.
  Only then do blocks of the same size and chests get what is in them. Whatever a changed copy finds in its memory before the choice
  is no longer true afterwards. See [Arcade games](arcade-games.md#online-what-is-hidden-is-drawn-after-the-choice)
- a venture card is drawn when it is chosen, from the draw that was made when the player stopped. So nobody knows it
  before they stop, and it is the same whichever square they pick
- a player can still leave when they have seen everyone else's part. The computer then plays on for them. If a part is
  missing for two minutes, the host removes whoever owes it

In an auction everybody bids at any moment, and its clock runs by itself. So the host decides which bid counts next and
when it is over (`fs_online_auction.cpp`), as one of the consoles did in the original's online mode. A guest's own bid
shows when the host has sent it back, and one that comes too late doesn't count. The first auction of a match begins with an
explanation that somebody has to close, so a repair and the match so far say whether it is still to come.

Guests send everything to everybody, so that nobody can tell the players different things.

Menus, the card grid, districts, building and amounts run outside the match's own step. There only the range of a number
is checked, so that a changed copy can't crash the others' games. It could still pick something that its screen doesn't offer, such as a closed row of a menu.

What arrives is untrusted. The host's match is checked number by number, and a player only decides for their own seat.
Every copy runs the others' decisions through the original game's screens and rules. An amount of stock, for example, arrives
as steps up and down, and is refused when there isn't enough cash. So a phone that plays in an online match gets the buttons for an
amount instead of typing it: the others would not see a number that was written straight into the screen.

`tools/testloop/online.py BUILD SERVER` plays a match between two to four copies on one Linux computer. Its options try
leaving, the repair, the menus, the time limit, pauses, conceding, arcade games, and a host's board and mods. It uses these.
Those that change the match, and `FS_TEST_SEATS`, only work when `FS_TEST_RELAY` is a server on the same computer
(`ws://127.0.0.1:PORT`), so that nobody can use them against others:

- `FS_TEST_ONLINE_TRACE=1` writes every decision to the log
- `FS_TEST_ONLINE=host:FILE` or `join:FILE` opens a room by itself: the host writes its code to the file
- `FS_TEST_ONLINE_DRIFT=1` changes the first player's cash before the second turn, to try the repair
- `FS_TEST_ONLINE_REPAIR_LEAVING=1` makes the host repair the match while the computer backs out of a leaver's walk
- `FS_TEST_ONLINE_SECONDS=30` is the time limit of the room that `FS_TEST_ONLINE=host:FILE` opens (`online.py --seconds 30`)
- `FS_TEST_ONLINE_WILD=1` makes a copy send numbers far outside of every list (`online.py --wild`)
- `FS_TEST_ONLINE_ARCADE=0` sends every player to an arcade game instead of throwing the die, after that many turns;
  `0,3` always to the same one, the Slurpodrome (`online.py --arcade 0 --game 3`)
- `FS_TEST_NO_PLAN=1` takes every answer from whoever plays for somebody, so that only that way out is left (`online.py --no-plan`)
- `FS_TEST_ONLINE_CARDS=1` does the same with a venture card (`online.py --cards 1`), but not in the first turn: card 3 lets the player walk on,
  and the game can't do that before somebody has thrown the die
- `FS_TEST_ONLINE_AUCTION=0` auctions a shop that nobody has at the end of every turn (`online.py --auction 0`)
