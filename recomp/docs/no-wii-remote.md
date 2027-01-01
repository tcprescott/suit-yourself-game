# No Wii Remote

The game is made to be played without a Wii Remote. These are left out: the wrist strap picture at startup, every
"Hold the Wii Remote horizontally" or "vertically" screen, the choice between one remote each and a shared one,
adding remotes, the "Wii Remote grip" option, the warnings about a remote's battery and connection, and the
pictures of remotes. Messages about shaking the Wii Remote or handing it over talk about the controls instead, in
English, French and Spanish.

Results of games played "With friends" are not saved, as in the original, but the notice about it is not shown.

## How it is made

- `runtime/src/hle/fs_wii_remote.cpp`: which screens, options and pictures are left out, and which words change.
