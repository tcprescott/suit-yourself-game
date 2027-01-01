# How much of the code is the original's

About 98% of the original game's own code is still in Suit Yourself. We have replaced 14 of its 13,819 functions ourselves; WiiCompiled
replaces another 332, mostly those that dealt with the Wii's own hardware and system, which a computer doesn't have.

<!-- code_share.py writes from here -->
| The original's code | Functions | Share of functions | Share of machine code |
| --- | --- | --- | --- |
| Unchanged | 13,153 | 95.2% | 92.4% |
| Edited: the HOME Menu or access to the Wii's hardware turned off | 35 | 0.3% | 0.4% |
| Extended: new code runs too, and calls the original | 285 | 2.1% | 5.7% |
| Replaced by Suit Yourself | 14 | 0.1% | 0.1% |
| Replaced by WiiCompiled, which stands in for the Wii | 332 | 2.4% | 1.5% |
| **All** | **13,819** | | **4.23 MB** |

| New code of Suit Yourself | Lines | Share of the new code |
| --- | --- | --- |
| The game itself | 51,412 | 68.4% |
| Tests, tools and example mods | 15,608 | 20.8% |
| The installer and the build | 2,517 | 3.3% |
| The online server | 2,495 | 3.3% |
| Changes to WiiCompiled and Aurora | 2,109 | 2.8% |
| The page for phones as controllers | 1,076 | 1.4% |
| **All** | **75,217** | |

| Code of others that takes the place of the Wii | Lines |
| --- | --- |
| WiiCompiled's runtime | 53,540 |
| Aurora, its graphics part | 70,034 |
<!-- to here -->

Counted on 2027-01-01, with all features of version 0.3.0 in.

## What the numbers mean

- **There is no single percentage for all of it.** The original is machine code on your disc, and its source code was never
  published. New code is source code. The two can't be added up, so each table is a whole of its own.
- **Unchanged** functions do what they did on the Wii. Your computer translates them from your disc, and no new code stands in front of them.
  The number covers everything in the original's program file, also parts that you may never see in a match. The HOME Menu is a
  separate file on the disc and isn't counted. Suit Yourself doesn't use it.
- **Extended** functions are still there, but new code runs before or after them, and may skip them in some cases. For example, the
  original's list of boards gets community boards added. That new code can be small or large, so this row says how much of the original we
  touch, not how much we changed. What you notice of it is in [the list of changes](changes.md).
- **Replaced** functions never run. Ours are mostly the screens about the Wii Remote. WiiCompiled's draw, play sound, read the disc and save.
- `tools/patch_dol.py` edits a few functions, to turn off the HOME Menu and direct access to the Wii's hardware. They are counted as
  unchanged, unless the first table has a row for them.
- **Lines** leave out blank lines and lines that are only a comment. Libraries that we use as they are, such as Luau and SDL, aren't
  counted, nor are art and texts.
- WiiCompiled was made for Mario Kart Wii, so part of its code does nothing in this game.

## How it is made

`tools/code_share.py` counts it. It needs a WiiCompiled folder that `setup.sh` has been through, because the list of the original's
functions is made from your own disc and isn't in this repository. Only totals come out.

```sh
recomp/tools/code_share.py wiicompiled --disc-dol DISC/sys/main.dol --write
```

The list that `setup.sh` makes only has the functions that the disc names, 13,036 of them, and the code of a nameless one counts for the
one before it. The tables above come from a fuller list of 13,819, given with `--map FILE`, which has an address and any word in each line.

`--write` puts the tables in this page. Before a release, run it on the version that goes out, and check the first paragraph, the date and
the sentence in [changes.md](changes.md) against them. `--disc-dol` adds the row for the functions that `patch_dol.py` edits. `--list` shows how each function was sorted.
