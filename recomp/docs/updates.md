# New versions

When a newer version of Suit Yourself is out, a line on the title screen says so, and the first line of the Suit Yourself
menu (the round button with the card in the main menu) leads to the page to download it from. Suit Yourself doesn't
download or install anything by itself. An update is a [new installer](installer.md); saves and settings stay.

The version under Suit Yourself > [Help and about](about.md), and "Check for updates" under Help in the menu bar, look right away. "Look once a day" there
turns the daily look off. In `Config.toml` that is `look = false` under `[updates]`. The daily look waits until the player
has accepted the [online agreement](privacy.md), which mentions it. Looking by hand works without it.

Online, everyone in a room needs the same version. Whoever has an older one than the host is offered the download page.
If the host's is the older one, the message says that.

## What is sent

One request to GitHub, for `api.github.com/repos/tcprescott/suit-yourself-game/releases/latest`, when the game starts, or the
agreement is accepted, and the last answer is more than 20 hours old. It says "SuitYourself" as the program, and has nothing about the player, the computer or this
version in it. GitHub sees the internet address that it comes from, as every site does.

Only a version number is taken from the answer, and the page's address is made from that. So a wrong answer could at worst
name a version that doesn't exist.

## For a release

- The tag has to be `v1.2.3` or `1.2.3`. Drafts and pre-releases are not announced.
- Players hear of it once the installer for their system has been added to the release, so nobody is sent to a page
  without it. The names of the files are in `installer/build.sh` and `libs/community/src/release.cpp`.
- `SUIT_YOURSELF_RELEASES` in `libs/community/include/community/release.h` has to be the repository with the releases, and
  public. Until then GitHub answers that there is nothing, and the game stays quiet. Empty, it asks nobody.

## How it is made

- `libs/community/src/release.cpp` reads the answer. Its tests are in `libs/community/tests`.
- `runtime/src/fs_update.cpp` asks, on a thread beside the game, and has the window of the menu bar. The last good answer
  is kept as `updates/newest.json` with the settings.
- `runtime/src/hle/fs_own_about.cpp` shows it in the game's menus, and `fs_own_updates.cpp` has the question for when something online needs
  a newer version.
- A build that isn't a release, whose name is a commit, never looks by itself. `FS_TEST_VERSION=0.1.8` makes it take itself
  for that version. `tools/testloop/updates.py` tries it all with a stand-in for GitHub.
