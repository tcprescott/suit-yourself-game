# Sharing a mod

## What to send

- A script mod is one `.luau` file. Send that file.
- A mod with files is a folder. Put it in a `.zip`. Whoever gets it unpacks it, so that `mods/NAME/mod.luau` or
  `mods/NAME/files` is there, and not `mods/NAME/NAME/files`.

The other player puts it in their `mods` folder; Tools > Mods has a button that says where that is. Suit Yourself has no
list of mods to download from yet.

## Before you send it

1. **Give it a plain name**, such as `quick_match.luau`. Letters, digits, `_` and `-` work everywhere.
2. **Say what it does in the first lines**, along with who made it and which version it is:

```lua
-- Quick match 1.1, by YOUR NAME
-- From turn 30, whoever reaches the bank wins.
-- You may change this and pass it on.  (Or name a license.)
local LAST_TURN = 30

game.on("can_win", function(player, enough)
	return enough or player.turns >= LAST_TURN
end)
```

3. **Put the numbers that others may want to change at the top**, as `LAST_TURN` above.
4. **Try it alone**, with your other mods turned off, for a whole match. Then look at Tools > Mods: a mod that failed says so
   there.
5. **Leave out the game's files.** Music, models and texts from the disc aren't yours to share, changed or not.

## Playing with friends

**At one screen**, or with phones: the mods of the computer that runs the game count.

**Online**: the host's script mods count for everybody. The others don't have to install anything, and get their own back
after the match. To make this work:

- Mods with files can't be sent. Both sides see their own files, so replaced music is fine and a replaced board is not.
- The events for texts, targets, Tour opponents and menus are asked when the game starts, so the host's don't reach the
  others.
- The rules must depend only on what the script is told. See [Remembering things](scripts.md#remembering-things).
- Changes to mods wait until the match is over.
- A match can have up to 32 script mods.

**A tournament preset** can carry script mods, so that everyone plays by the same rules. See
[Tournaments](../tournaments.md).

## Trying other people's mods

A script can't read your files, use the internet or run programs. The worst it can do is make a silly match. The files in a
mod are different: the game reads them as if they came from the disc, and a broken one can make it stop. Only use those
from people you trust.
