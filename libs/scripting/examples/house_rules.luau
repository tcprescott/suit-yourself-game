-- A quicker, richer game: more cash at the start, low dice count as 3, and shops cost visitors a quarter more.
game.on("start_cash", function(player, cash)
	return cash * 2
end)

game.on("dice", function(player, kind, number)
	if kind == "move" then return math.max(number, 3) end
end)

game.on("shop_price", function(square, price)
	return price * 1.25
end)
