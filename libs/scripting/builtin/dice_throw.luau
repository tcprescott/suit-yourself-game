-- The die is thrown straight and turns slowly. It only looks different: the roll is the same.
local LOOKS = {
	dice_straight = 1,
	dice_spin = 200,
}

game.on("look", function(name, number)
	return LOOKS[name]
end)
