-- People who join with a phone are put in a random team, and the team votes on everything it does.
local TEAMS = 4  -- 1 to 4, at most: two at first, and more as more people come. The computer plays the other places
local SECONDS = 10  -- 3 to 60: how long the others can vote after the first vote

game.team_vote(TEAMS, SECONDS)
