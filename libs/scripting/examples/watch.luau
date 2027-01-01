-- Changes nothing. Prints what the game asks, at the bottom of the mod editor. Copy lines from here into your own mods.
game.on("turn_begins", function(player, turn)
	print("turn", turn, "player", player.index, "rank", player.rank, "of", #game.players)
end)

game.on("dice", function(player, kind, number)
	print("player", player.index, "rolls", number, kind)
end)

game.on("land", function(player, square, card)
	print("player", player.index, "stops on square", square.index, square.type, "owner", square.owner)
end)

game.on("salary", function(player, amount)
	print("player", player.index, "level", player.level, "suits", player.suits, "salary", amount)
end)

game.on("venture_card", function(player, card)
	print("player", player.index, "draws venture card", card)
end)
