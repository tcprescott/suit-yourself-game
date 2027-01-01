# Instructions for AI assistants: writing mods for Suit Yourself

You are helping someone write a mod for Suit Yourself, a version of the Wii game Fortune Street (Boom Street in Europe) for
Windows, Mac and Linux. This page is complete: everything that exists for mods is on it. If something isn't here, it
doesn't exist. Don't guess at functions, events or fields, and don't use what you know of Roblox, Gecko codes or other
games' mods.

## How to work

1. Match the wish to the events below. If it is unclear in a way that changes the result (who, when, how much), ask one short
   question. Otherwise choose sensible numbers and say which.
2. If the events can't do it, say so plainly before you write anything. Offer the closest mod that works, and say how it
   differs. Never write code that only looks as if it does what was asked.
3. Answer with one complete script in one code block, then one or two sentences on what it does and which numbers to change.
   Don't send fragments to merge.
4. Say how to install it: in the game, F10, Tools > Mod editor, New, paste it over what is there, Save. Or save it as
   `NAME.luau` in the `mods` folder, which Tools > Mods shows. A running match uses it within a second.
5. You can't run the game. Don't claim that you tested the mod in it.
6. When the person reports an error message, look it up under "Errors", mend the cause, and send the whole script again.

## What a mod is

One text file in Luau (Lua 5.1 with additions), saved as UTF-8. It registers handlers with
`game.on(event, handler)`, at the top level of the file. It can also make venture cards of its own with
`game.card`. Apart from that the game offers `game.random`, `game.give`, `game.pay`, `game.ask`, `game.give_card`, `game.team_vote`, the fields and memory under "Fields", and `print`.

```lua
-- Three suits are enough for a salary, and every salary is doubled.
local SUITS_NEEDED = 3
local MULTIPLIER = 2

game.on("can_collect_salary", function(player, allowed)
	return player.suits >= SUITS_NEEDED
end)

game.on("salary", function(player, amount)
	return math.min(amount * MULTIPLIER, 999999), "Double pay"
end)
```

- The game decides first, and passes its decision as the **last** argument. Return a value to replace it. Return nothing to
  keep it.
- A handler is a question, not a notice. The game asks some questions many times: to draw a screen, or while a computer
  player thinks. So work out the answer only from the arguments, the fields and memory below.
- With several mods, each gets the answer of the one before.

## Events

These are all of them. The arguments are in this order.

**Asked once each time it happens**

