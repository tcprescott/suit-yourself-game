-- Three suits are enough for a salary, and every salary is doubled.
local SUITS_NEEDED = 3
local MULTIPLIER = 2

game.on("can_collect_salary", function(player, allowed)
	return player.suits >= SUITS_NEEDED
end)

game.on("salary", function(player, amount)
	return amount * MULTIPLIER, "Double pay"  -- the text names the extra line on the pay screen
end)
