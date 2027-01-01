-- Memory Block: one Bowser, and all blocks the same size, so the size gives nothing away.
local SETTINGS = {
	memory_block_bowsers = 1,
	memory_block_cards = 1,
	memory_block_stocks = 1,
	memory_block_shop_values = 1,  -- the two blocks that are left hold cash
	memory_block_hint = 0,
}

game.on("arcade_setting", function(player, name, number)
	return SETTINGS[name]
end)
