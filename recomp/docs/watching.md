# Watching an online match

"Watch a match" in "Play Online" asks for the online agreement (`privacy.md`) if need be, and opens somebody's room by its
code, before the match or partway. The match then runs in the watcher's own copy of the game, with the host's board and
rules, and nobody there decides anything. B or Escape twice, or Game > Watching in the menu bar (F10), ends it. Whoever tries
to join a room that is full or playing is asked whether to watch.

The host chooses in "Make a room" who may watch, and can change it under Settings in the room and, during a match, under
Game > Watching:

- **anyone with the code** of the room, which is how it starts
- **ask me**: the host lets each of them in. Until then they get nothing from the room, not even the players' names
- **a second code**, which is only for watching. It never shows the room's own code
- **nobody**, which also sends away whoever watches

Up to eight people can watch. Players are told who comes, see an eye with the number while anybody is there, and find the
names in the room and under Game > Watching. The host can send each of them away there. Watchers see each other's names too.
They also see the players' quick chat (`quick-chat.md`), and can't send any.

The code opens a public room for watching too, but the list doesn't offer it yet. Whoever the host has banned (`room-list.md`)
can't come back to watch.

Sending somebody away switches the room to "ask me", so that they can't simply come back. After three refusals the question no
longer opens by itself; whoever still asks is listed under Game > Watching.

## How it is made

- The room (`libs/netplay`, `relay/`) keeps watchers apart from players: they have no player's number, don't count when a room
  is full, and get only what the players send to everybody. Whatever a watcher sends closes their connection.
- `fs_online_watch.cpp` has the host's side (who may, sending the match so far) and the watcher's (getting it, leaving, trying again)
- `fs_online_catchup.cpp` writes and reads the match so far: the match's setup, its state when the turn began, who has which
  seat, and everything decided since. It is the same state that a repair sends (`online-play.md`)
- `OnlineMatch::Follow` begins that match and plays the turn again up to now. What arrives meanwhile waits in order
- the host sends the match so far at 128 KB a second at most, shared by all who come, so that the relay's limit is far away
  and the players notice nothing
- when the copy is out of step with the host's, a watcher asks for the match again, up to five times in ten minutes, and after a
  lost connection for up to five minutes ([coming back](coming-back.md)). That never makes the players repeat a turn
- whoever the host has let in needn't ask again for three minutes after they left

**Fair draws.** A watcher adds no part to a draw, so nobody waits for one, and gets the players' parts when the players do. The
state that the host sends holds only parts that everybody has seen, never the host's own next one. A watcher who talks to a player can
tell them nothing that isn't in that player's own copy already, so there is no delay.

A script mod that keeps numbers of its own from earlier turns can differ for somebody who comes partway.

A host who plays as a Mii looks like one of the game's characters to watchers, as to the other players (`miis.md`).

## Lines over a match

`fs_match_lines.h` draws the name plates over a match in the game's own font: pauses, news, the time limit, and whatever comes
next. The font is read from the player's disc and is never saved or shipped.

## Testing

`tools/testloop/online.py BUILD SERVER --watch lobby,1` adds a copy that watches from the room on and one that comes after
the first turn, and compares their boards with the players'. With `--stop` the last of them leaves after the turns. `FS_TEST_ONLINE=look:FILE` watches the room whose code is in the file.
