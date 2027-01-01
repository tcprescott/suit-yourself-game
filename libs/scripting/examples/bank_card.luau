-- Stopping at the bank plays a venture card, a different one at each level.
local CARDS = {
	15,   -- roll the die for 50 times that in gold
	17,   -- half your salary
	105,  -- roll the die for 40 times that and your level
	128,  -- gold for each shop you own
}

game.on("land", function(player, square, card)
	if card == 0 and square.type == "bank" then
		return CARDS[(player.level - 1) % #CARDS + 1]
	end
end)
