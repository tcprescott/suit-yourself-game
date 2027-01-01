-- One district is the expensive part of town, and prices everywhere else are a little lower.
local MAIN_STREET = 1  -- the number of the district, from 1
local THERE, ELSEWHERE = 2, 0.9

game.on("shop_price", function(square, price)
	local factor = if square.district == MAIN_STREET then THERE else ELSEWHERE
	return math.clamp(price * factor, 1, 99999)
end)
