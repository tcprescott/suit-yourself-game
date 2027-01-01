# Suit Yourself

A version of Fortune Street, the Wii board game, that runs as a normal program on Windows, Linux and Apple Silicon
Macs, with room for mods. It is early work: expect bugs.

You need your own copy of the game, the USA version (`ST7E01`, revision 0). Nothing from the game is in this
repository. Your computer makes the playable program from your disc.

**Suit Yourself is an unofficial fan project. It is not affiliated with, endorsed by or supported by Nintendo or Square Enix.**

## What it adds

- [Keyboard, mouse and controller](recomp/docs/controls.md) instead of a Wii Remote
- [Faster menus and matches, at 60 frames per second](recomp/docs/game-speed.md)
- [Community boards](recomp/docs/custom-boards.md), downloaded inside the game, and a [board editor](recomp/docs/board-editor.md)
- [Mods](recomp/docs/mods.md): small scripts that change rules, computer players, cards and text. [Eight come with the game](recomp/docs/built-in-mods.md),
  all off at first, and the [modding guide](recomp/docs/modding/README.md) shows how to make one, also with an AI assistant
- [Playing with friends](recomp/docs/party-mode.md) at one screen, each with a phone, a controller or the keyboard:
  "With friends" in the main menu (new, and so far only tested with simulated phones)
- [Playing online](recomp/docs/online-play.md), "Play Online" in the main menu (new, and not tried much yet): in a private
  room with a code, or in a [public one](recomp/docs/room-list.md) that anybody can find in the game. Players can say
  [ready-made phrases](recomp/docs/quick-chat.md), and others can [watch](recomp/docs/watching.md). Turns can have a time limit, and after
  a broken connection the match [waits and goes on](recomp/docs/coming-back.md)
- [Texture packs](recomp/docs/texture-packs.md), [your own Miis](recomp/docs/miis.md) and
  [saved matches with friends](recomp/docs/saved-matches.md)

