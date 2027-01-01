-- Every twelve turns another district, drawn by chance, has a festival: its shops pay double dividends.
local TURNS = 12
local TIMES = 2

game.on("turn_begins", function(player, turn)
	local districts = #game.stock_prices
	if turn % TURNS == 1 and districts > 0 then game.memory.district = game.random(districts) end
end)

game.on("dividend", function(player, district, payment, amount)
	if district == game.memory.district then return math.min(amount * TIMES, 999999) end
end)
