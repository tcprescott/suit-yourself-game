# mii

Reads, checks and writes Wii Miis: single Mii files (`.mii`, `.mae`, `.rcd`, `.rsd`) and the Mii database that a
Wii or Dolphin keeps in `shared2/menu/FaceLib/RFL_DB.dat`. C++17, no dependencies, and no game code or files.

    cmake -S libs/mii -B build && cmake --build build && ctest --test-dir build

- `mii::read()` takes any of those files and returns the Miis in it.
- `mii::problem()` says why a game would refuse a Mii. Use `mii::limits()` for the numbers an editor may offer.
- `mii::Database` adds, changes and removes Miis in a database, and keeps everything else in the file as it was.

`tests/compare_with_game.py` checks `problem()` and an empty `Database` against the game's own code, run in an
emulator on your own `main.dol`. Last result: 20,001 random Miis, no differences.
