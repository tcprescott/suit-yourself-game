# Modding guide

A mod changes Fortune Street without touching the game itself: put a file in a folder, and it counts. You need no
compiler, and nothing to patch. If you can edit a text file, you can make one.

| I want to | Read |
| --- | --- |
| make my first mod, in about ten minutes | [Your first mod](first-mod.md) |
| know everything that a mod can change | [Mods](../mods.md), the list of events |
| copy something that works | [Recipes](recipes.md), and the [examples](../../../libs/scripting/examples) |
| have an AI assistant write it | [Making a mod with an AI assistant](ai-assistant.md) |
| understand how scripts run, and why mine stopped | [How scripts work](scripts.md) |
| let people who watch vote with their phones | [Asking the audience](audience.md) |
| replace music, backgrounds, characters or boards | [Replacing files](files.md) |
| give my mod to others, or play it online | [Sharing a mod](sharing.md) |

## What kind of change is it?

| Change | How |
| --- | --- |
| Rules: salaries, dice, shop prices, dividends, venture cards, winning, going bankrupt | A script |
| How computer players think | A script |
| Words on the screen, targets, opponents in Tour mode, skipping a menu | A script |
| Music, backgrounds, character models | [Files](files.md) in a mod's folder |
| A new board | No mod: the [board editor](../board-editor.md), or a [community board](../custom-boards.md) |
| Sharper graphics | No mod: a [texture pack](../texture-packs.md) |
| Fixed settings for a match among friends | No mod: a [tournament preset](../tournaments.md), which can bring script mods along |

## What mods can't do yet

A script answers the game's questions. It can't start anything by itself, so these don't work today:

- give or take shops, stock or suits, or move a player. Cash moves when a turn begins, after a vote, when a player stops on a square, and with a
  venture card
- know the time, or who is a computer player
- show a message, a picture or a menu of its own, apart from a [question to the audience](audience.md)
- add a character, a square type or an arcade game. Venture cards can get new words and effects, but not more than 128 or new
  pictures

A script also can't open files or use the internet. That one is on purpose: you can try a stranger's script mod without
worrying about your computer.

There are no mods in C++ or with patches for the game's own code. Codes and patches for the Wii version, such as Gecko
codes, don't work here.
