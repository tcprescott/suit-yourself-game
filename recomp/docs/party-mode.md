# Playing from phones

Up to four people play a local match with their phones. The big screen shows the game; each phone shows its player's own
cash, net worth, suits, shops and stocks, and when the match waits for that player, the choices themselves. A phone takes
the place of a controller, so any mix of phones, keyboard and game controllers works. So far this has only been tested with simulated phones.

1. In the main menu, choose "With friends" at the bottom (F, or Y on a controller).
2. Everyone takes one of the four places. With a phone: scan the QR code, or open the address and type the code, then type
   a name and choose a place. At the computer: press Enter, or A on a game controller, or click on a free place. A click
   on a place at the computer frees it again, and Back on a controller gives up its place. Choosing a phone's place
   removes that phone, after a question.
   The same address also works in the browser of a computer or tablet: in a wide window what you own is on the left and the
   question on the right.
3. "Continue" goes on to the rules, the characters and the board. The computer plays the empty places.

The first place belongs to whoever opened the screen, until a phone takes it. If the first phone has a place, its "Set up
a match" also leads to a form with the board, target, rules and characters, and "Start the match" starts it with
everyone who has a place; people at the computer get a character at random then.

Without phones the screen works the same, also when the server can't be reached; the room closes when the match is set up.
People who share the keyboard take turns at it. Each game controller plays only for its own place; one without a place
does what the keyboard does, and the keyboard plays for one that was unplugged.

## Two people on one place

Two people with a phone each can share a place as a team. To the game they are one player, with one character and one total.

1. The first person takes a place as usual. The second one types a name and taps "Team up with" and the first one's name, before the match or during it.
2. The second person's phone asks for a team name, which the game then shows everywhere, and how the team decides:
   - **Take turns:** one person decides for a whole turn, the other one in the next. A line on the big screen says who it is.
   - **First tap counts:** both get every question, and the first answer counts.
   - **Captain and helper:** the same person always decides. The captain can hand that over.
3. Both can change this later with "Change" beside "Your team". It counts from the team's next turn.

- Whoever doesn't decide gets the same question and can suggest an answer, which shows on the other phone. Screens that
  need quick or repeated presses, such as the arcade games, have no suggestions.
- If the phone of the one who decides goes away, the other one decides until it is back. The keyboard only plays when both are gone.
- Without a team name, the team is called like its first person.
- The player list shows a 2 behind the small phone of a team. Removing the place removes both phones.
- A team is two people, unless a mod has [teams vote](chaos-vote.md). The room takes up to 250 phones, and those without a place are the audience.
- Tested with simulated phones only.

## Chaos vote

With the built-in mod [Chaos vote](chaos-vote.md), everyone gets into a random team that votes on everything it does. It is off at first.

## An audience

Phones without a place are the audience. Suit Yourself asks them nothing by itself, but a mod can: then the question shows on their phones and on the big
screen, and the match goes on while they vote. Everyone can change their vote until the time is up. [Asking the audience](modding/audience.md) is
for people who make such a mod, and has an example to try. In an online match only the phones in the host's room vote.

## During the match

- A small phone in the player list marks everyone whose phone plays for them at the moment. It goes when the phone does.
- The QR code is hidden when a match begins. C shows and hides it, and the line under the players says so. You can change
  the key under Options > Controls. The code takes the place of the small map, and makes room for the tables of stocks
  and standings. "Phones" in the match's own list (Other > Suit Yourself) and Game > Phones in the menu bar show it too.
- To take over a player during the match: scan the code, type a name and choose the player. A place is free if nobody at
  the computer took it, or if its phone has been away for 20 seconds. The list shows the new name at once; without one,
  the player keeps the old name. To free a place that belongs to somebody at the computer, choose "Give to a phone" in the Phones window.
- "Roll" on the phone also throws the die: it goes up for a moment, and then you see the number.

## Removing a phone

Before a match, choose its place on the screen "With friends". During one, choose Other > Suit Yourself > Phones > Remove, which opens
on the turn of someone at the computer. If everyone plays with a phone, use Game > Phones in the menu bar (F10). The keyboard and the
controllers play for that player then, and a line on the screen says so.

From then on no new phone can join, or the removed one would be back at once. Phones that have a place can still come
back. "Let phones in" on the screen "With friends", "New phones can join" in the match's list and the same line in the
Phones window open the room again, also for the phone that was removed. Anyone who sees the code can join and take a
free place, so when strangers can see the picture, switch "New phones can join" off once everyone is in.

