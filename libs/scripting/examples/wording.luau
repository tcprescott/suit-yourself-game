-- Replaces a word in every message, and leaves out the choice of rules (the last one used stays).
game.on("text", function(id, text)
	return (text:gsub("Venture Card", "Lucky Card"))
end)

game.on("open_screen", function(from, to)
	if to == "rule_select" then return "top_menu" end
end)
