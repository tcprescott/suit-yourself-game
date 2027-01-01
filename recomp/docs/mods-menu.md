# The Mods menu

Suit Yourself > Mods in the main menu lists every [mod](mods.md) with a switch, so that you see at a glance what is on.

- **Tabs** show all mods, or only those for rules, computer players or looks, or the ones that you added. The number on a tab says how
  many of them are on.
- **On the right** is what the selected mod does. For a [built-in one](built-in-mods.md) that is what the original does and what the
  mod changes. For your own it is the comment that its script begins with, and why it doesn't work if it doesn't. Its switch is red then.
- **Edit this mod**, beside one of yours, opens it in the [mod editor](mod-editor.md).
- **Turn all off** asks once more before it does.

| | Keys and controller | Mouse |
| --- | --- | --- |
| Choose a mod | up and down | point at it |
| Turn it on or off | OK | click it, or the switch of one of yours |
| Edit one of yours | right, then OK | click the button |
| Another tab | left and right, or the buttons for "Next tab" | click it |
| The two buttons below | down, past the last mod | click one |

Tools > Mods in the menu bar has the same mods in the same groups.

To give your mod a description, begin its script with a comment. Everything up to the first line that isn't one counts:

```lua
-- Three suits are enough for a salary, and every salary is doubled.
game.on("salary", function(player, amount)
	return amount * 2
end)
```

## How it is made

- `runtime/src/hle/fs_mods_menu.cpp`: what the panel says and does. The panel itself is a [list with details](list-panels.md).
- `runtime/include/fs_mod_about.h`: finds the comment in a script. `tests/unit/mod_about.cpp` tries it.
- `tests/mods_menu.sh`: runs the panel without the game, with keys and the mouse, and draws pictures of it.
