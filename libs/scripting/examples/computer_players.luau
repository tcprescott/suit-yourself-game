-- Computer players all think like Yoshi, never buy another player's shop, and buy stock in small steps.
game.on("cpu_character", function(player, name)
	return "yoshi"
end)

game.on("cpu_buy_out", function(player, square, yes)
	return false
end)

game.on("cpu_habit", function(player, name, number)
	if name == "stock_bought_at_once" then return 10 end
end)
