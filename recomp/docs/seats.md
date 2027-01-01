# Leaving your seat, and conceding

Two things in the turn menu, under Other:

- "Out for lunch" lets the computer play for you until you come back. This is the original's own. On a phone,
  "I'm back" gives you the seat again, in your own turn at its next turn menu.
- "Concede" gives the match up. After a question, the computer plays your seat to the end so that the others keep a
  normal match, and you come last whatever happens. The match ends at once when only one player who did not concede is
  left, or no person.

Game > Players in the menu bar (F10) does the same for any seat and at any moment, also in the middle of your own turn or
during somebody else's. What you had open and can be cancelled is cancelled, and the computer decides anew. An answer that
is due right then, such as a bid or whether to buy a shop, is the computer's. In your own turn you get the seat back at
the next turn menu.

A quick save does not remember that somebody conceded, and neither does the file of a [saved match](saved-matches.md).

## Trade offers

Trade offers work as in the original. Two settings can limit how often players ask each other, and both are off at first.

**A limit for each turn.** With Options > Match > Trade offers at one, a player can offer the same player only one trade in a
turn, so that nobody can ask over and over. Buying a shop, selling one and swapping shops all count; the other player's own
proposal in return does not. After that the game says that no more offers to that player are possible, instead of asking whether to make the offer. The Players window sets the number, or
no limit; it is `offers_per_turn` under `[trades]` in `Config.toml`, with 0 for no limit. Everybody in a match has to use
the same number, so a [tournament preset](tournaments.md) carries it. The match log has it, and a replay uses the number
of its match.

**Patient computers.** Computer players, and the computer in a player's seat, then wait five of their turns before they offer the
same person another trade. Options > Match and the Players window switch that on; `turns_between_offers` under
`[computer_players]` in `Config.toml` takes another number.

## How it is made

- `runtime/src/hle/fs_seats.cpp`: who plays each seat, conceding, and the wait between trade offers. "Quick save"
  for matches with friends goes into the same menu as "Concede" here. Code that needs
  the computer to decide for somebody, such as a move timer, uses `runtime/include/fs_seats.h`: `DecideOnce` for one answer, `FinishTurn` for the rest of a turn.
- `runtime/src/hle/fs_trades.cpp`: the limit on trade offers. A decision from another machine can't get past it.
- While somebody chooses, such as whether to buy a shop, a button opens their card in the corner. The original ignores
  a computer player's request to switch that button off again. So `CloseShortcut` does it when a seat goes to the
  computer for good in the middle of such a choice. Before that, the panel in the corner flickered between the list of
  players and a card for the rest of an online match (`tools/testloop/online.py --leave guest1 --buying`).
