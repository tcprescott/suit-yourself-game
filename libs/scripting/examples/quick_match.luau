-- A match that ends in time: from their 30th turn on, whoever reaches the bank first wins, target or not.
local LAST_TURN = 30

game.on("can_win", function(player, enough)
	return enough or player.turns >= LAST_TURN
end)
