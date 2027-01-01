-- Computer players that leave you room: they never take over a shop, invest little, and keep their cash together.
local HABITS = {
	cash_before_investing = 1500,
	cash_kept_when_investing = 1000,
	most_invested_at_once = 100,
	stock_bought_at_once = 5,
	trade_chance = 0,
}

game.on("cpu_habit", function(player, name, number)
	return HABITS[name]  -- nil, which keeps the game's number, for a habit that isn't in the list
end)

game.on("cpu_buy_out", function(player, square, yes)
	return false
end)
