game.on("salary", function() local a = string.rep("a", 2000000) local b, c = a .. "b", a .. "c" local t = table.create(90000, b) for i = 1, 45000 do t[i * 2] = c end table.sort(t) return 1 end)
