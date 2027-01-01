-- Three venture cards of our own, in place of the game's cards 5, 6 and 7.
local GIFT = 50
local PRIZE = 200

game.card(5, {
	text = "It's your birthday! Everybody gives you " .. GIFT .. "G!",
	play = function(player)
		for _, other in game.players do
			game.pay(other, player, GIFT)
		end
	end,
})

game.card(6, {
	text = "Heads or tails? You win or lose " .. PRIZE .. "G!",
	play = function(player)
		game.give(player, if game.random(2) == 1 then PRIZE else -PRIZE)
	end,
})

game.card(7, {
	text = "The richest player gives you a tenth of their ready cash!",
	play = function(player)
		local richest = player
		for _, other in game.players do
			if other.cash > richest.cash then richest = other end
		end
		game.pay(richest, player, richest.cash / 10)
	end,
})
