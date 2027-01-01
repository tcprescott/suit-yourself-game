-- A gift for a home costs 60 for each of the owner's levels, not 30.
game.on("plot_price", function(square, price)
	if square.building == "home" then
		return price * 2
	end
end)

-- The message that names the 30, in every language.
game.on("text", function(id, text)
	if id == 3305 then
		return (string.gsub(text, "30", "60", 1))
	end
end)
