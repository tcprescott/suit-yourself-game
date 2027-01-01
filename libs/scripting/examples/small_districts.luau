-- In a district of three shops, only owning all three pays off as before. With two, prices rise by half, not to double,
-- and less can be invested until all three are yours.
local MOST_INVESTMENT = { 150, 225 }

game.on("district_bonus", function(name, shops, owned, percent)
	if shops ~= 3 then return end
	if name == "price" and owned == 2 then return 150 end
	if name == "investment" then return MOST_INVESTMENT[owned] end
end)
