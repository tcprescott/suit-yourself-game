# The installer

People get Suit Yourself as one file: an installer for Windows, a disk image for the Mac, or one program file for
Linux. It has everything in it, including the compiler. On the first start it asks for the player's own copy of Fortune
Street (an ISO, RVZ or WBFS file of the American disc, `ST7E01`), checks it, and makes the game from it on that computer.
It also offers the [online agreement](privacy.md), which can be refused and changed later in the game.
After that the same icon starts the game right away. The installer has nothing from the game in it.

An update is a new installer; the game [says when there is one](updates.md). The game is made again from the disc files that are there already; saves and settings stay.

## Where things are

| | Windows | Mac | Linux |
|---|---|---|---|
| The program | `%LOCALAPPDATA%\Programs\Suit Yourself` | `Suit Yourself.app` | the downloaded file |
| The player's folder | `%LOCALAPPDATA%\Suit Yourself` | `~/Library/Application Support/Suit Yourself` | `~/.local/share/suit-yourself` |

The player's folder has `game` (the finished game), `disc` (the disc's files, about 730 MB), `work` (compiled parts, which
make updates quicker), `UserData` (saves, settings, boards, mods) and `setup.log`, which says what happened last time.
Only `UserData` can't be made again.

If something goes wrong, send `setup.log`. It has names of files and folders in it, but nothing from the game.

## Making the installers

On GitHub: Actions > Installers > Run workflow. To release what was tried, run Actions > Release draft with the numbers of
those runs: it makes a draft with the files, which nobody else sees until you publish it. By hand:

    installer/build.sh windows-x64 0.3.0 WORKDIR     # on Linux
    installer/build.sh linux-x64 0.3.0 WORKDIR       # on Linux; use an old one, because it won't run on older ones
    installer/build.sh macos-arm64 0.3.0 WORKDIR     # on a Mac with Xcode's command line tools

[Build it yourself](building.md) has all the steps, from an empty computer. .NET must be 8.0.200 or newer; Ubuntu's own .NET 8 is older. The Mac job runs on a Mac of our own
that has GitHub's runner. **Remove that runner before this repository becomes public**, or strangers can run code there.

### Signing

Without signing, macOS and Windows warn people about the download, and the README says how to get past that. For the Mac
it takes these steps once, on the Mac that makes the disk image, by the owner of an Apple developer account:

1. Make a "Developer ID Application" certificate: in Xcode under Settings > Accounts > Manage Certificates, or, if that
   refuses, on [Apple's certificates page](https://developer.apple.com/account/resources/certificates/list) with a request file from
   Keychain Access (Certificate Assistant > Request a Certificate From a Certificate Authority). Open the downloaded file.
2. On [account.apple.com](https://account.apple.com), under Sign-In and Security, make an app-specific password.
3. In Terminal, run `xcrun notarytool store-credentials suit-yourself --apple-id YOUR_APPLE_ID --team-id YOUR_TEAM_ID`,
   and type that password when it asks. The team ID is under Membership on [developer.apple.com](https://developer.apple.com/account).
4. Let `codesign` use the certificate: run
   `cp /bin/echo /tmp/signtest && codesign --force --sign "Developer ID Application" /tmp/signtest`, and choose Always Allow.

From then on `package.py` signs the app and has Apple check it, which takes a few minutes. If Apple can't
be asked, a build on GitHub's runner stops and shows the reason; by hand, the file is made without Apple's check. Nothing of this
is stored on GitHub.

GitHub's runner can only sign when it was started in Terminal. As the background service that it installs, it has no access
to the keychain, and the build stops with `errSecInternalComponent`. So before a signed build, in the runner's folder:
`./svc.sh stop; ./run.sh`. The service comes back at the next login. Keep the screen unlocked until the build is done: while it's
locked, Apple's tool can't read the sign-in and says "No Keychain password item found".

## How it is made

- `installer/build_kit.py` makes the "kit". It configures the normal build with an empty stand-in for the translated
  game, compiles everything else, and saves the results with the way to compile and link the rest (`kit.json`).
- `installer/app` is the setup program, in Python with its standard library only. `disc.py` checks and copies the disc,
  `build.py` follows the same steps as `recomp/setup.sh` and then `kit.json`, `window.py` is the window.
  `progress.py` has the steps with their explanations, and works out the time left. It only says a time that was measured in the same run.
- `installer/package.py` puts the kit, the setup program and a Python together into one file for players.
- `installer/pins.json` has every download with its checksum.
- `installer/notices.py` puts the licenses of everything that others made in `kit/licenses`, with a `READ ME.txt` that says
  where the source code is. The build stops when a new part has no license there.
- The Linux version brings the C and C++ libraries to link with, from Ubuntu 22.04, so it runs on systems with glibc 2.35 or newer.
  Dawn's finished library is made on a newer system; `installer/linux/newer_names.c` bridges that. `build_kit.py` ends with the same link
  as on a player's computer, only without the game, and stops if anything is missing.
  It also brings OpenSSL 3 for the translator, because the newest systems only have OpenSSL 4. Try a new Linux file in empty containers of
  an older and a newer system before a release: `--no-start --disc FILE` goes through the whole setup.
- The Windows installer is made with [NSIS](https://nsis.sourceforge.io) in the version that its makers publish, not Ubuntu's: Microsoft
  Defender took the uninstaller made with Ubuntu's for a virus. Have Defender check `Uninstall.exe` too before a release, because it only
  exists once the game is installed.
- `installer/windows_parts.py` adds Microsoft's C++ runtime library, which a new Windows doesn't have, and stops the build
  when a program in the kit needs another file that isn't there.
- `installer/mac_parts.py`: Apple's developer files may not be passed on. The Mac's kit has the open-source headers and
  lists of the names in the system's libraries instead, so players don't need Xcode.

To try the setup program without a window: `--disc FILE --no-start`, or `--rebuild --no-start` for the disc from last
time. `SUIT_YOURSELF_DATA` moves the player's folder, `SUIT_YOURSELF_KIT` picks another kit, `SUIT_YOURSELF_JOBS` limits
how many files are compiled at once.
