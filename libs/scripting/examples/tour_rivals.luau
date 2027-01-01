-- Tour mode against a team of your choice, and targets a fifth lower.
local RIVALS = { "slime", "healslime", "dragonlord" }

game.on("board_opponent", function(board, rules, seat, name)
	return RIVALS[seat]
end)

game.on("board_target", function(board, rules, target)
	return math.max(target * 0.8, 1000)
end)
