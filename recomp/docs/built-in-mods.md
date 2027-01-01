# Built-in mods

Eight [mods](mods.md) come with Suit Yourself. Seven rebuild changes that the community's Custom Street World Tour makes to the
game, and [Chaos vote](chaos-vote.md) is our own. **All of them are off until you turn them on**, one by one, in Suit Yourself > Mods in the main menu or Tools > Mods in the
menu bar.

| Mod | Original | With the mod |
| --- | --- | --- |
| Memory Block, same size | up to three Bowsers, and the sizes of the blocks are a hint | one Bowser, and all six blocks are small |
| Tax office takes 5% | visitors pay 10% of their net worth | they pay 5%. The owner still gets 5% back |
| Homes cost 60 per level | a visitor's gift costs 30 for each level of the owner | 60 for each level |
| Cheaper three-star shops | cost 1000, and start with a price of 200 | cost 500, and start with a price of 100. Those that stand already stay as they are |
| Computers notice all stock | a computer player only sells stock to lower the net worth of a rival who holds 99 or more in the district | it does so however much the rival holds |
| Gentler dice throw | the die is thrown to a side and spins fast | it flies straight and turns slowly. The rolls are the same |
| Chaos vote | each player decides for themselves | people with phones get into [random teams that vote](chaos-vote.md) on every move |
| World Tour colors | | six of the 16 colors of players look different, and characters get other ones |

- They count at once, also in the middle of a match. Prices on the board change when the game works them out next.
- In an online match everybody plays with the host's, as with any other mod, and the room says that mods are on. A
  [tournament file](tournaments.md) can hold them.
- The colors only change what the game draws with them. Pictures from the disc that show a color keep the original's.
- World Tour also has a smaller bonus in districts of three shops. It is no mod here, because no board of the original's 18 has such
  a district, and [community boards](custom-boards.md#districts-of-three-shops) always use it. The example
  `libs/scripting/examples/small_districts.luau` does the same for any board.

World Tour has more: portraits, title pictures and other changed files of the game, which we can't pass on. You can add
files like that yourself, in the [`files` folder](mods.md#replacing-files) of a mod.

## How it is made

- `libs/scripting/builtin`: one script for each. CMake puts them into the program. Nothing else is needed for a new one but its
  name, its group, one line about it, and what the original does and what the mod changes, in three languages, in
  `runtime/src/hle/fs_builtin_mods.cpp`. Keep mods of a group together there: the lists follow that order.
- `runtime/src/hle/fs_mods.cpp` treats them like mods from the folder, except that they start off. `Config.toml` keeps the names of those
  that are on, as `built_in` under `[mods]`. A mod of the player's with the same name takes its place.
- The events that they needed are for all mods: `plot_price`, `building_setting` and `district_bonus` in `fs_mod_buildings.cpp`, `look`,
  `color` and `character_color` in `fs_mod_looks.cpp`, and the habit `rival_stock_noticed` in `fs_mod_cpu.cpp`.
- The cost of a three-star shop and the 99 stocks are numbers in the middle of functions. `tools/patch_dol.py` has the game read them
  from two unused places in memory, where the natives put the usual number or a mod's.

The numbers of those seven come from World Tour's own scripts (`_modpacks/resources/cswt` in
[its repository](https://github.com/FortuneStreetModding/fortunestreetmodding.github.io), CC0-1.0). The code here is our own.
