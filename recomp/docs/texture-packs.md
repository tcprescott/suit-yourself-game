# Texture packs

View > Texture packs downloads and switches between packs of sharper graphics, at once and without a restart. One of the
two comes from GameBanana by a click. The community site's own pack is on Google Drive: its button opens the page, and
"Add the .zip files" takes what you downloaded there.

Sharper textures hardly show at the game's own resolution, so the resolution goes up while a pack is in use: to that of
the window, or to 2x when the graphics are built into the processor (except on a Mac). It goes back when you return to
the game's own textures. A resolution that you chose yourself always stays. If the game gets slow, choose a lower one
under View > Resolution.

## How it is made

- `runtime/src/fs_downloads.cpp`, `patches/community-downloads.patch`, `patches/downloads-input.patch`: downloads with curl, the windows for boards and
  texture packs, and the pack in use. `setup.sh` copies `libs/community` and miniz into the build.
  `tests/community_shot.sh` tries it without the game.
- `patches/50-aurora-picture-limits.patch`: a pack comes from a stranger, so pictures wider or higher than 8192, or than the
  graphics card allows, are left out, and a damaged one doesn't keep its memory. `tests/hostile_looks.sh` tests it. A pack
  with very many large pictures can still fill the graphics card's memory.
- `runtime/src/fs_pack_resolution.cpp`, `patches/53-pack-resolution.patch`, `patches/50-aurora-graphics-card.patch`: the
  resolution. `resolution` under `[textures]` in `Config.toml` says whether it went up for a pack (`raised`) or is the
  player's (`chosen`). `tests/unit/pack_resolution.cpp` tests when it changes.
