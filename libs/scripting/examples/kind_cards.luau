-- Venture cards never cost the player who drew them any cash, and arcade games never do either.
-- When a card makes them pay other players, those players still get the money.
game.on("venture_cash", function(player, card, amount)
	return math.max(amount, 0)
end)

game.on("arcade_prize", function(player, name, amount)
	if name == "cash" then return math.max(amount, 0) end
end)
