-- Adds 50 gold per level on top of whatever the salary already is.
game.on("salary", function(player, amount)
	return amount + 50 * player.level
end)
