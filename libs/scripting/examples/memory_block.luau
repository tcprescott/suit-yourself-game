-- A riskier Memory Block: one Bowser, and all blocks the same size. So everybody has a 1 in 6 chance to lose.
local SETTINGS = {
	memory_block_bowsers = 1,
	memory_block_cards = 1,
	memory_block_stocks = 1,
	memory_block_shop_values = 1,  -- the two blocks that are left hold cash
	memory_block_hint = 0,         -- 1: Bowser is in small blocks, the prizes in large ones
}

game.on("arcade_setting", function(player, name, number)
	return SETTINGS[name]  -- nil, which keeps the game's number, for a setting that isn't in the list
end)
