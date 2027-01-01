# Mods

New to this? The [modding guide](modding/README.md) starts with a first mod, and has recipes, answers to error messages, and
instructions for AI assistants. This page is the full list of what a mod can change.

A mod changes the game with a small [Luau](https://luau.org) script, with files that replace the game's, or both. Put
mods in the `mods` folder beside `Config.toml`, which the first start creates. Without any, the game plays as usual.
[Eight come with the game](built-in-mods.md), all off at first.
To turn one off without taking it out, use [Suit Yourself > Mods](mods-menu.md) in the main menu, or Tools > Mods in the menu bar.
Tools > Mods in the menu bar lists what loaded and why a mod was refused or switched off; the log says the same. A mod
is either

- one script, `NAME.luau`, or
- a folder with a script called `mod.luau`, a folder called `files`, or both.

`libs/scripting/examples/salary.luau` makes three suits enough for a salary and doubles it:

```lua
game.on("can_collect_salary", function(player, allowed)
	return player.suits >= 3
end)

game.on("salary", function(player, amount)
	return amount * 2, "Double pay"
end)
```

Each handler gets what the game decided as its last argument, and returns something else to change it. Returning
nothing keeps it. Handlers run often and at any time, so they should only work out an answer. Mods run in the order of
their names, each on the answer of the one before. They run in a sandbox without files, network or clock;
`libs/scripting` has its limits. An answer out of range switches the mod off.

## Changing mods while the game runs

The game notices when a script is added, changed or deleted, and uses it within a second, also in the middle of a match. So
you can keep a mod open in a text editor, or in the built-in [mod editor](mod-editor.md), and try each version as you save it.

- A new version starts afresh: what the script kept in its own variables is gone. Other mods run on.
- If a new version is refused, for a typing mistake for example, the last good one keeps running, and Tools > Mods says why.
  Saving a mod that was switched off switches it on again.
- `text`, `color`, `character_color`, `board_target` and `board_opponent` are asked again. Words that are on the screen already stay until the game
  shows them anew.
- What a mod did before stays done: `start_cash` counts from the next match.
- Files that a mod replaces still need a restart.
- In a match by a tournament preset the preset's mods run on, and yours change after it.
- The match log notes the change. A replay of that match can't follow it, because it plays with the mods you have then.

## The match

| Event | Asked | Answer |
| --- | --- | --- |
| `turn_begins(player, turn)` | once as each turn begins, before the roll. `turn` counts every player's turns, from 1 | none; it is a place to change memory |
| `audience_chose(question, choice, votes)` | once, when the time to vote on a [question to the audience](modding/audience.md) is up | none; do here what they chose |

Everything a script can see, draw and remember is under [The whole match](#the-whole-match).

## Rules

| Event | Asked | Answer |
| --- | --- | --- |
| `can_collect_salary(player, allowed)` | when a player reaches the bank | true or false |
| `salary(player, amount)` | whenever the game works out a salary: at the bank, on its screen, for some venture cards, and when a computer player plans ahead | 0 to 999999 |
| `land(player, square, card)` | once each time a player stops on a square, after buying, paying and the like | the venture card to play, 1 to 128, or 0 for none. `card` is an event square's own card, or 0 |
| `start_cash(player, amount)` | when a match starts | 0 to 99999 |
| `can_win(player, enough)` | does the player win on reaching the bank? Computer players ask it to plan ahead | true or false |
| `goes_bankrupt(player, yes)` | when a player in debt has nothing left to sell | true or false; with false the rest of the debt is let go and they play on with no cash |
| `dice(player, kind, number)` | once for each roll, whose highest number depends on the board; `kind` is `"move"`, or `"prize"` for the rolls of some venture cards | 1 to 8. A prize stops at the highest number on its die |
| `shop_price(square, price)` | when the price of a shop with an owner is worked out: after buying or investing, and when a computer player plans to | 1 to 99999 |
| `commission(player, payment, amount)` | for each player, when someone pays at a shop | 0 to 999999 |
| `dividend(player, district, payment, amount)` | for each player with stock in the district, when someone pays at a shop there | 0 to 999999 |
| `stock_limit(player, district, number)` | how much stock a player can buy at once. Above what their cash buys has no effect | 0 to 999 |

`libs/scripting/examples/bank_card.luau` plays a venture card for whoever stops at the bank. A card can move the
player, and then `land` is asked again where they stop. After four such cards in one turn it is no longer asked, so
that every turn ends. Computer players don't know about `land` when they plan their route.

## Buildings and districts

| Event | Asked | Answer |
| --- | --- | --- |
| `plot_price(square, price)` | when the price of a building on a vacant plot is worked out, except a three-star shop, which is a shop. Below 0, its owner gets that much | -999999 to 999999 |
| `building_setting(name, number)` | when a three-star shop is built or looked at: `"three_star_shop_value"`, which is also what it costs, and `"three_star_shop_price"`, the price at that value | 1 to 9999 |
| `district_bonus(name, shops, owned, percent)` | what owning `owned` of a district's `shops` shops does to their `"price"`, or to the most `"investment"` they take | 0 to 10000 percent |

## Venture cards and arcade games

| Event | Asked | Answer |
| --- | --- | --- |
| `venture_card(player, card)` | when a player picks a panel; the card you return takes its place, with its own picture and text | 1 to 128 |
| `venture_cash(player, card, amount)` | after a card has done its work; `amount` is what it did to the player's cash, often 0. What it did to other players stays | -999999 to 999999 |
| `arcade_prize(player, name, amount)` | after an arcade game, for `"cash"` (each winner), `"stocks"`, `"suit_yourself_cards"` and `"shop_value_percent"` (the last three once, for all winners) | cash -999999 to 999999, stocks 0 to 99, cards 0 to 9, percent -90 to 200 |
| `arcade_setting(player, name, number)` | as an arcade game opens, once for each [setting](arcade-games.md#settings-for-mods), such as `"memory_block_bowsers"` | a number |

### Cards of your own

`game.card(number, card)` gives a venture card, 1 to 128, words and an effect of your own. It stands at the top level of the
file, as `game.on` does:

```lua
game.card(5, {
	text = "It's your birthday! Everybody gives you 50G!",
	play = function(player, card)
		for _, other in game.players do game.pay(other, player, 50) end
	end,
})
```

- `text` is what the card says, up to 200 bytes. About 120 letters fit well: three lines, which the game breaks by itself.
  The words and effect of the game's card 5 are gone while the mod is on; its picture stays.
- `play` runs once, when the card has been read. It can [move cash](#moving-cash) and change memory, and `venture_cash` is asked
  after it, as for every card. What it returns doesn't count.
- The card turns up wherever number 5 would: on the panels, on event squares, and when `venture_card` or `land` answers 5.
- If several mods make the same card, the last one by name counts.

`libs/scripting/examples/own_cards.luau` has three such cards.

## Computer players

| Event | Asked | Answer |
| --- | --- | --- |
| `cpu_character(player, name)` | before a computer player's turn: whose way of playing to use | a character below, or `"mii"` to keep a Mii's own |
| `cpu_habit(player, name, number)` | right after that, for each habit below | a number |
| `cpu_buy_shop(player, square, yes)` | buy the free shop they landed on? | true or false |
| `cpu_buy_out(player, square, yes)` | buy another player's shop for five times its value? | true or false |
| `cpu_buy_stock(player, district, number)` | when they have decided to buy stock | 0 to 999; 0 buys none |
| `cpu_invest(player, square, amount)` | when they have decided to invest in a shop | 0 to 999; 0 invests nothing |

A computer player never spends more than it has, whatever a mod says. Habits: `stock_bought_at_once` (up to 999),
`cash_before_investing` and `cash_kept_when_investing` (up to 32000), `most_invested_at_once` (up to 9999),
`rebuild_chance` and `trade_chance` (0 to 100), and `rival_stock_noticed` (1 to 999): how much stock a rival must hold
before a computer player sells its own to lower the price, 99 in the original. They also count four suits when they plan their route to the bank.

Characters: `mario`, `luigi`, `peach`, `yoshi`, `bowser`, `toad`, `donkey_kong`, `wario`, `waluigi`, `daisy`, `birdo`,
`diddy_kong`, `bowser_jr`, `slime`, `princessa`, `kiryl`, `yangus`, `angelo`, `platypunk`, `bianca`, `alena`, `carver`,
`jessica`, `dragonlord`, `stella`, `patty`, `goodybag`, `healslime`, `lakitu`.

## Looks

| Event | Asked | Answer |
| --- | --- | --- |
| `look(name, number)` | when a die is thrown: `"dice_straight"`, 1 if it isn't thrown to a side, and `"dice_spin"`, how fast it turns | 0 or 1, and 0 to 2000 |
| `color(name, color)` | as the game starts: each of the 16 colors of players, as `"#RRGGBB"`. The game has two lists of them, so it asks twice | a color like that; anything else changes nothing |
| `character_color(character, place, name)` | as the game starts: the four colors that a character can get in a match | a color's name |

Colors: `red`, `blue`, `yellow`, `green`, `white`, `navy`, `lime`, `pink`, `amber`, `orange`, `dark_green`, `brown`, `violet`,
`purple`, `light_blue`, `crimson`.

## Text, boards and menus

| Event | Asked | Answer |
| --- | --- | --- |
| `text(id, text)` | for every message in the player's language, as the game starts | the new text, up to 4000 bytes |
| `board_target(board, rules, target)` | as the game starts: the target the menus suggest for each of the game's own boards (1 to 18) with `"standard"` and `"easy"` rules | 1000 to 999999 |
| `board_opponent(board, rules, seat, name)` | the same, for the three opponents on that board in Tour mode | a character |
| `open_screen(from, to)` | when a menu goes to another screen | a screen below |

A text can hold commands such as `<turnpl>` (the player's name) and `<n>` (a new line). Keep the ones you need: a mod
can only use those the original text had, and new lines.

Screens: `title`, `opening`, `rule_select`, `options`, `free_play_board`, `board_confirm`, `match_settings`, `top_menu`,
`data_select`, `customize`, `item_shop`, `collection`, `trophies`, `records`, `results`, `history`, `venture_cards`,
`character_analysis`, `sound_test`, `zone_select`, `world_map`. `from` is an empty text for any other. A screen that
needs a choice from the one you skip uses whatever was chosen last.

## Players and squares

`player` has `index` (1 to 4), `level`, `cash`, `suits` (Suit Yourself cards included), `shop_value`, `net_worth`,
`turns`, `rank` (1 has the highest net worth, and players who are level share a rank), `square` (where they are), `stock`
(a list with how much they hold in each district), `playing` (false once they are out) and `memory`. `square` has `index`
(from 0, as board editors count) and `type`: `shop`, `vacant_plot`, `bank`, `venture`, `suit`, `change_of_suit`,
`take_a_break`, `boon`, `boom`, `stockbroker`, `roll_on`, `arcade`, `switch`, `cannon`, `event` or `other`. Shops and
vacant plots also have `owner` (a player's number, or nil), `district`, `value` and `price`. A vacant plot has
`building`: `checkpoint`, `circus`, `balloonport`, `tax_office`, `home`, `estate_agency`, `three_star_shop`, or nil while it is empty.

## The whole match

These work in every handler while a match is being played. Before its first turn, and in the menus, only
`game.random` does, and that only once the match is being set up (`start_cash`). The game also asks some rules before a match,
such as `start_cash` for the board that a menu shows. If a handler needs the match then, the game keeps its own answer, the log
says so once, and the mod stays on.

| Name | What it is |
| --- | --- |
| `game.players` | a list of everybody still in the match, in the order of their seats |
| `game.squares` | a list of all squares |
| `game.stock_prices` | a list with the price of a stock in each district (0 under Easy Rules, which have no stocks) |
| `game.current_player` | the player whose turn it is |
| `game.turn` | the number of the turn, counting every player's |
| `game.target` | the net worth needed to win |
| `game.rules` | `"standard"` or `"easy"` |
| `game.random(high)`, `game.random(low, high)` | a whole number by chance, from 1 or `low` to `high` |
| `game.memory.NAME`, `player.memory.NAME` | a whole number that the mod keeps for this match, or for this player in it; nil until it is set |
| `game.give(player, amount)` | gives a player cash from the bank, or takes it if the amount is below 0 |
| `game.pay(from, to, amount)` | has one player pay another |
| `game.ask(name, text, choices, turns)` | asks the people who watch with their phones, and `audience_chose` brings the result: [Asking the audience](modding/audience.md) |
| `game.team_vote(teams, seconds)` | at the top level of the file: people with phones play in random teams that [vote on every move](chaos-vote.md) |
| `game.give_card(player, card)` | plays venture card 1 to 128 for a player where they stop next |

- **Easy Rules have no districts.** Cards 16, 21, 31, 32, 37, 41, 42, 48, 49, 60, 63, 64 and 97 need them, and the original leaves them out there. A mod
  can't bring them back: such an answer to `land` or `venture_card` changes nothing, and `game.give_card` returns false. They work if a mod
  [makes its own card](#cards-of-your-own) of the number.
- **Chance.** The numbers are fixed for each question: the same event with the same arguments brings the same numbers for
  the rest of the turn, and others in the next turn. So a price that the game asks for ten times doesn't flicker, and
  everybody in an online match gets the same. Calling `game.random` twice in one handler gives two different numbers.
  A player who changes their copy of the game could work the numbers out beforehand.
- **Memory** starts empty in each match and goes with it: into a quick save, and back when a turn is played again. It can
  only be changed in `turn_begins`, `audience_chose`, `land`, `venture_cash` and the `play` of a [card of your own](#cards-of-your-own), because those happen once on every computer in an online match,
  and read anywhere. All mods together can keep 382 numbers, from -2147483648 to 2147483647. Set one to nil to free its
  place. A name has at most 40 letters.
- `game.players[2]` isn't always player 2, because somebody may be out. Compare `index`, or the players themselves with `==`.

### Moving cash

`game.give` and `game.pay` work in the same places where memory can be changed: `turn_begins`, `audience_chose`, `land`, `venture_cash` and a card's
`play`. Nobody pays more than the ready cash they have, so nobody has to sell something for it, and nobody gets above 999999.
Both return the amount that really moved, for `game.give` below 0 if it was taken. Fractions are rounded down. `player.cash` and
`player.net_worth` show the new amounts at once.

In `venture_cash`, what these two move comes on top of the answer.

`libs/scripting/examples` has `catch_up` (rank), `jackpot` (chance and memory), `festival` (both, for a district) and `robin_hood` (cash from one player to another), and `audience_gift` (votes).

## Replacing files

A file in a mod's `files` folder is used instead of the one at the same place on the disc. `files/sound/stream` holds
the music, `files/bg/langEN` the boards' backgrounds in English, `files/chara` the character models and `files/param`
the boards. If two mods replace the same file, the last one by name wins. A new model or
background needs parts with the same names as the old one, or the game stops when it loads it. Never share files made
from the game's own.

## The pay screen

The text after a salary names a line on the pay screen, with what the mod added or took away. Without one, the line has
the mod's name. Labels are cut to 20 characters. If more than two mods change a salary, all but the first share a line,
"Other mods".

## How it is made

- `runtime/src/hle/fs_mod_memory.cpp`: memory, and the number that chance starts from. They travel in the bytes of the
  game's own quick save, where the net worth graph of the three guests would be, which they don't have. So a quick save, the
  start of a turn and an online repair all bring them back.
- `patches/51-mod-reload.patch` calls `FsMods::Watch` each frame, which looks at the folder about three times a second.
- `runtime/src/hle/fs_mods.cpp`, `patches/script-mods.patch`: loads the mods and connects game functions to their events.
  A new event needs one more native wrapper there and a line in `runtime/include/fs_mod_events.h`, a row here and in [the
  instructions for AI assistants](modding/ai-instructions.md), and how the game asks it in `tools/modcheck`, whose tests
  say what is missing. Let mods change memory in it (`kModMemoryEvents`) only if it happens exactly once on every
  computer in an online match. `setup.sh` copies `libs/scripting` and Luau into the build.
