# Game speed

The menus and the match run at twice the original speed. Options > Game speed in the menu bar sets each of them to the
original speed, 2x or 3x, and so does `[speed]` in `Config.toml` (`menus` and `match`, from 1 to 3; 1 is the original).
Changes apply at once. In the main menu's options they are "Fast-forward: match" and "Fast-forward: menus" under Speed.

"Pace of play" beside them is the original's own game speed (Normal, Fast, A blur!), which makes messages and moves
shorter. The two work together.

The game draws 60 frames per second. The original drew 30, and "Frames per second" in the same window, or `fps = 30`
under `[speed]`, brings that back. It doesn't change how fast anything happens, but it leaves a slower computer more
time for each frame. Anything that is sped up is still drawn at 60. Arcade games stay at 30, because much in them
moves a fixed distance with each frame.

The menus hurry for a moment after each button, and then the scenery moves at its own speed again. Auctions and
arcade games keep the original speed because they are played against a clock, and so do the opening, music and
sounds. The rules don't change.

In a match with others over the network, every copy plays at the host's match speed, because a slower one would hold up
the rest. A copy that falls behind plays at 3x until it has caught up. `fs_speed.h` has the
calls for this, and `fs_online_match.cpp` makes them.

## How it is made

- `runtime/src/hle/fs_speed.cpp`: the speed of the menus and the match, and 60 frames per second.
