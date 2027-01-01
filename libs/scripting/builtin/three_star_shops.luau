-- Three-star shops cost and are worth 500, not 1000, and start with a price of 100, not 200.
local SETTINGS = {
	three_star_shop_value = 500,
	three_star_shop_price = 100,
}

game.on("building_setting", function(name, number)
	return SETTINGS[name]
end)
