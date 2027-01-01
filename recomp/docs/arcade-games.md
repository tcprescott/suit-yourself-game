# Arcade games

How the four arcade games decide what happens, and what [mods](mods.md) can change. Read from the game's code and tables (USA).
In all four the result is drawn as the game opens, except [online](#online-what-is-hidden-is-drawn-after-the-choice). When a button
is pressed never matters.

- **Memory Block:** one of four sets of six blocks. In three of them Bowser is in small blocks and the prizes are in large ones.
  In the fourth all blocks are small and one holds Bowser. The player opens one block. For a player's first ten turns only the
  first two sets are used, and the fourth is never used in the first game of a match. Computer players choose by size only.
- **Slurpodrome:** five slimes with 2, 3, 3, 4 and 5 treasure chests. A chest holds gold, a seed of agility, a mole (nothing) or
  a mimic, which ends the race for that slime. A boulder also hits one slime. Computer players choose at random.
- **Round the Blocks:** nine cubes, eight lines. The pictures on the cubes depend on how the player is doing.
- **Dart of Gold:** the field each dart hits is drawn before the boards turn. The game waits for that field and then throws. What
  is on the boards depends on how the player is doing.

## Online, what is hidden is drawn after the choice

The game lays everything out before the choice, so it is in the memory of every player's computer. In an online match all
players therefore [draw](online-play.md#how-it-is-made) once more when the last choice is in, and `fs_arcade_choice.cpp` lays
out again what they couldn't see:

- **Memory Block:** the contents of the blocks are mixed again among blocks of the same size, the chosen one too. So a small block
  still holds what the set has for small blocks, also when a mod made the set.
- **Slurpodrome:** what is in the chests, which slime the boulder hits and how fast each slime runs. The number of chests in each
  lane and where they stand don't change. The game's own function draws them, with the game's own odds.

Round the Blocks and Dart of Gold leave nothing to choose, so they need no second draw. Outside online matches nothing is
different.

When a turn has to be played again after a repair, it brings the same draws. So a player who forced a repair could know the
race by then, but not a better block of the same size. Everybody sees that a turn starts again, and more than five such repairs
remove a player.

## Settings for mods

`arcade_setting(player, name, number)` is asked once for each setting, before anything is shown. `number` is what the game
would use this time, so a mod can change one setting and keep the rest.

### Memory Block

| Name | Meaning | Answer |
| --- | --- | --- |
| `memory_block_bowsers` | blocks with Bowser | 0 to 5 |
| `memory_block_cards` | blocks with a Suit Yourself card | 0 to 6 |
| `memory_block_stocks` | blocks with 10 stocks. Not asked with Easy Rules, which have no stocks | 0 to 6 |
| `memory_block_shop_values` | blocks that raise shop values by 10% | 0 to 6 |
| `memory_block_hint` | 1: Bowser's blocks are small and the others large. 0: all are the same size | 0 or 1 |

The other blocks hold cash. If the numbers add up to more than six, the last kinds in this table are left out.

With `memory_block_hint` at 0, computer players choose at random among all six blocks, and so can lose as anyone can.
`arcade_prize` changes what a prize is worth. The explanation before the game stays the original's, also when it hints at the
size of the blocks; the `text` event can change it.

### Round the Blocks

| Name | Meaning | Answer |
| --- | --- | --- |
| `round_the_blocks_cash` | gold for a line of Super Mushrooms or slimes; the game gives 50 x level | 0 to 999999 |
| `round_the_blocks_stocks` | stocks for a line of stocks; the game gives 5 x level | 0 to 99 |
| `round_the_blocks_sevens` | gold for a line of lucky sevens; the game gives 500 x level | 0 to 999999 |
| `round_the_blocks_cash_percent` | chance of a line of Super Mushrooms or slimes | 0 to 100 |
| `round_the_blocks_cards_percent` | chance of a line of Suit Yourself cards | 0 to 100 |
| `round_the_blocks_stocks_percent` | chance of a line of stocks | 0 to 100 |
| `round_the_blocks_warp_percent` | chance of a line of pipes or chimaera wings | 0 to 100 |
| `round_the_blocks_sevens_percent` | chance of a line of lucky sevens | 0 to 100 |

The two settings about stocks aren't asked with Easy Rules. The game's own chances depend on how the player is doing, and are
given in whole percent. Once a mod changes any chance, a game has lines of one picture at most. What is left of 100 is the chance
to win nothing, and chances that add up to more than 100 are cut from the end of the table.

As soon as a mod changes one of these, the board beside the cubes shows the real amounts and every chance, in place of
"50G x Lv.". So does the game's explanation of each prize.

### Slurpodrome

| Name | Meaning | Answer |
| --- | --- | --- |
| `slurpodrome_chest_gold` | gold in a chest; the game gives 20, or 40 with Easy Rules | 0 to 9999 |
| `slurpodrome_prize_per_level` | the prize for each level of the player who backed the winner; the game gives 100, or 200 with Easy Rules | 0 to 99999 |

The slimes' announcer names the new prize. How many chests a lane has and what is in them can't be changed yet.

### Dart of Gold

| Name | Meaning | Answer |
| --- | --- | --- |
| `dart_of_gold_coin` | gold for one coin; the game gives 10 x level | 0 to 999999 |
| `dart_of_gold_three_coins` | gold for three coins; the game gives 30 x level | 0 to 999999 |
| `dart_of_gold_treasure` | gold for a treasure chest; the game gives 100 x level | 0 to 999999 |
| `dart_of_gold_stocks` | stocks; the game gives 5 x level | 0 to 99 |
| `dart_of_gold_three_coins_fields` | fields with three coins | 0 to 11 |
| `dart_of_gold_treasure_fields` | fields with a treasure chest | 0 to 11 |
| `dart_of_gold_cards_fields` | fields with a Suit Yourself card | 0 to 11 |
| `dart_of_gold_stocks_fields` | fields with stocks | 0 to 11 |
| `dart_of_gold_shop_values_fields` | fields that raise shop values by 5% | 0 to 11 |
| `dart_of_gold_bowser_fields` | fields that lower shop values by 5% | 0 to 11 |

The board has twelve fields, and each is hit equally often. The other fields have one coin. Fields that don't fit any more
are left out from the end of the table. A board with only one kind of field isn't possible, and stays as the game made it.
Both settings about stocks aren't asked with Easy Rules. The second board, which says who gets the prize, can't be changed
yet.

As with Round the Blocks, the explanation shows the real amounts, and each prize's chance in brackets, once a mod changes
something.

### Examples

`libs/scripting/examples/round_the_blocks.luau` makes lucky sevens likelier and richer. `kinder_darts.luau` takes Bowser off the
dart board and doubles the prize at the Slurpodrome.
`libs/scripting/examples/memory_block.luau` makes all blocks the same size, with one Bowser. The mod editor has all of
them under New.

## How it is made

`fs_mod_arcade.cpp` writes the mods' blocks over the fourth set, right after the game has drawn a set and an order for them
(`fs_online_arcade.cpp`), and puts the original back before the next game. The order comes from the draw that all players take
part in, and the host's mods run on every computer, so online matches, replays and watchers all get the same blocks.

`fs_mod_slots.cpp` asks when the cubes are ready. For other chances it first draws which picture gets lines, and then faces of the
cubes that show just that. Both follow from the faces that the game had drawn, so they are the same everywhere too.

`fs_mod_darts.cpp` changes the board where the game reads its fields from a table, and `fs_mod_race.cpp` the four numbers that
the Slurpodrome pays by. The words come from the game's own messages, which are put back before the next arcade game.

The board beside the cubes is a picture in the game's files. `fs_slot_board.cpp` recognizes it by a hash of its contents and
has Aurora draw another one, which `fs_slot_board_art.cpp` makes from the game's own picture and letters of ours.
`tests/slot_board.sh` draws it without the game.