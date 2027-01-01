# Drawing lists from strangers' files

A drawing list is part of a model file, and a community board can bring its own models. WiiCompiled measures a list
before it hands it to Aurora, but the two could disagree on the size of a vertex, and then Aurora read vertices as its own
commands, which hold addresses of this computer's memory. A prepared file could reach memory outside the game that way.

`patches/50-guest-lists.patch` and `patches/50-aurora-guest-lists.patch` make sure that both use the same layout, and stop the
game at an impossible command.

A list also sets counts, such as how many texture coordinates to work out, and Aurora used them for loops over fixed
arrays. A prepared model could write past the end of those. `patches/50-aurora-model-limits.patch` stops each count at what
the console has, and ignores matrices that don't exist.

What a prepared model can still do is end the game or draw nonsense: Aurora stops at many things that it doesn't know.

## Test

`tests/guest_lists.sh` feeds random lists to the real code, on Linux. It needs a WiiCompiled folder that `apply_patches.sh`
patched, with `recomp/runtime` copied over its `runtime`, but no copy of the game. `tests/hostile_looks.sh` does the same
with the registers that a list sets, and with the pictures of a texture pack.
