# Chaos vote

With this [built-in mod](built-in-mods.md), everyone who joins with a phone gets into a random team, and each team votes on everything
it does: where to stop, what to buy, how much stock. It's off until you turn it on in Suit Yourself > Mods.

1. Turn on "Chaos vote", then choose "With friends" in the main menu and have everyone scan the code.
2. Each person types a name and taps "Join a team". The game puts them in the team with the fewest people, by chance if there are several.
   At first there are two teams, "Team 1" and "Team 2". Once every team has two people, the next person starts another one, up to four.
   Anyone can give theirs another name with "Change".
3. Set up the match as usual. The computer plays the places without a team, and no team is added once the match runs.

## Voting

- When the game asks a team something, everyone in it gets the question and taps what they want. The phones show how many want what, and
  everyone can change their mind.
- The team's first vote starts a clock of 10 seconds. When it ends, or when everyone has voted, the most votes win. If choices are level, chance decides.
- Nobody has to vote, and before the first vote the match waits, as it does for any player. So nothing happens without the team.
- For an amount, such as how much stock to buy, the middle one of the amounts counts. One person alone can't pull it far.
- Where there is only one button, such as "Continue" or "Bid" in an auction, one tap is enough. In arcade games everyone presses at once,
  and the game takes every press.
- A phone that goes away doesn't count, and nobody waits for it. When it is back, it is in its team again.
- A team of one person just plays.

## Who can join

- People can also join during the match, with the QR code (C). A line on the big screen says who joins which team.
- A room takes up to 250 phones, so four teams of more than 60. On a room server from before 0.3.0 it is eight.
- With more than 16 phones in the room, those who come then get the page's own drawings and not the game's pictures, which would take too long to send.
- Names of people can be the same, unlike those of teams.
- Places that somebody at the computer took stay theirs, also when teams vote.
- You can turn the mod on and off during a match. People keep their places. Without it, they take turns or decide as
  [teams of two](party-mode.md#two-people-on-one-place) do.

## Good to know

- It changes who decides, not the rules. To the game a team is one player.
- In an online match the host's mods count for everyone: each player's own phones form the teams there. The time limit for a turn goes on while a team votes.
- The match log and replays have what the team decided, not the single votes.
- A team can't end the match for everybody: "Abandon game", "Quick save" and "Concede" under "Other" are off on the phones while teams vote. Whoever is at the
  computer can choose them with the keyboard or a controller, in their own turn or, if only phones play, in the turn of the first place.
- Tested in the running game on Linux with about 100 simulated phones, and with 250 without the game. No real phone has been tried.

## In a mod of your own

`game.team_vote(teams, seconds)` at the top level of a script turns it on while that mod is on, with at most 1 to 4 teams and 3 to 60 seconds after the
first vote. Without numbers it is 2 and 10. With one team everybody plays against the computer. If several mods use it, the last one by
name counts.

```lua
-- Everyone in one team against the computer, with more time.
game.team_vote(1, 20)
```

## How it is made

- `libs/scripting/builtin/chaos_vote.luau`: the mod, which is that one line. `Host::teamVote` has the numbers.
- `runtime/src/hle/fs_party.cpp`: `Teams` says who can get in where, and `CountTeam` turns votes into the answer. `party/team.h` in `libs/party`
  has the counting, the choice of a team and how many there are, with tests.
- What many phones are told at the same time leaves the game once, and the room server hands it out: `Connection::tell`, and "Many phones" in
  [the protocol](../../libs/netplay/docs/PROTOCOL.md).
- The page gets `vote` with a question, `votes` while people vote, and `decided` with the result.
- `tests/phone_teams.sh` plays it with real pages, and `tests/phone_crowd.mjs` with 250 phones from one network.
