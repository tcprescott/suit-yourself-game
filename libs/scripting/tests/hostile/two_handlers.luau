-- The first handler's answer must be dropped when the second one fails.
game.on("salary", function(player, amount) return amount + 1 end)
game.on("salary", function() error("broken") end)
