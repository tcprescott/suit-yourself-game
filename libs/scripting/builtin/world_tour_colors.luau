-- Custom Street World Tour's colors: six of the game's 16 colors look different, and characters get other ones.
local COLORS = {
	navy = "#BA8AEA",     -- lavender
	amber = "#3EB7B3",    -- teal
	brown = "#EEB8A7",    -- apricot
	violet = "#EF2D84",   -- fuchsia
	purple = "#78288C",   -- the original has two shades of it
	crimson = "#8A0025",  -- wine
}

-- The four colors that each character can get in a match, the favorite first.
local CHARACTERS = {
	mario = { "red", "blue", "yellow", "white" },
	luigi = { "green", "blue", "dark_green", "lime" },
	peach = { "pink", "violet", "yellow", "amber" },
	yoshi = { "green", "lime", "orange", "red" },
	bowser = { "yellow", "dark_green", "red", "green" },
	toad = { "red", "blue", "white", "yellow" },
	donkey_kong = { "crimson", "red", "yellow", "brown" },
	wario = { "yellow", "purple", "dark_green", "white" },
	waluigi = { "purple", "navy", "orange", "blue" },
	daisy = { "yellow", "orange", "amber", "brown" },
	birdo = { "violet", "navy", "pink", "red" },
	diddy_kong = { "red", "yellow", "brown", "white" },
	bowser_jr = { "lime", "yellow", "crimson", "red" },
	slime = { "blue", "light_blue", "red", "orange" },
	princessa = { "crimson", "violet", "white", "red" },
	kiryl = { "green", "blue", "lime", "yellow" },
	yangus = { "lime", "amber", "blue", "red" },
	angelo = { "crimson", "white", "purple", "red" },
	platypunk = { "white", "blue", "orange", "yellow" },
	bianca = { "amber", "orange", "yellow", "dark_green" },
	alena = { "yellow", "orange", "blue", "red" },
	carver = { "lime", "orange", "pink", "brown" },
	jessica = { "crimson", "navy", "red", "orange" },
	dragonlord = { "navy", "purple", "blue", "crimson" },
	stella = { "orange", "yellow", "violet", "pink" },
	patty = { "orange", "blue", "crimson", "white" },
}

game.on("color", function(name, color)
	return COLORS[name]
end)

game.on("character_color", function(character, place, name)
	local colors = CHARACTERS[character]
	return colors and colors[place]
end)
