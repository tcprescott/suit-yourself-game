-- Stopping at your own shop plays venture card 128, which gives gold for each shop you own.
game.on("land", function(player, square, card)
	if square.type == "shop" and square.owner == player.index then return 128 end
end)
