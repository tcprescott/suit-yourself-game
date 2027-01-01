-- Fills its memory almost to the limit and keeps it, so the host has no room left on the next event.
local kept = {}
game.on("salary", function()
	for size = 20, 4, -1 do
		while pcall(function() kept[#kept + 1] = buffer.create(2 ^ size) end) do end
	end
	return "stop"
end)
