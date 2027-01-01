# Your first mod

We'll make salaries bigger, watch the change arrive in a running match, and then break the mod on purpose to see what
happens.

## 1. Make the file

1. Start the game, press F10 for the menu bar, and choose Tools > Mod editor.
2. Press New, call it `bigger_salary`, start from nothing, and create it.
3. Replace what is there with this:

```lua
-- Everyone gets 500 more on payday.
game.on("salary", function(player, amount)
	return amount + 500, "Pay rise"
end)
```

4. Press Save (Ctrl+S).

That is a whole mod. You can do the same without the editor: save the text as `bigger_salary.luau` in the `mods` folder.
Tools > Mods shows where that folder is.

## 2. What it says

- `game.on("salary", ...)`: call this when the game works out a salary. "salary" is an *event*. [Mods](../mods.md) lists
  them all.
- `function(player, amount)`: what the game tells you. The last value is always what the game itself decided.
- `return amount + 500`: your answer, which the game uses instead. If you return nothing, the game's own answer stays.
- `"Pay rise"`: only for salaries. It names the line on the pay screen.
- `--` starts a note for people. The game skips it.

## 3. See it work

Start a Free Play match and bring four suits to the bank. The pay screen has a "Pay rise" line with 500.

To look inside without playing that far, add a line with `print`. What it prints appears at the bottom of the mod editor
while that is open:

```lua
game.on("dice", function(player, kind, number)
	print("player", player.index, "rolled", number, "and has", player.cash)
end)
```

## 4. Change it while you play

Leave the match open, change 500 to 2000 and save. The next salary is 2000 higher. There is no need to restart anything.

## 5. Break it

Change `return` to `retrun` and save. The line turns red and the editor says what is wrong. The game goes on with the last
version that worked, so a typing mistake never ruins a match.

Now try a mistake that the editor can't see:

```
return "lots"
```

This loads, because it's correct Luau. When the next salary is due, the game can't use the answer, so it switches the mod
off and pays the normal salary. Tools > Mods then says "must return a number". Mend it and save, and it's on again.

## 6. Use what the game tells you

`player` and `square` have fields: `player.level`, `player.cash`, `square.type` and more. With `if`, a mod acts only
sometimes:

```lua
-- A pay rise for beginners only.
game.on("salary", function(player, amount)
	if player.level <= 2 then
		return amount + 500, "Pay rise"
	end
end)
```

From level 3 this returns nothing, and the game's own salary stays.

## Where to go next

- New in the mod editor can start from an example. Read a few: each is short and does one thing.
- [Recipes](recipes.md) has pieces to copy.
- [How scripts work](scripts.md) explains the rules that all scripts follow.
- Luau is Lua with some additions. [Luau's own tutorial](https://luau.org/getting-started) teaches the language, and
  most Lua guides apply too.