Most of it is in [the game's own menus](recomp/docs/own-menus.md): the round button with the Suit Yourself card in the main
menu leads to boards, mods, replays and Miis, and the wrench to the settings. The rest is in the menu bar (F10).

Every feature has a page in [`recomp/docs`](recomp/docs).

[What is different from the original game](recomp/docs/changes.md) lists every change, what it does to the rules, and how to get
the original's way back.
[How much of the code is the original's](recomp/docs/code-share.md) has the numbers: about 98% of it is still there.

## Fair play online

Online matches are built so that cheating is hard, even for someone who changes their own copy of the game.

**Rolls and venture cards** come from random numbers that all players make together, so that nobody has to be trusted with them:

1. **Before the match**, each copy makes up a random secret and hashes it 16,384 times with SHA-256. It sends the others only the
   last hash. That fixes the whole chain, and gives none of it away.
2. **At each draw**, every copy shows the hash before the one it showed last. The others hash it once and check that it gives the
   one they already have, so a swapped value is caught.
3. **The result** is a hash of everyone's parts and the number of the draw. As long as one player is honest, nobody can choose it
   or know it in advance.

- **Rolls:** the player says that they are throwing before anyone shows a part. The result then sets the game's own dice, and every
  copy works out the same roll by itself.
- **Venture cards: nobody can peek at the cards and choose the one they want.** Once a player stops on a venture card square,
  their card is already decided, whichever place on the grid they pick. There are no other cards under the grid to look at. A
  changed copy could see that one card a little early, while the grid is open, but it can't change it. Matches that aren't online
  still use the original's grid, where all the cards are shuffled at the start.
- **Arcade games** get their layouts from the same kind of draw. Where a player chooses blindly, what is hidden is only decided after the
  last choice, so that nobody can look it up in the computer's memory ([how, and the one exception](recomp/docs/arcade-games.md#online-what-is-hidden-is-drawn-after-the-choice)).

**The rest of the match** is checked too:

- Impossible moves are refused, such as walking where the board doesn't let you.
- All copies compare the match before every turn. If one differs, the turn is played again from the host's copy, and everyone
  sees a message.
- A guest who sends an impossible move or a wrong part, or no part for two minutes, is removed, and the computer plays on for
  them. If the host sends one of the first two, the others leave the host's room.

**What it doesn't stop:**

- The last player to show their part can see the result first, and quit. The draw is then made without them, but they lose their
  seat.
- The host is trusted to repair a match when copies disagree. A changed copy could abuse that, possibly even to bring back an
  earlier roll. So play with a host you trust.
- Players can team up.

Matches that aren't online use the game's own random numbers. [The page about online play](recomp/docs/online-play.md#how-it-is-made)
has more, and all of it is in the source code, starting with [`fair.h`](libs/netplay/include/netplay/fair.h).

## Compared with Custom Street World Tour

[Custom Street World Tour](https://github.com/FortuneStreetModding/CustomStreetWorldTour) is the community's big map pack for
the original game, with more than 100 new boards. It is excellent, and Suit Yourself wouldn't be what it is without it. The two
take different routes: World Tour changes the game that a Wii or an emulator runs, and Suit Yourself turns the game into a program
for your computer. That gives you some things, and it costs you others.

What you get:

- No console or emulator to set up, and controls made for a keyboard, mouse or game controller
- 60 frames per second, and a choice of speed up to three times the original (World Tour runs at 1.5 times)
- New boards while the game is installed: download one or draw your own, and play it without making a new disc file
- Mods as small scripts that anyone can write, with no need to patch the game
- Things that need a computer around the game, such as phones as controllers, replays and tournament files

What you pay:

- **It is brand new.** World Tour has been played for years. This is days old, was made in a hurry, and will have more bugs.
- **It doesn't run on a Wii.** World Tour does, on a modded one, and in an emulator on anything that runs one.
- **Only the American disc works.** World Tour also takes Boom Street and Itadaki Street Wii.
- **You can't play online with World Tour players.** World Tour supports Wiimmfi, and our rooms only connect copies of Suit Yourself.
- **It isn't all of World Tour.** We rebuilt what boards need, and [seven more of its changes](recomp/docs/built-in-mods.md) as mods
  that are off at first, but not everything. A few community boards don't fully work here yet:
  [what doesn't work yet](recomp/docs/custom-boards.md#what-doesnt-work-yet) has the list.
- **Your computer has to build the game first.** That takes a while and about 3 GB of free space. World Tour has its own setup,
  with [CSMM](https://github.com/FortuneStreetModding/csmm-qt).

If you want something proven, or want to play on a real Wii, choose World Tour. You can use both: each works from a copy of the
original disc.

## Try it

You need:

- About 3 GB of free space.
- **On Windows:** graphics with DirectX 12 or Vulkan 1.1, and an up-to-date driver. That should be a GeForce GTX 650, a Radeon HD 7700,
  the graphics in a 5th generation Intel Core processor, or anything newer.
- **On Linux:** graphics with Vulkan 1.1.

The oldest graphics in that list are from 2012 to 2015. We haven't tried the game on any that old, so it may be slow there.

1. Download the file for your computer from the [newest release](../../releases/latest), and install it.
   - **Windows 10 or 11:** open `SuitYourself-…-Setup.exe`. If Windows says that it protected your PC, choose
     *More info*, then *Run anyway*.
   - **Mac with an Apple chip, macOS 12 or newer:** open the `.dmg` and drag Suit Yourself to Applications. The first
     time, macOS asks whether to open an app from the internet: choose *Open*. So far, only version 0.2.0 has been
     tried on a Mac, with macOS 27.
   - **Linux:** make the `.AppImage` file executable and open it.
2. Choose your disc file: an ISO, RVZ or WBFS of the USA version ([how to get one](#questions-and-answers)). It is checked first.
3. Wait while your computer makes the game. That took 2 to 5 minutes on the computers we tried.

After that, the same icon starts the game. [More about the installer](recomp/docs/installer.md), such as where your saves
are. If you would rather not trust our download, you can [build it yourself](recomp/docs/building.md).

## Questions and answers

**How do I get a copy of Fortune Street?**
Make it yourself from a game disc that you own. We don't provide the game, and can't help you find a download of it. You need:

- the American disc of Fortune Street. Second-hand shops and sites sell it, as the game is from 2011
- a Wii with the [Homebrew Channel](https://wii.hacks.guide), and an SD card or USB drive with about 5 GB free
- CleanRip, a free program for the Wii that copies the disc to that card or drive.
  [This guide](https://wii.hacks.guide/dump-games) goes through it step by step. The copying itself takes 15 to 25 minutes

CleanRip may split the copy into parts, such as `ST7E01.part0.iso`. Put them together on your computer before you choose the file:

- Windows, in Command Prompt: `copy /b ST7E01.part?.iso ST7E01.iso`
- Mac or Linux: `cat ST7E01.part*.iso > ST7E01.iso`

Some older DVD drives in a PC can also read the disc: see [Dolphin's guide](https://dolphin-emu.org/docs/guides/ripping-games/).

**Does the European or Japanese version work?**
No. Boom Street and Itadaki Street Wii have different program code, and only the American version is supported.

**Can I use my Custom Street World Tour disc file?**
No, start from the original disc. Many of World Tour's boards can be downloaded inside the game instead.

**Do I still need the disc after setup?**
No. The game's files are copied to your computer during setup, so the disc can go back on the shelf. Keep it, and your disc file.

**Is this an emulator?**
No. The game's code is translated into a program for your computer. There is no Wii running underneath, and you don't need
Dolphin.

**Do I need a Wii Remote?**
No. A keyboard and mouse or a game controller is enough, and friends in the room can [play from their phones](recomp/docs/party-mode.md).

**Do I have to unlock the boards and characters again?**
No, [they are all open from the start](recomp/docs/unlocks.md). You can turn that off.

**Can I share my finished game with a friend?**
No, because it is made from your disc. Your friend can install Suit Yourself and use a disc of their own.

**What happens to my data?**
Playing alone sends us nothing, unless you choose to send a problem report. Online play asks you to accept a short
agreement first. After that, the game also asks GitHub once a day [whether there is a newer version](recomp/docs/updates.md), which you can
turn off. Online play goes through our server, which keeps no names or network addresses after a room closes. If you make a
room public, everybody with the game can see its title, its description and the players' names. The
[privacy policy](https://online.suit-yourself.synack.live/privacy) says more, also about problem reports.

**My antivirus program warns about it, or setup stops halfway. Is it safe?**
We haven't seen this happen, but it's possible. Setup compiles a new program on your computer, which only you have, and some antivirus
programs are suspicious of that. If yours steps in, it may say which file it stopped. You can allow that file and choose *Try again*, and
please [tell us](../../issues) which antivirus program it was. Only do that if you got Suit Yourself from [our release page](../../releases/latest).
If you have doubts, all the source code is here, and you can [build it yourself](recomp/docs/building.md).

**Something went wrong. What should I send?**
In the game, choose [Help > Report a problem](recomp/docs/problem-reports.md). It shows you what it sends before you send
it. After a crash or a freeze, the next start offers that by itself. If setup failed or the game doesn't start, [report it here](../../issues) with the file `setup.log`. [The installer's page](recomp/docs/installer.md#where-things-are) says where it is.

**Can I play online with someone on another kind of computer?**
Yes. A Windows PC and a Mac have played together. Linux with one of them hasn't been tried yet. Everyone needs the same
version of Suit Yourself.

## What you can edit

The code comes in two kinds. What is in this repository was written for this project, and is meant to be read and
changed. The original game's own code is not here, and is not in a form that people can work on.

| What | Written in | Can you edit it? |
| --- | --- | --- |
| Mods, such as the [examples](libs/scripting/examples) | Luau | Yes, and it is the easiest place to start. The [mod editor](recomp/docs/mod-editor.md) shows a change within a second, in the running game |
| Features inside the game: [`recomp/runtime`](recomp/runtime) | C++ | Yes. Build the game again afterwards |
| Board files, the editors, Miis, downloads, scripting and online play: [`libs`](libs) | C++ | Yes. Each library builds and runs its tests without the game |
| The online server: [`libs/netplay`](libs/netplay) and [`server`](server). The page for phones: [`relay/public`](relay/public) | C++, HTML, JavaScript | Yes |
| Our changes to [WiiCompiled](https://github.com/patchzyy/Wiicompiled), the project that translates and runs the game: [`recomp/patches`](recomp/patches) | Patches | Yes, as changes to WiiCompiled's own source |
| The [installer](recomp/docs/installer.md): [`installer`](installer) | Python, C, scripts | Yes |
| The original game's code: `generated/` in your WiiCompiled folder. The installer deletes it when the game is ready | C++ made by a machine | No. It is made from your disc, and translating again overwrites it |

The translated code does what the game's processor instructions did, one after another. It has none of the original
source's variables, types or comments, so it is very hard to follow. This project is not a decompilation: nobody
has rewritten the game as readable source.

You can still change how the original game behaves, in two ways:

1. **Write a mod.** The game asks mods at certain moments, such as a dice roll, a salary or a shop's price, and a
   mod can give another answer. [The mods page](recomp/docs/mods.md) lists them all.
2. **Replace or wrap one of the game's functions in C++.** Ours then runs instead of the translated one, and can still
   call it. [`fs_mod_rules.cpp`](recomp/runtime/src/hle/fs_mod_rules.cpp) has short examples. The names of most
   functions are on the disc, which helps to find the right one.

Never commit or share the translated code, or a finished build of the game: both are made from the disc.
[Adding a feature](recomp/README.md#adding-a-feature) explains how changes are organised.

Found a security problem? Write to [suit-yourself@synack.live](mailto:suit-yourself@synack.live?subject=Security), not in a public
issue. [The security policy](SECURITY.md) says what helps.

Want to send in a change? Read [Contributing](CONTRIBUTING.md) first. AI is fine, but you must be able to explain what your
change does.

## Made with AI

**Question:** Was this vibe coded?

**Answer:** Yes, it was.

**Question:** I don't like AI, and I don't like this project's use of AI.

**Answer:** Totally fair. You're welcome to skip this one, and no hard feelings.

I'm a busy man, and I wouldn't have made this if I couldn't use AI. Almost all of the code and documentation in this
repository was written by Claude, an AI model made by Anthropic, under my direction.

All of our own art is made with AI too, such as the app icon, the icons on the small board map, the pictures on event squares and the
board editor's symbols. I haven't drawn any of it myself, and a real artist would probably have made better ones.

I also made this very quickly. I started on December 29, 2026, and it went public 3 days later, on January 1, 2027.
Most of what you see here was built in the first two days.
Yes, some of the menus and windows look like AI slop. That will be refined over time.

It is tested by scripts and by playing, but most of it has not been reviewed line by line by a person. Expect mistakes, and
please report the ones you find. WiiCompiled and the other libraries that this project builds on are the work of their own
authors: see [Credits](#credits).

## What is in here

- [`recomp`](recomp/README.md): runs your own copy of the game as a native program
- [`libs/scripting`](libs/scripting/README.md): runs mods written in Luau
- [`libs/modeditor`](libs/modeditor/README.md): the mod editor's screen
- [`libs/boardfile`](libs/boardfile/README.md): reads, checks, edits and writes board files
- [`libs/mii`](libs/mii/README.md): reads, checks and writes Miis
- [`libs/miimaker`](libs/miimaker/README.md): the Mii maker
- [`libs/boardeditor`](libs/boardeditor/README.md): the board editor's screen
- [`libs/community`](libs/community/README.md): downloads community boards and texture packs
- [`libs/matchsetup`](libs/matchsetup/README.md): the settings of a match in one file, for tournaments
- [`libs/party`](libs/party): what phones and the game say to each other in party mode
- [`libs/netplay`](libs/netplay/README.md): connects friends through a room code
- [`server`](server/README.md): runs the server between them, ours or [your own](recomp/docs/own-server.md)
- [`relay`](relay/README.md): the page for phones, and another version of the server for Cloudflare
- [`installer`](installer): makes the files that players download
- [`tools`](tools): tests that play the game by themselves, and a check for mods

## Credits

### Custom Street World Tour and the Fortune Street modding community

[Custom Street World Tour](https://github.com/FortuneStreetModding/CustomStreetWorldTour) showed how much more a board can
do, and many of its mods are part of Suit Yourself, above all those that give boards new abilities: event squares, more than
four layouts, districts of one or two shops, other prices and dice rules, own shop and district names, and own music and
backgrounds. Seven of the [built-in mods](recomp/docs/built-in-mods.md) are changes of World Tour too. We rebuilt all of them for
this version of the game. Thank you to everyone who made World Tour, its mods and its boards.

- [Custom Street Map Manager](https://github.com/FortuneStreetModding/csmm-qt) (CSMM, GPL-3.0) puts those mods into the
  original game. Its source showed us how they work, and the rules and number tables for custom boards come from it.
- [Fortune Avenue](https://github.com/FortuneStreetModding/fortune-avenue-qt) (GPL-3.0) is the community's board editor. Our
  automatic paths, list of shops and usual shop prices come from it.
- [FortuneStreetFixes](https://github.com/BoIitos/FortuneStreetFixes) documented the limits of large boards.

### Boards, music and texture packs

None of these are in this repository or in the installer. The game downloads them from their own sites when you ask for them,
and they belong to their makers.

- Boards: [Fortune Street Modding](https://fortunestreetmodding.github.io), by the authors named there
  ([source](https://github.com/FortuneStreetModding/fortunestreetmodding.github.io))
- Music and backgrounds of those boards: [nikkums.io](https://nikkums.io/cswt/)
- [Faithful UHD Fortune Street](https://gamebanana.com/mods/691121) by ItsPancho8 (CC BY-NC-ND 4.0)
- [Fortune Street HQ Texture Pack](https://drive.google.com/drive/folders/1MLcVs5P1bBjDxC5Q83Z0Y4tpixnzWMjP) by Fixed Fun and
  the Custom Street community

### Projects and libraries

- [WiiCompiled](https://github.com/patchzyy/Wiicompiled) (GPL-3.0) translates and runs the game. Nothing here would work
  without it. It builds on [Aurora](https://github.com/encounter/aurora) and [Dawn](https://dawn.googlesource.com/dawn) for
  graphics, and names [more projects](https://github.com/patchzyy/Wiicompiled#readme) in its own credits.
- [Dolphin](https://github.com/dolphin-emu/dolphin): the replacement fonts, and the original game to compare with in our tests
- [Luau](https://luau.org) runs the mods
- [NanoSVG](https://github.com/memononen/nanosvg) draws the icons of the board map
- [Dear ImGui](https://github.com/ocornut/imgui) and [ImGuiColorTextEdit](https://github.com/goossens/ImGuiColorTextEdit)
  draw the tool windows and the mod editor's text box
- [yaml-cpp](https://github.com/jbeder/yaml-cpp), [miniz](https://github.com/richgel999/miniz) and
  [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) read board settings, unpack downloads and secure connections
- [Inter](https://github.com/rsms/inter), [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) and
  [Nunito Sans](https://github.com/Fonthausen/NunitoSans) are the fonts (SIL Open Font License)
- In the installer: [nod](https://github.com/encounter/nod) reads the disc file,
  [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) is the compiler,
  [python-build-standalone](https://github.com/astral-sh/python-build-standalone) runs the setup, and
  [the AppImage runtime](https://github.com/AppImage/type2-runtime) starts the Linux version

Fortune Street itself is by Nintendo and Square Enix.

## License

This repository contains no Nintendo code, art or music, and none may be added. Fortune Street and the names in it are
trademarks of their owners.

Suit Yourself's own code and art are licensed under the [GNU GPL version 3](LICENSE). Parts made by others keep their own
licenses, which the [credits](#credits) and the installer's `licenses` folder name.

**The license doesn't cover Fortune Street itself.** The original game remains under its owners' copyright, also the parts of it
that are in the game your computer makes from your disc. So don't pass that finished game on.
