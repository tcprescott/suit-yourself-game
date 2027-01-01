-- The match stays close: whoever leads gets a smaller salary, and whoever is last a bigger one.
local LEADER, LAST = 0.75, 1.5

game.on("salary", function(player, amount)
	if player.rank == 1 then return amount * LEADER, "Leader's share" end
	if player.rank == #game.players then return math.min(amount * LAST, 999999), "Catching up" end
end)
