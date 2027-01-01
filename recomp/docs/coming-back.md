# Coming back into an online match

When a player's connection breaks during an online match, or the server crashes or starts again, the match waits, everybody gets
back into it by themselves, and it goes on from the same decision. Nothing is asked and nothing is lost or played twice.

## What players see

- "Your connection was lost. Trying to get back into the match..." or "Waiting for Ben to reconnect." The match stands still,
  the time limit too.
- "Ben is back.", and it goes on.
- **Stop waiting** in the Game menu (F10): the host goes on without whoever is away, and the computer plays for them.
  Somebody whose own connection is gone, or who waits for the host, can leave and play on alone.
- A seat waits for two minutes, for all players counted anew once the host is back after a restart of the server. Then the
  computer plays on for a guest. Without the host the room closes, and each player's match goes on against the computer, as before.
- Whoever watches gets back in by themselves too, for up to five minutes. If the host has to let watchers in, those who were
  already in needn't ask again.
- A room whose match hasn't begun survives a restart of the server as well, for whoever is back within 20 seconds. If only one
  player's connection breaks there, they join again with the code.

It works on our server and on [one of your own](own-server.md), except the one for Cloudflare. There, a lost connection ends the match for
that player as it did before; the others play on.

## How a room comes back

The server writes nothing down, so after a restart it knows of no room. The players' games do.

- Each game makes a secret key when it enters a room. A room is known by the hash (SHA-256) of its host's key. The host's game keeps
  the hashes of its guests' keys and their names; the guests know the hash of the room.
- The host comes back by showing its key, and brings what the room was: code, size, seats, features, the code for watching. The
  server checks that the key has the room's hash, and opens it again, locked.
- A guest comes back by showing their key, and only to the seat with its hash. Somebody who only knows the room's code can
  neither take over the room nor a seat, and has to wait like everybody until the room is unlocked.
- If somebody else got the code meanwhile, the room gets another one. Those who were in it find it all the same.
- Nobody watches again before the host's game has said who may.

While the server is replaced by a new version, the old one finishes its matches. If somebody loses their connection then, they
arrive at the new one, so after ten seconds the old one sends the others there too.

## How nothing gets lost

`netplay/delivery.h` numbers what each game says to all, and keeps it until the others say that they have it. After a break
each game says how far it got with each player, and gets the rest again; what comes twice is dropped. A server that crashes
can have passed a message on to one player and not to another, and this evens that out. The same messages, one every 15 seconds
at least, tell the others that a game is still there.

If a player is gone for good, all copies have to agree on what they still did. The host's copy counts: it says how many
messages there were, and passes on those that somebody lacks. A copy that got more than the host forgets them and plays the
turn again as the host has it.

`fs_online_return.cpp` decides when to try again, and `fs_online_room.cpp` does it.

## Limits

- The games themselves have to keep running. A game that was closed or crashed can't come back into the match.
- After a restart the server has forgotten whom the host banned. Then watchers have to ask the host from there on, but a banned
  player who knows the code can join again after the match.
- Someone who comes back ten times within three minutes stays out the next time.
- Phones: each game opens its phones' room again with the same code, and the phone page waits for it for a minute.

## Test it

`tools/testloop/online.py BUILD SERVER --crash 30` kills the server about every 30 seconds during a match, `--cut guest1,host`
breaks the connections of these, and `--lost guest1` never brings one back. The library's tests `return`, `restart` and
`delivery` do the same to small games of their own; `FUZZ_ROUNDS=3000 netplay_tests delivery` tries more random crashes.
