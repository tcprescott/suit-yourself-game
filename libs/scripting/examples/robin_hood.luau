-- Every few turns, the player in the lead pays the one in last place.
local TURNS = 8
local AMOUNT = 150

game.on("turn_begins", function(player, turn)
	if turn % TURNS ~= 0 then return end
	local first, last = player, player
	for _, other in game.players do
		if other.net_worth > first.net_worth then first = other end
		if other.net_worth < last.net_worth then last = other end
	end
	local paid = game.pay(first, last, AMOUNT)
	print("player " .. first.index .. " paid player " .. last.index .. ": " .. paid)
end)
