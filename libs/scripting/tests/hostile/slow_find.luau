game.on("salary", function() local s = string.rep("a", 1000000) while true do string.find(s, "b", 1, true) end end)
