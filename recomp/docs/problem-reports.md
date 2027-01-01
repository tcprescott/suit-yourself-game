# Reporting a problem

When something goes wrong, choose Report a problem: in the main menu under Suit Yourself, during a match under Other >
Suit Yourself, or in the menu bar under Help. It collects what helps to find the cause, and shows all of it. Describe
what happened, then:

- "Send" sends it to the project's private [inbox](../../server/inbox/README.md). You need no account. What you wrote, the version, your system and
  your graphics card may then be posted publicly on GitHub, once somebody has read and approved it. The rest stays private
  and is deleted after 30 days, or at most 90 if it is still needed. Copies in the backups of our server can last up to 4 weeks longer. The number you get is for asking about the report, or having it deleted.
- "Only save the file" is for sending it some other way.

We fix the bugs of Suit Yourself, not [those of the original game](changes.md#bugs-of-the-original). So report what is different
from the original, and anything that crashes or freezes.

Nothing leaves your computer before you press "Send". Saved files stay in the `reports` folder beside `Config.toml` until you delete them.

Reports aren't meant for children under 13.

After a crash, the next start opens the same window with a report on the crash. It asks once for each crash. When the
game stopped before its first picture, a small window of the system asks instead, because the game may stop there again.

It does the same when the game froze for at least ten seconds and you had to close it. If you closed it sooner, or it froze before its first frame,
choose "The game on ..." under "Which game" yourself. While the game waits for the graphics card, it has to be 30 seconds, or up to 3 minutes if the computer works hard meanwhile.

## What is in the file

- what you wrote, the version, the system, processor, memory, graphics card and driver
- the names of your mods and your texture pack
- your settings: numbers, switches, keys and buttons. Other texts, such as your name and folders, are left out
- the log of that run. Of a long log, the middle is left out
- after a crash or a freeze, the game's notes about it: what kind it was, which functions of the original game and of Suit Yourself it was in,
  by name and number, and the last numbers it worked with. Program files are named without their folders
- the last match of that run, if the [match log](match-log.md) is on, for reading and for playing it again. There is a switch for it

## What is taken out

Names of people (your own, those of your Miis, and of everyone who played with you online or by phone, or watched), room codes,
your user name and that of the computer, the folders of the game and those below your home folder, e-mail addresses, network addresses, and what looks like a password. Names
in a match become "Player 1" to "Player 4". What you wrote yourself stays as it is.

The game's memory, which it saves after a crash, is never in a report: that is Nintendo's and Square Enix's, not ours.
These notes do have the last few numbers the game worked with, and sometimes a short word from it.

No program can know every private word, for example in the name of a mod or a board. So read the file before you send it.

## For whoever gets a report

`tools/report.py REPORT match-logs` takes the match out of a report. It is then under Tools > Match log, and plays again with
the version and the mods it was played with.

## How it is made

- `runtime/src/fs_report.cpp`: collects the parts, and draws the window.
- `runtime/src/fs_report_send.cpp`: sends it with the system's curl. `kInbox` at its beginning is the address. For tests, `FS_REPORT_SERVER`
  names another one.
- `runtime/src/fs_report_text.cpp`: takes the private parts out. It knows nothing of the game, so
  `tests/unit/report_text.cpp` tries it alone.
- Names and codes are only known while the game runs. So it writes them to `private-words.txt` beside the log of the
  run once a second, for a report after a crash. That file is never part of a report.
- `patches/50-problem-report.patch`: asks at the start, and names the report in the message about a crash.
- `runtime/src/fs_host_trace.cpp`: finds out where in our own code it stopped, and its name. On Windows, WiiCompiled's own code follows the calls
  after a crash. `patches/56-crash-trace.patch` uses it, and also catches the rarer crashes: failed checks, a division by zero, and a full stack.
- Names on Windows come from a table that the linker puts into `WiiCompiled.exe` (`patches/57-freeze.patch`, about 6 MB, not loaded while the game runs).
  `WiiCompiled.pdb` only has the functions that other files can call, so looking there names the wrong one for all others. Without a sure name there is only the number.
  `tests/windows_names.sh` tries it in Wine.
- `runtime/src/fs_freeze.cpp`: notices a freeze, see below.
- `tests/report_shot.sh` tries all of it with invented logs and a stand-in for the inbox, without the game, and saves pictures of the window.

A new line in the log must not have a key or password in it. If it has a name or a room code from a new place, add that place to `Gather` in
`fs_report.cpp`.

## When the game freezes

A thread looks once a second for a sign of life: a frame of the game, a file that it read, or a prepared shader. After ten looks without one, it asks
the system which calls the main thread is in, and writes them to `crash_freeze.txt` in the folder of the run. If the game goes on after all, it
deletes that file again. So only a game that somebody closed while it stood still leaves one, and the log has a line for both.

- Counting looks instead of time leaves out a sleeping computer: nobody looks while it sleeps. It also starts again after a gap.
- While the game waits for its picture, it takes 30 looks, and every step of drawing counts. Looks in which the program used over a quarter of a processor core don't count, up to 150 of them: with new shaders, the graphics driver can take a slow computer over 30 seconds for one picture, and shows nothing of it. So an endless loop in the drawing thread is noticed after 3 minutes.
- After a crash the watch ends, because the window about it waits for the player.
- "Pause", the Mii maker and the like count as frames. A call that made the whole program wait, such as a window of the system, doesn't count once it's over.
- A hidden or minimized window doesn't count, nor one without the keyboard on Wayland, where the system can hold it back until it's seen.
- Not noticed: a freeze before the first frame, and a game that keeps drawing but waits for something that never comes.
- What counts is in `runtime/include/fs_freeze_watch.h`, and `tests/unit/freeze_watch.cpp` tries that alone.

## Crashing on purpose

To see whether a crash is noticed, start the game from a terminal with `FS_TEST_CRASH` set to one of these. It crashes about five seconds after
the game began, or with `-at-start` behind the word, before it. Nothing in the game sets this, and in an online room it does nothing.

| Word | What happens | Notes |
|---|---|---|
| `memory` | writes where there is no memory | `crash_sigsegv.txt` or `crash_sigbus.txt`; on Windows `crash_seh.txt` |
| `call` | calls a function that isn't there | the same |
| `abort` | the program gives up by itself | `crash_sigabrt.txt` |
| `trap` | a failed check of the compiler | `crash_sigill.txt` or `crash_sigtrap.txt`; on Windows `crash_seh.txt` |
| `stack` | a function calls itself without end | as `memory` |
| `exception` | an error that nothing handles | `crash_terminate.txt`, or `crash_exception.txt` when the game's start catches it |
| `freeze` | nothing answers any more | `crash_freeze.txt` after ten seconds; close it by force |
| `freeze-game` | the game stands still, but the system thinks that the window still answers | the same |
| `freeze-short` | the same as `freeze`, but it goes on after 15 seconds | `crash_freeze.txt` for about five seconds, then none |

The notes are in the folder of that run in `Logs`. Their list of calls has `TestCrash` in it, or `ForTest` after a freeze. Start the game again
without the variable, and it offers the report.
