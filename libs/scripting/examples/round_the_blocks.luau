-- A richer Round the Blocks: lucky sevens come up more often and give twice as much. The game shows both.
local SETTINGS = {
	round_the_blocks_sevens_percent = 5,
	round_the_blocks_cash_percent = 25,
}

game.on("arcade_setting", function(player, name, number)
	if name == "round_the_blocks_sevens" then return number * 2 end  -- number is 500 x the player's level
	return SETTINGS[name]  -- nil, which keeps the game's number, for a setting that isn't in the list
end)
