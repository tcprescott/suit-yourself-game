game.on("salary", function() local f = coroutine.wrap(function() while true do pcall(function() while true do end end) end end) while true do pcall(f) end end)
