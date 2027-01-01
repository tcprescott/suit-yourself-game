-- Nobody buys more than 10 stocks at once, and dividends are three times as high.
local MOST = 10

game.on("stock_limit", function(player, district, number)
	return math.min(number, MOST)
end)

game.on("cpu_buy_stock", function(player, district, number)
	return math.min(number, MOST)
end)

game.on("dividend", function(player, district, payment, amount)
	return math.min(amount * 3, 999999)
end)
