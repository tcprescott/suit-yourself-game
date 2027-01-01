# Build it yourself

You don't have to trust our download. These steps make the same installer from the source code, on a computer of your own or on
GitHub's. You then open it like the one from the [release page](https://github.com/tcprescott/suit-yourself-game/releases/latest): it asks for
your disc file and makes the game. No game files are needed for the steps here.

The version is 0.2.0 below. Put in the newest one, or the one that your friends use: online play needs the same version, and one that
you build from the same version's source counts as the same.

A build on your own computer needs about 8 GB of free space and an internet connection. It took us about 10 to 15 minutes with four processor cores.

| Your computer | Easiest way |
|---|---|
| Windows | [Ubuntu inside Windows](#windows), or [on GitHub](#on-github) without installing anything |
| Mac with an Apple chip | [In Terminal](#mac) |
| Linux | [In a terminal](#linux) on Ubuntu 24.04, or [on GitHub](#on-github) |

## Windows

The Windows installer is made on Linux, which Windows can run by itself.

1. Open PowerShell as administrator, run `wsl --install -d Ubuntu-24.04`, and restart if it asks for that. Choose a name and a password for Ubuntu.
2. Open Ubuntu from the Start menu, and run these one after another:

   ```sh
   sudo apt-get update
   sudo apt-get install -y git cmake python3 curl bzip2 xz-utils software-properties-common dotnet-sdk-10.0
   git clone --branch v0.2.0 https://github.com/tcprescott/suit-yourself-game
   cd suit-yourself-game
   installer/ci_tools.sh windows-x64
   installer/build.sh windows-x64 0.2.0 ~/build
   ```

3. Run `cd ~/build/out && explorer.exe .` to see the finished `SuitYourself-0.2.0-Setup.exe`. Copy it to your desktop and open it.

`ci_tools.sh` installs the other tools with Ubuntu's own `apt-get`. One of them is Wine, which runs one small tool of Microsoft's.

## Linux

On Ubuntu 24.04:

```sh
sudo apt-get update
sudo apt-get install -y git cmake python3 curl bzip2 xz-utils software-properties-common dotnet-sdk-10.0
git clone --branch v0.2.0 https://github.com/tcprescott/suit-yourself-game
cd suit-yourself-game
git checkout 0032555ace    # 0.2.0 with the repaired setup for Linux
installer/ci_tools.sh linux-x64
installer/build.sh linux-x64 0.2.0 ~/build
~/build/out/SuitYourself-0.2.0-x86_64.AppImage
```

`ci_tools.sh` installs developer packages with Ubuntu's own `apt-get`.

The finished file runs on systems as new as the one that you built it on, or newer. For another or an older Linux, build it on GitHub, where it is made
on Ubuntu 22.04. The steps above don't work there as they are, because Ubuntu 22.04's own .NET is too old.

## Mac

You need a Mac with an Apple chip, and [Homebrew](https://brew.sh). In Terminal:

```sh
xcode-select --install
brew install cmake ninja dotnet
git clone --branch v0.2.0 https://github.com/tcprescott/suit-yourself-game
cd suit-yourself-game
installer/build.sh macos-arm64 0.2.0 ~/build
open ~/build/out/SuitYourself-0.2.0.dmg
```

Wait until the window of the first line has finished before you go on. Without an Apple developer account your build isn't signed with a name. It opens on the
Mac that made it, but another Mac would refuse it at first.

## On GitHub

GitHub can build it for you, free of charge for a public copy of the repository. You need a GitHub account.

1. Open [the repository](https://github.com/tcprescott/suit-yourself-game) and choose *Fork*.
   Clear the box *Copy the `main` branch only*, so that you get the versions too.
2. In your copy, open *Actions* and allow workflows.
3. Choose *Installers* > *Run workflow*. Choose the tag `v0.2.0` instead of `main`, type `0.2.0` as the version, and leave *Mac* off.
   For Linux, make a branch from commit `0032555ace` in your copy and choose that instead: the setup of the tag's Linux file can't finish.
4. When it has finished, open that run and download `windows-x64` or `linux-x64` at the bottom of the page. The files are kept for 3 days.

## What you still have to trust

Most of it is compiled from source code. A few parts by other projects are downloaded as finished programs, because building them as well would take
hours: the compiler, Python, the program that reads the disc file, Microsoft's C++ runtime on Windows, and the graphics library Dawn. Your own build
downloads them from the pages of those projects. [`pins.json`](../../installer/pins.json) has the addresses and checksums (WiiCompiled has some of Dawn's),
and the build stops when one of these files is not the expected one.

Your file won't be the same to the last byte as ours, because we don't aim for that yet.

To change the game, or to build it without an installer, see [the developer's steps](../README.md#build).
[The installer's page](installer.md#how-it-is-made) explains how the parts fit together.
