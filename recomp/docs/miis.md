# Your own Miis

On its own the game only offers guests. The last tile of "My Miis" on the "Choose a Mii" screen, "Make a new Mii",
opens the Mii maker; the Mii you save there can be chosen right away. The maker works with the mouse, the arrow keys
and Enter, or a controller, whose shoulder buttons change the page.

Game > Miis in the menu bar has the rest:

- "Make a new Mii" opens the Mii maker, and "Change" beside a Mii opens it there. The game is paused meanwhile.
- "Add the Miis from Dolphin" appears when Dolphin keeps its files in the usual place and has Miis.
- "Add from a file..." takes a Wii's or Dolphin's `shared2/menu/FaceLib/RFL_DB.dat`, or `.mii`, `.mae`, `.rcd`
  and `.rsd` files. Dropping files on the game does the same.

"Choose a Mii" shows them at once, up to 100. A Mii that is already there is not added twice. The
files you import from are never changed; the game keeps its own `RFL_DB.dat` in `nand_root`.

Online, a host who plays as a Mii sees it only on their own screen. The other players and whoever watches see one of the
game's characters that nobody else has, because Miis aren't sent.

## How it is made

- `runtime/src/hle/fs_miis.cpp`, `patches/miis.patch`: the "Miis" menu. The game reads its Mii database once, when
  it starts, so later changes are also copied into its memory. `setup.sh` copies `libs/mii` into the build.
- `runtime/src/hle/fs_choose_mii.cpp`: the "Make a new Mii" tile. It is one more line in the screen's own list, with
  a picture that the program draws, and it opens the Mii maker instead of being chosen. The original game opens the screen
  with the "My Miis" tab selected, where Enter does nothing; here it starts on the first Mii, or on the tile.
- `runtime/src/hle/fs_mii_maker.cpp`, `fs_mii_face.cpp`, `patches/aurora-imgui-textures.patch`: the Mii maker
  (`libs/miimaker`) and its pictures. The game itself draws each head in a corner of its frame buffer, before its
  own picture; Aurora hands the pixels back, and they go into a texture that Dear ImGui can show. The game is
  paused while the maker is open, and only draws the heads.
