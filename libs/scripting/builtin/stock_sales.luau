-- Computer players sell stock to lower a rival's net worth however much of it the rival holds, not only from 99 on.
game.on("cpu_habit", function(player, name, number)
	if name == "rival_stock_noticed" then
		return 1
	end
end)
