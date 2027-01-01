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
game stopped before its first picture, a small window of the system asks instead, because the game may stop there again. If the game froze and
you had to close it by force, start it again and choose "The game on ..." under "Which game".

## What is in the file

- what you wrote, the version, the system, processor, memory, graphics card and driver
- the names of your mods and your texture pack
- your settings: numbers, switches, keys and buttons. Other texts, such as your name and folders, are left out
- the log of that run. Of a long log, the middle is left out
- after a crash, the game's notes about it: what kind of crash it was, which functions of the original game and of Suit Yourself it was in,
  by name and number, and the last numbers it worked with. Program files are named without their folders
- the last match of that run, if the [match log](match-log.md) is on, for reading and for playing it again. There is a switch for it

## What is taken out

Names of people (your own, those of your Miis, and of everyone who played with you online or by phone, or watched), room codes,
your user name and that of the computer, the folders of the game and those below your home folder, e-mail addresses, network addresses, and what looks like a password. Names
in a match become "Player 1" to "Player 4". What you wrote yourself stays as it is.

The game's memory, which it saves after a crash, is never in a report: that is Nintendo's and Square Enix's, not ours.
The notes about a crash do have the last few numbers the game worked with, and sometimes a short word from it.

No program can know every private word, for example in the name of a mod or a board. So read the file before you send it.

## For whoever gets a report

`tools/report.py REPORT match-logs` takes the match out of a report. It is then under Tools > Match log, and plays again with
the version and the mods it was played with.

## How it is made

- `runtime/src/fs_report.cpp`: collects the parts, and draws the window.
- `runtime/src/fs_report_send.cpp`: sends it with the system's curl. `kInbox` at its beginning is the address. For tests, `FS_REPORT_SERVER`
  names another one.
- `runtime/src/fs_report_text.cpp`: takes the private parts out. It knows nothing of the game, so
  `tests/report_text.cpp` tries it alone.
- Names and codes are only known while the game runs. So it writes them to `private-words.txt` beside the log of the
  run once a second, for a report after a crash. That file is never part of a report.
- `patches/50-problem-report.patch`: asks at the start, and names the report in the message about a crash.
- `runtime/src/fs_host_trace.cpp`: finds out where in our own code it stopped, on Mac and Linux. On Windows, WiiCompiled's own code does
  that. `patches/56-crash-trace.patch` uses it, and also catches the rarer crashes: failed checks, a division by zero, and a full stack.
- Nothing notices a game that froze.
- `tests/report_shot.sh` tries all of it with invented logs and a stand-in for the inbox, without the game, and saves pictures of the window.

A new line in the log must not have a key or password in it. If it has a name or a room code from a new place, add that place to `Gather` in
`fs_report.cpp`.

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

The notes are in the folder of that run in `Logs`. Their list of calls has `TestCrash` in it. On Windows
it has another name instead, because the names there are only those of functions that other files can call; look up the number after `module+` in a
build of the same commit. Start the game again without the variable, and it offers
the report.