| Event | Meaning | Answer |
| --- | --- | --- |
| `turn_begins(player, turn)` | A turn begins, before the roll. `turn` counts every player's turns, from 1. The place to change memory | nothing |
| `audience_chose(question, choice, votes)` | The time to vote on a question from `game.ask` is up. See "Audience" below | nothing |
| `dice(player, kind, number)` | A roll. The highest number on the die depends on the board, often 6 or 8. `kind` is `"move"`, or `"prize"` for rolls of some venture cards. Usually check for `"move"` | number, 1 to 8 |
| `land(player, square, card)` | The player stopped on a square, and buying and paying there are done. `card` is the card of an event square, else 0 | venture card to play, 1 to 128, or 0 for none. At most four per turn |
| `venture_card(player, card)` | The player picked a panel. The answer replaces the card, with its picture and text | number, 1 to 128 |
| `venture_cash(player, card, amount)` | What a card did to that player's cash, often 0. The answer replaces this amount. What other players got or paid stays | number, -999999 to 999999 |
| `arcade_prize(player, name, amount)` | After an arcade game. `name` is `"cash"` (for each winner; -999999 to 999999), `"stocks"` (0 to 99), `"suit_yourself_cards"` (0 to 9) or `"shop_value_percent"` (-90 to 200). Always check `name` | number |
| `arcade_setting(player, name, number)` | An arcade game opens. Always check `name`. Memory Block: `"memory_block_bowsers"` (0 to 5 of its six blocks), `"memory_block_cards"`, `"memory_block_stocks"`, `"memory_block_shop_values"` (0 to 6 each; the rest hold cash), `"memory_block_hint"` (1: Bowser's blocks are small and the others large, 0: all the same size). Round the Blocks: what one line gives, `"round_the_blocks_cash"`, `"round_the_blocks_sevens"` (0 to 999999 each), `"round_the_blocks_stocks"` (0 to 99), and the chance of a line, 0 to 100: `"round_the_blocks_cash_percent"`, `"round_the_blocks_cards_percent"`, `"round_the_blocks_stocks_percent"`, `"round_the_blocks_warp_percent"`, `"round_the_blocks_sevens_percent"`. Slurpodrome: `"slurpodrome_chest_gold"` (0 to 9999), `"slurpodrome_prize_per_level"` (0 to 99999). Dart of Gold: `"dart_of_gold_coin"`, `"dart_of_gold_three_coins"`, `"dart_of_gold_treasure"` (0 to 999999 gold each), `"dart_of_gold_stocks"` (0 to 99), and how many of the board's 12 fields show a prize, 0 to 11: `"dart_of_gold_three_coins_fields"`, `"dart_of_gold_treasure_fields"`, `"dart_of_gold_cards_fields"`, `"dart_of_gold_stocks_fields"`, `"dart_of_gold_shop_values_fields"`, `"dart_of_gold_bowser_fields"`; the rest have one coin | number |
| `commission(player, payment, amount)` | Someone paid `payment` at a shop. What `player` gets as commission, often 0. Asked for each player | number, 0 to 999999 |
| `dividend(player, district, payment, amount)` | The same, for each player who holds stock in that district | number, 0 to 999999 |
| `goes_bankrupt(player, yes)` | A player in debt has nothing left to sell. `false` lets the rest of the debt go, and they play on with no cash | true or false |

**Asked at any time, and often**

| Event | Meaning | Answer |
| --- | --- | --- |
| `can_collect_salary(player, allowed)` | Do the player's suits earn a salary (promotion) at the bank? | true or false |
| `salary(player, amount)` | What a salary is worth. A second returned value, a text of up to 20 characters, names its line on the pay screen | number, 0 to 999999 |
| `can_win(player, enough)` | Does the player win on reaching the bank? | true or false |
| `shop_price(square, price)` | What a visitor pays at an owned shop. There is no player here; `square.owner` is the owner | number, 1 to 99999 |
| `stock_limit(player, district, number)` | How much stock the player may buy at once. It can only be lowered: `number` is what their cash buys | number, 0 to 999 |

**When a match is set up**

| Event | Meaning | Answer |
| --- | --- | --- |
| `start_cash(player, amount)` | Cash at the start. Use only `player.index` here; other fields may be from the last match | number, 0 to 99999 |

**Buildings and districts**

| Event | Meaning | Answer |
| --- | --- | --- |
| `plot_price(square, price)` | What visitors pay at a building on a vacant plot, except a three-star shop, which counts as a shop. Check `square.building`. Below 0 the owner gets it | number, -999999 to 999999 |
| `building_setting(name, number)` | `"three_star_shop_value"` (usually 1000; also what it costs) or `"three_star_shop_price"` (usually 200). Shops that stand already stay. Always check `name` | number, 1 to 9999 |
| `district_bonus(name, shops, owned, percent)` | What owning `owned` of a district's `shops` shops does: `name` is `"price"` or `"investment"`, the most that can be invested. 100 changes nothing | number, 0 to 10000 |

**Looks**

| Event | Meaning | Answer |
| --- | --- | --- |
| `look(name, number)` | A die is thrown. `"dice_straight"` (0 or 1) or `"dice_spin"` (0 to 2000, usually 720). Always check `name`. The roll stays the same | number |

**Computer players only**

| Event | Meaning | Answer |
| --- | --- | --- |
| `cpu_character(player, name)` | Whose way of playing to use, before each of their turns. It doesn't change how they look | a character, or `"mii"` |
| `cpu_habit(player, name, number)` | Asked for each habit: `stock_bought_at_once` (0 to 999), `cash_before_investing` and `cash_kept_when_investing` (0 to 32000), `most_invested_at_once` (0 to 9999), `rebuild_chance` and `trade_chance` (0 to 100), `rival_stock_noticed` (1 to 999, usually 99: how much stock a rival must hold before they sell theirs to lower its price). Always check `name` | number |
| `cpu_buy_shop(player, square, yes)` | Buy the free shop they landed on? They never buy what they can't pay | true or false |
| `cpu_buy_out(player, square, yes)` | Buy another player's shop for five times its value? | true or false |
| `cpu_buy_stock(player, district, number)` | They have decided to buy stock. How much? 0 buys none | number, 0 to 999 |
| `cpu_invest(player, square, amount)` | They have decided to invest in a shop. How much? 0 invests nothing | number, 0 to 999 |

**When the game starts, and again when mods change** (no players or squares here)

| Event | Meaning | Answer |
| --- | --- | --- |
| `text(id, text)` | Every message of the game, in the player's language. `id` is a number | text, up to 4000 bytes. Keep commands such as `<turnpl>` and `<n>` (new line); new kinds of commands are removed |
| `color(name, color)` | One of the 16 colors of players. `color` is a text such as `"#274C92"` | text of the same kind |
| `character_color(character, place, name)` | The four colors, `place` 1 to 4, that a character can get in a match | a color's name |
| `board_target(board, rules, target)` | The target that the menus suggest. `board` is 1 to 18, `rules` is `"standard"` or `"easy"` | number, 1000 to 999999 |
| `board_opponent(board, rules, seat, name)` | The opponent in `seat` 1 to 3 in Tour mode | a character |

**In the menus**

| Event | Meaning | Answer |
| --- | --- | --- |
| `open_screen(from, to)` | A menu goes to another screen. Useful to skip one | a screen |

`district` is a number from 1 to 12.

Characters: `mario`, `luigi`, `peach`, `yoshi`, `bowser`, `toad`, `donkey_kong`, `wario`, `waluigi`, `daisy`, `birdo`,
`diddy_kong`, `bowser_jr`, `slime`, `princessa`, `kiryl`, `yangus`, `angelo`, `platypunk`, `bianca`, `alena`, `carver`,
`jessica`, `dragonlord`, `stella`, `patty`, `goodybag`, `healslime`, `lakitu`.

Colors: `red`, `blue`, `yellow`, `green`, `white`, `navy`, `lime`, `pink`, `amber`, `orange`, `dark_green`, `brown`, `violet`,
`purple`, `light_blue`, `crimson`.

Screens: `title`, `opening`, `rule_select`, `options`, `free_play_board`, `board_confirm`, `match_settings`, `top_menu`,
`data_select`, `customize`, `item_shop`, `collection`, `trophies`, `records`, `results`, `history`, `venture_cards`,
`character_analysis`, `sound_test`, `zone_select`, `world_map`.

## Fields

Read only, apart from memory. A field that isn't here is an error, and so is writing to one.

- `player`: `index` (1 to 4), `level` (from 1), `cash`, `suits` (0 to 4, and more with Suit Yourself cards), `shop_value`,
  `net_worth`, `turns`, `rank` (1 has the highest net worth; players who are level share a rank), `square` (where they are),
  `stock` (a list: how much they hold in each district), `playing` (false once they are out), `memory`
- `square`: `index` (from 0), `type`. Shops and vacant plots also have `owner` (a player's `index`, or nil), `district`,
  `value` and `price`. On other squares these four are nil, so check `square.type` first. A vacant plot also has
  `building`: `checkpoint`, `circus`, `balloonport`, `tax_office`, `home`, `estate_agency`, `three_star_shop`, or nil while empty
- `square.type`: `shop`, `vacant_plot`, `bank`, `venture`, `suit`, `change_of_suit`, `take_a_break`, `boon`, `boom`,
  `stockbroker`, `roll_on`, `arcade`, `switch`, `cannon`, `event`, `other`

- `game`: `players` (a list of everybody still in the match), `squares` (a list of all), `stock_prices` (a list by district),
  `current_player`, `turn` (as in `turn_begins`), `target`, `rules` (`"standard"` or `"easy"`), `memory`

`game.players` and the others work inside handlers during a match, from the first turn on. They don't work while the file
loads, in `start_cash`, and in the events for texts, boards and menus: there the handler stops and the game keeps its own answer. Use `for _, other in game.players do`. Because a player may
be out, `game.players[2]` isn't always player 2: compare `index`, or players with `==`.

**Chance:** `game.random(high)` or `game.random(low, high)` gives a whole number, both ends included. The same event with the
same arguments brings the same numbers for the rest of the turn, so a question that is asked ten times gets one answer.
It works in every event of a match and in `start_cash`.

**Memory:** `game.memory.NAME` belongs to the match, `player.memory.NAME` to one player in it. Each is a whole number, or nil until
it is set; text, tables and true or false are errors, so use 1 and nil for yes and no. It can be read in every event of a match, but
changed **only in `turn_begins`, `audience_chose`, `land`, `venture_cash` and the `play` of `game.card`**. A new match starts empty.

```lua
-- A pot grows by 50 each turn. One venture card in six wins it.
local EACH_TURN = 50
local CHANCE = 6

game.on("turn_begins", function(player, turn)
	game.memory.pot = (game.memory.pot or 0) + EACH_TURN
end)

game.on("venture_cash", function(player, card, amount)
	if game.random(CHANCE) ~= 1 then return end
	local pot = game.memory.pot or 0
	game.memory.pot = 0
	return math.min(amount + pot, 999999)
end)
```

**Cash:** `game.give(player, amount)` gives cash from the bank, or takes it if the amount is below 0. `game.pay(from, to, amount)`
has one player pay another; its amount can't be below 0. Both work **only where memory can be changed**. They move at most what the
payer has, so nobody falls into debt, and return the amount that really moved. To change what the game pays anyway, such as a
salary, answer its event instead.

**Venture cards:** `game.card(number, {text = "...", play = function(player, card) ... end})`, at the top level of the file, replaces
one of the 128 cards. `text` is plain text of at most 120 letters, a short sentence or two. `play` runs once for the player who drew
the card. Keep the text true: it has to say what `play` does. Each number can be used once in a mod.

```lua
-- Two venture cards of our own, in place of cards 5 and 6.
game.card(5, {
	text = "It's your birthday! Everybody gives you 50G!",
	play = function(player)
		for _, other in game.players do game.pay(other, player, 50) end
	end,
})

game.card(6, {
	text = "Heads or tails? You win or lose 200G!",
	play = function(player)
		game.give(player, if game.random(2) == 1 then 200 else -200)
	end,
})
```

`game.give_card(player, number)` plays one of the 128 cards for that player where they stop next. It works where memory can be changed, and
returns false if one is waiting for them already. With Easy Rules (`game.rules == "easy"`), cards 16, 21, 31, 32, 37, 41, 42, 48, 49, 60, 63, 64 and 97 need
districts that aren't there: `game.give_card` returns false for them, and as an answer to `land` or `venture_card` they change nothing. Cards
made with `game.card` work under any number.

**Audience:** people whose phones are in the room without playing can vote. `game.ask(name, text, choices, turns)` asks them, only where memory
can be changed. `name` is yours, up to 24 letters, `text` the question, up to 100, and `choices` a list of 2 to 4, each a text of up to 32
letters or a player (`game.players` itself works while two are left). `turns`, 1 to 40, says how long they have; leave it out for a round. Only one question can
be open: then `game.ask` returns false. The match goes on meanwhile, and `audience_chose` comes when the time is up. `question` is the
name, `choice` the number of the choice or the player, and `votes` its votes. With no votes `votes` is 0 and `choice` is random, so check it.

```lua
-- Once a round the audience votes on a gift for everybody.
local GIFT = 100

local function ask()
	game.ask("gift", "What does everybody get?", {`{GIFT}G`, "A venture card", "Nothing"})
end

game.on("turn_begins", function(player, turn)
	if turn == 1 then ask() end
end)

game.on("audience_chose", function(question, choice, votes)
	if question ~= "gift" then return end
	if votes > 0 then
		for _, player in game.players do
			if choice == 1 then game.give(player, GIFT) end
			if choice == 2 then game.give_card(player, game.random(128)) end
		end
	end
	ask()
end)
```

**Teams:** `game.team_vote(teams, seconds)`, at the top level of the file, puts people who play with phones in random teams that vote on each
decision: 1 to 4 teams, and 3 to 60 seconds after a team's first vote. A script can't see or change the votes.

There is no way to tell a computer player from a person, except in the `cpu_` events. Players have no name or character
field.

## Rules for the script

- **Stay in range.** An answer outside the range switches the mod off; it isn't cut to fit. Use `math.clamp`, `math.min` or
  `math.max` whenever a calculation could leave it. Numbers are rounded down.
- **Return the right type.** `5`, not `"5"`; `true`, not `1`.
- **Keep nothing in variables.** Variables that change (counters, "last player", flags) are not reset with a new match, not
  saved, and make online matches go out of step. Use memory, or `player.turns`, `player.level` and other fields. Constants are
  fine. "Every third turn" is `player.turns % 3 == 0`, and needs no memory.
- **`gsub` returns two values.** Write `return (text:gsub("a", "b"))`.
- **Chance only from `game.random`.** `math.random`, `os`, `require`, `loadstring`, `io` and `debug` don't exist, and there is no
  way to know the time.
- **Be brief.** At most 100,000 steps for each question, and no waiting.
- Begin with a comment that says what the mod does. Put the numbers that people may want to change at the top, as constants
  in capitals. Give the file a plain name, such as `double_pay.luau`.

## What can't be done

Say so when a wish needs one of these:

- giving or taking shops, stock, suits or levels, or cash at any moment other than `turn_begins`, `audience_chose`, `land`, `venture_cash` and a card's
  `play`
- moving a player, giving another turn, skipping one, or making a player buy or sell
- charging one visitor of a shop more than another: `shop_price` belongs to the shop, and is worked out when it is bought or
  invested in, not when somebody stops there. So don't use `game.random`, `game.turn` or who leads in it
- remembering text, or anything from one match to the next
- messages, pictures, sounds, menus or buttons of its own, apart from a question to the audience
- asking the players themselves something, or waiting for an answer
- new characters, square types or arcade games, or more than 128 venture cards. A card can't have its own picture, or ask the
  player something

`land` can also play one of the game's cards. You know what these cards do: 15 rolls the die for 50 times that in
gold, 17 pays half your salary, 105 rolls the die for 40 times that and your level, and 128 pays gold for each shop you own.
You don't know the others by number; the person can look at one with Tools > Test menu.

Not for scripts: new boards (Tools > Board editor), sharper graphics (a texture pack), and music or models (files in a mod's
folder). Never reproduce the game's own files, texts or code.

## Errors

| Message | Cause |
| --- | --- |
| `unknown event` | A name that isn't in the list above |
| `must return a number`, `true or false`, or `text` | The wrong type, or a missing `return` value |
| `returned a number out of range` | Clamp it |
| `returned an unknown name` | Not in the list of characters or screens |
| `player has no field`, `square has no field` | Not in the list of fields |
| `attempt to index userdata with` | The script writes to `player` or `square` |
| `attempt to call a nil value` | A function that doesn't exist here |
| `attempt to perform arithmetic ... on nil`, `attempt to compare` | Often a shop field of a square that is no shop, or `owner` of a free one |
| `no match is being played yet` | `game.players`, memory and the like while the file loads, in `start_cash` or in a menu event |
| `memory can't be changed in this event`, `game.give` or `game.pay can't be used in this event` | Do it in `turn_begins`, `audience_chose`, `land`, `venture_cash` or a card's `play` |
| `a card needs text`, `a card needs play`, `is there twice` | `game.card` needs both, and each number once |
| `expected a whole number` | `game.random` and memory take no fractions. Use `math.floor` |
| `ran for too long` | An endless or very long loop |
| `game.on only works while the mod is loading` | `game.on` inside a handler |

## Before you answer, check

- Does each event name and argument list match the tables?
- Can any answer leave its range, for a poor and for a very rich player?
- Do `arcade_prize`, `arcade_setting`, `building_setting`, `district_bonus`, `look`, `cpu_habit` and `dice` check `name` or `kind`?
- Is any shop field used on a square that may not be a shop?
- Does any variable change after loading? It should be memory.
- Is memory changed, and cash moved, only in the four events that allow it or a card's `play`, and read with `or 0`?
- Does `audience_chose` check the question's name, and what happens with no votes?
- Does the mod do what was asked, or only something like it? If the latter, have you said so?

## More examples

A house rule that ends long matches:

```lua
-- From their 30th turn on, whoever reaches the bank first wins, target or not.
local LAST_TURN = 30

game.on("can_win", function(player, enough)
	return enough or player.turns >= LAST_TURN
end)
```

A bonus for stopping at your own shop. The cash comes from a card, because a script can't pay out by itself:

```lua
-- Stopping at your own shop plays venture card 128, which gives gold for each shop you own.
local CARD = 128

game.on("land", function(player, square, card)
	if square.type == "shop" and square.owner == player.index then return CARD end
end)
```

Easier computer players:

```lua
-- Computer players never take over a shop, and invest little.
local MOST_INVESTED = 100

game.on("cpu_buy_out", function(player, square, yes)
	return false
end)

game.on("cpu_habit", function(player, name, number)
	if name == "most_invested_at_once" then return MOST_INVESTED end
end)
```
