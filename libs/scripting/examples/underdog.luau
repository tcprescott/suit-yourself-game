-- Players who are worth little get a higher salary, with a line of its own on the pay screen.
local WORTH_LITTLE = 5000
local HELP = 500

game.on("salary", function(player, amount)
	if player.net_worth < WORTH_LITTLE then return amount + HELP, "Underdog bonus" end
end)
