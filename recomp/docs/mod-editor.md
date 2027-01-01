# Mod editor

Tools > Mod editor writes [mods](mods.md) while the game runs. Tools > Mods opens it too, with a mod of your choice.

- The mods are on the left. New makes one that is empty, or starts from an example.
- A moment after you stop typing, the editor [checks the mod](#what-it-checks) without a match. Mistakes and hints show
  below the text, and their lines turn red or blue. Click one to go to its line.
- Save (Ctrl+S) and the game uses the new version at once, also in the middle of a match. A version with a mistake is saved
  too, but the last good one keeps running.
- On the right is everything a mod can change. "Add to this mod" writes a handler that keeps the game's answer, ready to
  change.
- What a mod writes with `print(...)` appears at the bottom while the editor is open: at most 20 lines each time it is
  asked.
- You can use another text editor at the same time. The window follows the file, and asks when both have changes.

It edits scripts only. Files that a mod replaces go in its folder by hand.

## What it checks

**Mistakes, in red:** the mod would be refused or switched off. The editor reads the script, then runs it as the game would
and asks it everything the game asks, for twelve turns of a made-up match. So it finds wrong syntax, misspelled events, answers
of the wrong kind or out of range, values that are missing, and handlers that never end, and says which question it was.

**Hints, in blue:** the mod runs, but may not do what you mean. Save and play it if you think the hint is wrong.

- a misspelled name, field or type of square, or a function that mods don't have, such as `math.random`
- a handler that never answers, or takes its arguments in another order than the game gives them
- a player compared with a number, or a number used as a place in `game.players`
- counting in a variable outside the handlers, which can put an online match out of step
- changing memory in an event that doesn't allow it
- a mod so slow that the game would stutter

The check of a slow mod can take some seconds. Until it is over, the editor shows what it found so far.

It can't tell whether the rule is what you had in mind, and a real match can bring something that the made-up one didn't.
The same check without the game is [modcheck](../../tools/modcheck/README.md).

## How it is made

- `libs/modeditor`: the screen, tested without the game.
- `runtime/src/mod_editor.cpp`: its window, and what connects it to the game.
- `runtime/src/fs_mod_check.cpp`: the check, a few milliseconds in each frame, so that neither the editor nor the game waits
  for a slow script. `libs/scripting/src/lint.cpp` finds the hints.
- `runtime/include/fs_mod_events.h`: the list of everything the game asks mods, for the editor and for loading. A new event
  goes there as well as in [mods](mods.md).
- `patches/51-mod-editor.patch`: builds it. `setup.sh` gets the text box.