A match that you play alone while a room is open has no code and no names from phones.

## Good to know

- Names have up to 10 letters: English and most West European letters, digits and `. , - ' ! ? & + #`. The game's font has
  no others. Without a name, the game uses the character's.
- The phone plays two notes when its player's turn begins, or when the match asks them something in between. The
  loudspeaker at the top turns that off. An iPhone in silent mode may stay quiet.
- The suits, squares, faces and the die on the phones are the game's own pictures. The game reads them from your disc and
  sends them to each phone that joins, about 380 KB in all; they are not on the server or in this repository. A phone
  that doesn't have them shows drawings of ours, or only words.
- The game answers each choice from a phone with `got`. The tapped button lights up before that; without an answer within
  1.5 seconds the phone says so, and after 4 it connects again. The game only takes a choice it is asking that player for,
  and no buttons from a phone while someone else plays.
- On the grid of venture cards, a card that is taken shows the face of the player who took it, on their color, and your
  own have a white frame. A line of your own cards pays a bonus.
- "Show all buttons" on the phone is a whole controller, for anything that has no choices of its own.
- When a phone leaves, the keyboard and the controllers play for it until it is back. After 20 seconds another phone can
  take the place. When the computer loses its connection, the server keeps the room for 10 minutes, the phones
  wait, and the match goes on once the computer is back. After that, or with an older server, there is a new room: type
  its code, and the phone has its place again.
- While there is no room, the QR screen and the Phones window say why, and so does the log.
- The form offers the game's boards and characters that the save has unlocked, and below them your custom boards. Each
  of those is made for one set of rules, so choosing one sets the rules too.
- On an iPhone or iPad, "Play in full screen" on the page shows how to put it on the Home Screen, where it opens without
  the browser's bars. That copy shares no data with the browser, so while the steps are shown the page's address holds
  the seat's secret, and the copy takes the seat over. A QR code always opens the browser; from the Home Screen, type the
  code. `relay/public/icon.png` is `recomp/icon/icon.svg` without its round corners.

The page comes from the same server as the room. It can also be [a server of your own](own-server.md),
such as the computer that runs the game: then the phones need no internet, only the same network.

## What a phone may do

A phone can belong to a stranger. The game accepts one flat JSON object of at most 2 KB, a pick only among the choices
that this place was offered at that moment, and settings only from the first phone; it ignores the rest. Turning the
phones off closes the room.

## How it is made

- `runtime/src/hle/fs_party.cpp`: the places, the choices and the answers. `party/team.h` in `libs/party` says who of a team decides. `fs_party_setup.cpp` is the form, and
  `fs_party_screen.cpp` draws the QR code, beside the places and in a match. `fs_player_list.cpp` finds the names in the game's own player list. `fs_party_join.cpp` is the screen "With friends": it comes
  between the title and the game's rules, answers the game's questions about the number of people and Wii Remotes, and
  hands each place its buttons. `fs_party_art.cpp` reads the pictures and sends them as plain pixels, so that the
  phone has no image file to decode.
- [`libs/party`](../../libs/party): the messages, the check of names, and the QR codes. `setup.sh` copies it into the build.
- `patches/50-party-mode.patch`: builds that library, and draws the code over the game's picture.
- [`relay/public`](../../relay/public): the page. It gets `seats`, `me` (what the player owns), `ask` (a question with
  its choices), `setup`, `boards` (the custom ones, in parts), `team` (who shares the place, and how they decide), `hint` (the partner's suggestion), `decided` (the partner's answer), `wait`, `clock` (online, the time left for the turn, which the page counts down) and `art` (one small picture). Without a place it gets `poll`, a mod's question or its result. It sends `sit`, `pick`, `set`, `begin`, `start`, `tap`, `team`, `captain` and `vote`. An `ask` with `by` is for the one who can only suggest, and one with `first` is for whoever is first.
- `tests/phone_teams.sh` plays a team, and votes of an audience, with real pages in a browser and the real `fs_party.cpp`, without the game.
  `PHONE_PAGE=1280x800` in front of it tries the page at another size.
- `FS_TEST_PARTY=1` opens the room at the start, and `FS_TEST_RELAY` names the server.
