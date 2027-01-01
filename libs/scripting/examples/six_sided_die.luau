-- The die has six sides, also on boards where it has more: a 7 counts as 1, and an 8 as 2, so those come up more often.
game.on("dice", function(player, kind, number)
	if kind == "move" and number > 6 then return number - 6 end
end)
