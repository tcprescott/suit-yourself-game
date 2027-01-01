-- Every venture card also gives 100 gold, and arcade games pay double.
game.on("venture_cash", function(player, card, amount)
	return amount + 100
end)

game.on("arcade_prize", function(player, name, amount)
	if name == "cash" then return amount * 2 end
end)
