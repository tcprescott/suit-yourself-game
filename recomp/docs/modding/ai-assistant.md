# Making a mod with an AI assistant

You can describe a rule in your own words and let an assistant such as Claude, ChatGPT or Gemini write the script. It has
never seen this game's mods, so it needs [these instructions](ai-instructions.md) first. Without them it tends to invent
functions that don't exist.

## In a chat

1. Open [`ai-instructions.md`](ai-instructions.md), and copy all of it into a new chat, or attach the file.
2. Say what you want, for example:
   > Make a mod where the bank pays a bonus of 200 gold for each suit card a player has, but only after turn 10.
3. In the game, press F10 and choose Tools > Mod editor. Press New, paste the script over what is there, and save.
4. If the editor or Tools > Mods shows a mistake, copy the message into the chat. That is usually all the assistant needs.

## With an assistant that works on your computer

Let a program such as Claude Code or Codex work in your `mods` folder, and give it `ai-instructions.md` there or as a link.
The running game picks up each version within a second after it is saved. Assistants that can build this repository's
[`tools/modcheck`](../../../tools/modcheck/README.md) can also try a mod without the game.

## Getting a good result

- **Say when, who and how much.** "Rich players pay more" leaves the assistant guessing. "Players worth more than 10,000
  get half the salary" doesn't.
- **Ask for one rule at a time**, and try it before you add the next.
- **Ask whether it can be done at all.** The instructions tell the assistant what mods can't do. If it says so, that is
  probably right. If it offers something close, ask what differs.
- **Try it in a match.** A script can load without a mistake and still do something other than you meant. The
  [test menu](../test-menu.md) gets you to the right square or card quickly.
- **Read it once.** The scripts are short, and you're the one who shares it. Never paste in files or texts from the disc.
