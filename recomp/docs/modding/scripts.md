# How scripts work

[Mods](../mods.md) lists what the game asks. This page is about what happens around that.

## Questions and answers

- The game works out its own answer first. Then it asks each mod, in the order of their names, and each one sees the
  answer of the one before. To run early or late, start the name with a number: `10_salary.luau` before `20_tax.luau`.
- Return a value to change the answer. Return nothing, or `nil`, to keep it.
- A mod can handle an event more than once. The handlers run in the order in which they are written.
- Numbers are rounded down: `10.9` counts as 10.
- An answer has to be of the right kind and within the range in the list. It isn't cut to fit. If a calculation might go
  past the limits, use `math.clamp(value, low, high)`.

## A question is not an event in the match

This is the mistake that is easiest to make. "salary" means "what is this salary worth?", not "a salary was paid". The
game also asks it to draw a screen, or because a computer player is thinking ahead. The same goes for `can_win`,
`shop_price`, `stock_limit` and `can_collect_salary`.

So work out the answer from what you are told, and don't count how often you are asked:

```lua
-- Wrong: this grows each time the game asks, not on each payday.
local paid = 0
game.on("salary", function(player, amount)
	paid += 1
	return math.min(amount + 100 * paid, 999999)
end)
```

```lua
-- Right: this depends only on the player.
game.on("salary", function(player, amount)
	return amount + 100 * player.level
end)
```

These are asked once each time the thing happens: `turn_begins`, `audience_chose`, `dice`, `land`, `venture_card`, `venture_cash`, `arcade_prize`,
`arcade_setting`, `commission`, `dividend` and `goes_bankrupt`.

## Remembering things

A variable outside the handlers keeps its value between questions, but don't build a rule on that:

- it is not reset when a new match starts
- it is lost when the mod is changed, and when a saved match is continued after a restart
- going back a turn does not turn it back
- online, every player's computer runs the mod for itself. The computer players think on the host's computer only, so the
  others are asked fewer questions. Their variables then differ, and the match goes out of step

Two things are safe instead. What the game keeps: `player.turns`, `player.level`, `player.cash` and the other fields. And
the mod's memory, which belongs to the match and goes with it:

```lua
-- Counts how often each player has stopped at a shop, and pays for it.
game.on("land", function(player, square, card)
	if square.type == "shop" then player.memory.visits = (player.memory.visits or 0) + 1 end
end)

game.on("salary", function(player, amount)
	return math.min(amount + 20 * (player.memory.visits or 0), 999999), "Visits"
end)
```

It holds whole numbers, is nil until you set it, and can only be changed in `turn_begins`, `audience_chose`, `land`, `venture_cash` and the `play` of
a [card of your own](../mods.md#cards-of-your-own). For yes and no, use 1 and nil. [The whole match](../mods.md#the-whole-match) has the details. Constants and tables that never change
are fine too.

## Chance

`game.random(6)` gives a whole number from 1 to 6, and `game.random(10, 20)` one from 10 to 20. The same question in the same
turn always brings the same numbers. That is on purpose: the game asks many things more than once, and in an online match
every computer has to come to the same answer.

## Giving and taking cash

`game.give(player, 100)` gives a player cash, `game.give(player, -100)` takes it, and `game.pay(from, to, 100)` moves it between
two players. They work where memory can be changed, and never take more than a player has:

```lua
-- Every tenth turn, everybody pays the player whose turn it is.
game.on("turn_begins", function(player, turn)
	if turn % 10 ~= 0 then return end
	for _, other in game.players do game.pay(other, player, 20) end
end)
```

The [details](../mods.md#moving-cash) are in the list. To change an amount that the game pays anyway, such as a salary, answer its
event instead.

## Asking people who watch

`game.ask` puts a question to everyone whose phone is in the room without a place, and `audience_chose` brings the result a round later:
[Asking the audience](audience.md).

## What players look like before a match

`start_cash` is asked while the match is being set up. Only `player.index` means something then; the other fields can
still be those of the last match. `game.random` works there, and `game.players` and the like only from the first turn on.

## The language

Scripts are written in [Luau](https://luau.org). All of its language works, and so do these: `math`, `string`, `table`,
`utf8`, `bit32`, `buffer`, `coroutine`, `pairs`, `ipairs`, `pcall`, `tostring`, `tonumber`, `select`, `unpack`, `type`,
`typeof`, `assert`, `error` and `print`.

Taken out on purpose:

- `math.random`, `os` and everything else with chance or time in it. Two computers in an online match would get different
  answers. Use `game.random` for chance.
- `require`, `loadstring`, `io` and `debug`. Each mod is one file and stands alone. Mods can't see each other's variables.

`player` and `square` can only be read, apart from `player.memory`. `player.cash = 500` switches the mod off, and so does
a field that doesn't exist. Use `game.give` for cash.

## Limits

| What | At most |
| --- | --- |
| The script | 256 KB |
| Memory | 16 MB for each mod |
| Work for one question | 100,000 steps, where a step is a turn of a loop or a call of a function |
| Work while loading | 1,000,000 steps |
| Time for either | a quarter of a second |
| Handlers | 1000 in a mod |
| Printed lines | 20 for each question |

A normal mod never comes near them. They stop endless loops from freezing the game.

## When a mod stops

Tools > Mods says why, with the line where there is one. "Refused" means that it never started. "Switched off" means that
it failed in the game, whose own answer then counted. Saving the mod again switches it back on.

| It says | Meaning |
| --- | --- |
| `Expected ... , got ...` | A typing mistake. Often an `end`, a bracket or a quotation mark is missing, on that line or before it |
| `unknown event '...'` | The name in `game.on` is wrong. Compare it with the [list](../mods.md) |
| `must return a number`, `must return true or false`, `must return text` | The answer is of the wrong kind. `"5"` is text, `5` is a number |
| `returned a number out of range` | See the range in the list, and use `math.clamp` |
| `returned an unknown name` | A character or screen that doesn't exist. They are written like `donkey_kong` |
| `player has no field '...'` | Only the [fields in the list](../mods.md#players-and-squares) exist |
| `attempt to index userdata with '...'` | The script tried to write to `player` or `square` |
| `attempt to call a nil value` | A function that doesn't exist here, such as `math.random` |
| `attempt to perform arithmetic (...) on nil` | A value is missing. `square.owner` is nil when nobody owns the shop, and so are all shop fields on other squares |
| `no match is being played yet`, `only works during a match` | `game.players`, `game.random`, memory and the like outside a match, or outside a handler. After `left as it is` the mod is still on: only that answer was skipped |
| `memory can't be changed in this event`, `game.give can't be used in this event` | Only in `turn_begins`, `audience_chose`, `land`, `venture_cash` and a card's `play` |
| `no room left in memory` | All mods together can keep 382 numbers |
| `ran for too long` | Probably an endless loop |
| `not enough memory` | A table or text that keeps growing |
| `game.on only works while the mod is loading` | `game.on` stands inside a handler. Move it out |

## Finding out what happens

- `print(...)` shows up at the bottom of the mod editor while it is open. The example `watch` prints the events of a turn.
- The [match log](../match-log.md) writes down every payment, roll and card of a match, and what mods added to them.
- The [test menu](../test-menu.md) goes straight to a board, a square, an arcade game or a venture card, so you don't have
  to play until it comes up.
- `tools/modcheck` in this repository tries a mod without the game. It is for people who build things themselves; the
  [README](../../../tools/modcheck/README.md) explains it.
