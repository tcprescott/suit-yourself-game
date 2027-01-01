# Recipes

Pieces to copy, change and combine. Each works as it is. [Mods](../mods.md) has the ranges and all events.

These examples are complete mods. The mod editor offers them under New, and they are in
[`libs/scripting/examples`](../../../libs/scripting/examples):

| Example | What it does | Shows how to |
| --- | --- | --- |
| `salary` | Three suits are enough, and salaries double | change a rule and an amount, and name a line on the pay screen |
| `level_bonus` | 50 more salary for each level | use a player's field |
| `underdog` | Higher salary for players who are worth little | act only sometimes |
| `house_rules` | More cash, no low rolls, dearer shops | put several rules in one mod |
| `small_districts` | A smaller bonus for two of three shops, from Custom Street World Tour | change what a district is worth |
| `quick_match` | From turn 30, whoever reaches the bank wins | end a match early |
| `early_safety` | No bankruptcy in the first 15 turns | answer yes or no |
| `six_sided_die` | A die from 1 to 6, also where a board has a bigger one | change moves but not prize rolls |
| `main_street` | One district is dear, the rest is cheaper | tell districts apart |
| `small_investors` | Little stock at once, higher dividends | set a limit for people and computer players |
| `own_shop_bonus` | A card for stopping at your own shop | react to where a player stops |
| `bank_card` | A card for stopping at the bank | choose from a list |
| `kind_cards` | Cards and arcade games never cost you cash | change what a card does |
| `lucky_cards` | 100 gold with each card, double arcade prizes | the same, the other way |
| `memory_block` | Memory Block with one Bowser and blocks of one size | set up an arcade game from a table |
| `round_the_blocks` | Round the Blocks with likelier and richer lucky sevens | change the chance and the amount of a prize |
| `kinder_darts` | Dart of Gold without Bowser, and double prizes at the Slurpodrome | change several games in one mod |
| `catch_up` | The leader earns less, the last one more | compare players |
| `jackpot` | A pot that grows, for a lucky venture card | use chance, and remember a number |
| `own_cards` | Three venture cards with new words and effects | make cards of your own, and move cash |
| `robin_hood` | Now and then the leader pays the last | have one player pay another |
| `audience_gift` | People who watch with their phones vote on what everybody gets | [ask the audience](audience.md), and give cards |
| `festival` | Double dividends in a district drawn by chance | do something every so many turns |
| `computer_players` | Everyone thinks like Yoshi | change how computer players play |
| `gentle_computers` | Computer players that leave you room | set their habits from a table |
| `tour_rivals` | Opponents and targets in Tour mode | change boards' settings |
| `wording` | Another word in every message, one menu less | change texts and menus |
| `watch` | Nothing: it prints what is asked | see the events of a turn |

## Rules

Players need at least level 5 as well as the target to win:

```lua
game.on("can_win", function(player, enough)
	return enough and player.level >= 5
end)
```

The four players start with different amounts, as a handicap:

```lua
local CASH = { 1000, 1500, 2000, 2500 }  -- players 1 to 4
game.on("start_cash", function(player, amount)
	return CASH[player.index]
end)
```

Shops cost visitors more the more they are worth:

```lua
game.on("shop_price", function(square, price)
	if square.value > 1000 then return math.min(price * 1.5, 99999) end
end)
```

A salary with a ceiling:

```lua
game.on("salary", function(player, amount)
	return math.min(amount, 3000), "Salary cap"
end)
```

## The whole match

A comeback bonus: nothing for the leader, and more the further behind a player is:

```lua
game.on("salary", function(player, amount)
	return math.min(amount + 200 * (player.rank - 1), 999999), "Comeback bonus"
end)
```

Every third turn of a player pays a double salary:

```lua
game.on("salary", function(player, amount)
	if player.turns % 3 == 0 then return math.min(amount * 2, 999999), "Third turn" end
end)
```

A bank that plays a card for whoever stops there, but only once for each player:

```lua
game.on("land", function(player, square, card)
	if square.type == "bank" and not player.memory.had_card then
		player.memory.had_card = 1
		return 128
	end
end)
```

How many shops a player owns:

```lua
local function shops(player)
	local count = 0
	for _, square in game.squares do
		if square.type == "shop" and square.owner == player.index then count += 1 end
	end
	return count
end

game.on("salary", function(player, amount)
	return math.min(amount + 50 * shops(player), 999999), "Shop count"
end)
```

## Venture cards

One card never comes up. Here card 20 stands in for card 10:

```lua
game.on("venture_card", function(player, card)
	if card == 10 then return 20 end
end)
```

A card of your own takes the place of one of the game's:

```lua
game.card(20, {
	text = "You found a purse! Take 80G for each of your levels.",
	play = function(player)
		game.give(player, 80 * player.level)
	end,
})
```

Some squares play a card, by their type:

```lua
local CARDS = { take_a_break = 15, roll_on = 105 }
game.on("land", function(player, square, card)
	if card == 0 then return CARDS[square.type] end  -- 0: the square has no card of its own
end)
```

To see what a card does, play it with the [test menu](../test-menu.md).

## Computer players

Each computer player thinks like another character, by seat:

```lua
local LIKE = { "mario", "yoshi", "princessa", "dragonlord" }
game.on("cpu_character", function(player, name)
	return LIKE[player.index]
end)
```

They buy every free shop that they can pay, and one that is dear only with cash to spare:

```lua
game.on("cpu_buy_shop", function(player, square, yes)
	return square.value < 500 or player.cash > square.value * 2
end)
```

## Words

Messages have numbers. Print the ones that hold a word, and then change just that one:

```lua
game.on("text", function(id, text)
	if text:find("Venture") then print(id, text) end
end)
```

A text can contain commands in angle brackets, such as `<turnpl>` for the player's name. Keep them, or replace only the
words around them:

```lua
game.on("text", function(id, text)
	return (text:gsub("suits", "badges"))  -- the brackets keep gsub's second answer out
end)
```

The words differ by language. A mod that looks for English words changes nothing in a French game.

## Combining

To put two recipes in one mod, write them below each other. Two handlers for the same event in one file are fine: the
second gets the first one's answer.
