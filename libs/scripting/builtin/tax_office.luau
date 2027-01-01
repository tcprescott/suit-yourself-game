-- Visitors of a tax office pay 5% of their net worth, not 10%. What the owner gets back stays 5%.
game.on("plot_price", function(square, price)
	if square.building == "tax_office" and price > 0 then
		return price // 2
	end
end)

-- The two messages that name the percentage. It is written with digits in every language.
game.on("text", function(id, text)
	if id == 3295 or id == 3370 then
		return (string.gsub(text, "10", "5", 1))
	end
end)
