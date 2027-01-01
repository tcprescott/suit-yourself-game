# Dolphin as the reference game

Runs the original Fortune Street (USA, ST7E01 rev 0) in stock Dolphin on Linux, driven by script.
No scripting build is needed. Dolphin commit eb282819b2cf, no-GUI frontend, unpatched.

## Set up (Ubuntu 24.04)
    apt install xvfb xdotool imagemagick libgl1-mesa-dri
    pip install numpy opencv-python-headless
Build Dolphin from source:

    cmake -S dolphin -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_TESTS=OFF
    ninja -C build dolphin-emu-nogui

Put a copy or link of Dolphin's `Data/Sys` beside the program. You need your own disc image, and `main.sel` from it for
tracing. Nothing from the game is in this folder, and screenshots, saves and dumps must stay out of the repository.
Always pass a separate user folder, never the one your own Dolphin uses.

## Use
    from fsdolphin import Dolphin
    d = Dolphin(exe, disc, user_folder, speed=0).start()   # speed 0 = as fast as it can
    d.press('2'); d.shot('a.png'); d.board(); d.stop()
- `ctl.py`: the same from a shell, for a game that is already running.
- `play_script`: exact input. Changes buttons at the start of a chosen game loop (needs gdb=True).
- `watch_match.py`: presses 2 through a match and logs changes in cash, stock, position, dice and seed.
- `trace_startup.py`: logs file opens, disc reads and callbacks with registers and callers.
- `compare.py ORIGINAL RECOMP [OUT]`: lines two screenshots up and measures the difference.

## Plugging in the recomp
1. Give it the same buttons at the same game loop. Count calls to Key::Manager::Update (0x8000CBA4) on both sides.
   The game runs one loop per two video frames.
2. Use wide=False in Dolphin while the recomp draws 4:3, or make the recomp report a 16:9 Wii.
3. Write g_board (0x8054CE18, 0x5740 bytes) and the four seed words (0x80814D68) out after each turn, and compare with d.board().
4. Compare at game events. Copy the seed from Dolphin before each roll: something keeps using the shared random numbers
   between rolls, so the two drift apart if their timing differs.

## Checked 2026-12-29
- Boot to main menu, a new profile, and the first turn of the standard-rules tutorial, by script.
- Memory matched the screen: 1800 cash, a roll of 1, and 1710 after buying the 90 shop.
- Two runs with the same script had identical game memory (MEM1 from 0x80004000 and the first 48 MB of MEM2) at all
  22 checkpoints, up to video frame 2684, before the title screen. Not tested during a match.
- Recomp strap, Square Enix, MarvelousAQL and hold-remote screens match Dolphin at 4:3 (average difference 0.2 to 2.6 of 255).
  The hold-remote background moves, which is probably most of its 2.6.

## Limits
- Software graphics: 3D scenes run at about 10-15 video frames a second here. Menus and logos run near full speed.
- Input sent with press() lands within a frame or so, not exactly. Use play_script when it must repeat.
- With a sideways remote, fsdolphin now rotates the D-pad for you.
- Nothing is played aloud. To record the TV sound to <user>/Dump/Audio, pass extra=['-C', 'Dolphin.DSP.DumpAudio=True', '-C', 'Dolphin.DSP.DumpAudioSilent=True']. The Wii Remote's speaker isn't included.
