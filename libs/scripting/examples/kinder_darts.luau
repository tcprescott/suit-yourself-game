-- Dart of Gold without Bowser and with two more treasure chests. The prize at the Slurpodrome is twice as high.
game.on("arcade_setting", function(player, name, number)
	if name == "dart_of_gold_bowser_fields" then return 0 end
	if name == "dart_of_gold_treasure_fields" then return number + 2 end
	if name == "slurpodrome_prize_per_level" then return number * 2 end
end)
