-- Nobody goes bankrupt in their first 15 turns. The rest of their debt is let go, and they play on with no cash.
local SAFE_TURNS = 15

game.on("goes_bankrupt", function(player, yes)
	if player.turns <= SAFE_TURNS then return false end
end)
