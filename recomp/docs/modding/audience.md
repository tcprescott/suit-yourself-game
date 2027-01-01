# Asking the audience

Everyone whose phone is in the room without [a place](../party-mode.md) is the audience. A mod can ask them a question, count their
votes, and do something with the result. Suit Yourself itself never asks them anything: what happens is up to the mod.

```lua
-- Every eighth turn the audience picks who gets a venture card.
game.on("turn_begins", function(player, turn)
	if turn % 8 == 1 then game.ask("card", "Who gets a venture card?", game.players) end
end)

game.on("audience_chose", function(question, choice, votes)
	if question == "card" and votes > 0 then game.give_card(choice, game.random(128)) end
end)
```

## Asking

`game.ask(name, text, choices, turns)` shows the question on the phones of the audience, and on the big screen if anyone is there to vote.

| | |
| --- | --- |
| `name` | a word of your own, up to 24 letters, so that you know the question again when the result comes |
| `text` | the question, up to 100 letters |
| `choices` | a list of 2 to 4. Each is a text of up to 32 letters, or a player. `game.players` works as it is, as long as two are left |
| `turns` | how many turns the audience has, 1 to 40. Without it, a round: as many as there are players left |

- It works in the places where [memory](../mods.md#the-whole-match) can be changed: `turn_begins`, `audience_chose`, `land`,
  `venture_cash`, and the `play` of a card.
- One question at a time, for all mods together. While one is open, `game.ask` does nothing and returns false. So ask again
  later, or in `audience_chose`.
- The question takes up to 70 of the 382 numbers that all mods can remember. If they don't fit, it returns false too.
- Lengths count bytes: a letter with an accent takes two.

The match goes on while people vote. Nobody waits for them.

## The result

`audience_chose(question, choice, votes)` comes once the time is up, when a turn begins. There is nothing to answer.

- `choice` is the number of the choice, from 1, or the player, if that choice was one.
- `votes` is how many votes it had. If two choices have the same number, chance picks one of them.
- **If nobody voted, `votes` is 0** and `choice` is picked by chance. That also happens when nobody is watching, so decide what your mod
  does then. Most should do nothing.
- Players who went bankrupt meanwhile can't win a vote.

## What it can do

Anything that is allowed where memory can be changed:

- `game.give(player, amount)` and `game.pay(from, to, amount)` [move cash](../mods.md#moving-cash).
- `game.give_card(player, card)` plays venture card 1 to 128 for that player where they stop next, on their own turn. It returns false if they
  have one waiting already, or if the card needs districts and the match has Easy Rules. It counts towards the four cards a turn that `land` has, and a card that `land` answers goes first.
- Memory can hold the result for a rule: remember the choice, and answer `salary` or `dice` by it until the next vote.

Who it hits is your choice:

```lua
-- Should the richest player pay the poorest?
game.on("turn_begins", function(player, turn)
	if turn == 1 then game.ask("share", "Should the leader pay the last 200G?", {"Yes", "No"}) end
end)

game.on("audience_chose", function(question, choice, votes)
	if question ~= "share" or votes == 0 or choice == 2 then return end
	local players = game.players
	table.sort(players, function(a, b) return a.net_worth > b.net_worth end)
	game.pay(players[1], players[#players], 200)
	-- players[game.random(#players)] would be somebody by chance.
end)
```

An audience can gang up on somebody. Votes about everybody, or about a player drawn after the vote, can't be used for that. The example
[`audience_gift`](../../../libs/scripting/examples/audience_gift.luau) works like that: what it asks treats all players the same.

## Good to know

- Each phone has one vote and can change it until the time is up. If it leaves or takes a place, its vote is gone.
- A room takes up to 250 phones, with and without a place. On a room server from before 0.3.0 it is eight.
- **Online**, only the phones in the host's room vote. The host's game tells the others the result, so the match stays the same everywhere.
- A quick save keeps the question but not the votes: people vote again. Going back a turn takes back the question too, if it was asked in that turn.
- The [match log](../match-log.md) has the votes, and a replay uses them again.
- To try a mod without an audience, open the room with "With friends" and the page in a browser on the same computer. The checker,
  [`tools/modcheck`](../../../tools/modcheck), answers questions with made-up votes.
- Tested in the running game on Linux with simulated phones, also online and with quick saves. No real phone has been tried.

## How it is made

- `runtime/src/hle/fs_audience.cpp`: the open question is kept in the memory of mods, under numbers that no mod can use. So quick saves,
  going back and online repairs bring it along. `fs_audience_vote.cpp` packs it and finds the winner; `tests/unit/audience_vote.cpp` tests that.
- `runtime/src/hle/fs_party.cpp` shows the question to the phones without a place as `poll`, and takes their `vote`.
- Online, the match waits before a result until the host's count has arrived (`fs_online_match.cpp`).
- `tests/phone_teams.sh` plays votes with real pages and the example mod.
