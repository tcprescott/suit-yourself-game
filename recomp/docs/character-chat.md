# Character chat

The characters don't talk to each other during a match. In the original they do: after a roll, a purchase or a
promotion, somebody has something to say about it, and the match waits meanwhile.

Options > Match > Chat speed in the main menu brings that back: Normal, Fast or No chat. It counts from the next remark on,
also in a match that is being played. Options > Character chat in the menu bar is the same setting, and so is
`characters = "none"` under `[chat]` in `Config.toml`.

- It is one setting for all saves. The original keeps one in each save, and that no longer counts.
- What the game itself tells you stays: messages, questions, and the answers to an offer.
- In an online match, everybody has what the host chose. In a replay, it is as it was in the match.
- A tournament preset can fix it with `chat: none`, `normal` or `fast`, added to the file by hand. Otherwise each player
  has their own.

## How it is made

- `runtime/src/hle/fs_chatter.cpp`: the original's rules already skip each remark when the chat speed is "No chat". This
  puts the player's choice there, and makes the game's own options show and change it.
- The match must be the same on every computer online, because closing a remark is a decision that travels. So the host
  sends the choice with the match, unless it is Normal, which versions from before this setting always play.
- `tools/testloop` sets it to Normal, so that its matches are like the original's. `online.py --chat none` tries a host
  and guests with different choices.
