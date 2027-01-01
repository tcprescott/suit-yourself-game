-- A pot grows with every turn. Each venture card has a chance to win it.
local EACH_TURN = 50
local CHANCE = 6  -- one in six

game.on("turn_begins", function(player, turn)
	game.memory.pot = (game.memory.pot or 0) + EACH_TURN
end)

game.on("venture_cash", function(player, card, amount)
	if game.random(CHANCE) ~= 1 then return end
	local pot = game.memory.pot or 0
	game.memory.pot = 0
	return math.min(amount + pot, 999999)
end)
