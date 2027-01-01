-- Once a round, people who watch with their phones vote on what happens to everybody. Each choice treats all players the same.
local GIFT = 100

local function ask()
	game.ask("gift", "What does everybody get?", {`{GIFT}G each`, "A venture card each", "One player pays another", "Nothing"})
end

game.on("turn_begins", function(player, turn)
	if turn == 1 then ask() end
end)

game.on("audience_chose", function(question, choice, votes)
	if question ~= "gift" then return end
	if votes > 0 and choice == 1 then
		for _, player in game.players do game.give(player, GIFT) end
	elseif votes > 0 and choice == 2 then
		for _, player in game.players do game.give_card(player, game.random(128)) end
	elseif votes > 0 and choice == 3 and #game.players > 1 then
		-- Two players by chance, so that the audience can't pick on anybody.
		local players = game.players
		local from = game.random(#players)
		local to = (from + game.random(#players - 1) - 1) % #players + 1
		game.pay(players[from], players[to], GIFT)
	end
	ask()
end)
