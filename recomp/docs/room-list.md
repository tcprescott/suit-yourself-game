# Public rooms

A room for online play is private unless its host makes it public. "Make a room" asks who can join: friends who type the
code, or anyone. A public room also has a title, a short description and, if the host already knows, the board. The game
adds how many mods are on. All of it can be changed in the room until the match starts.

"Find a room" lists the public rooms, with filters for boards (original or custom), mods (with or without) and free seats.
Whoever chooses one walks straight in. The host can remove a player under "Players"; nobody from that player's network can
then come back to this room, which also goes for others in the same home.

- A room that is full or in a match isn't in the list. It comes back when it has a free seat and the match is over
- Neither the list nor those who join from it see a room's code, so a room that is made private again is closed to them once they leave, and players' addresses are never shown to anyone
- Only rooms of the same version of the game can be joined. The line above the list says how many others there are
- A public room begins with a time limit of 2 minutes for a turn, so that a stranger who walks off doesn't stop the
  match. The host can change it
- The list refuses titles, descriptions, names of boards and names of players with slurs, swear words or contact details (e-mail and web addresses, @names, telephone numbers), a third room from the same network, and
  more than 100 rooms. The host reads why, and the room stays open for friends with the code
- Typing needs a keyboard. Without one, the title is "NAME's room"

Strangers see the title, the description, the board, how many mods are on, the time limit, how long the room has been open
and the names of the players in it. The list forgets a room as soon as it leaves it. A removed player's network
address is kept scrambled until the room closes, with a key that is stored elsewhere.

## How it is made

- `fs_online_listing.cpp` has the host's screens: the form, the players, and what the list answered
- `fs_room_browser.cpp` is "Find a room". The screen is one of ours in the game's menus with an empty button below the
  picture; the panel is drawn over it, and takes all buttons except Back. It has a connection of its own, which closes
  with the screen. Its look comes from `fs_panel_art.cpp`, which the board browser uses too
- `fs_picture_text.cpp` writes text over the game's picture, here and in party mode
- The list lives on the server: `relay/README.md` says how, `libs/netplay/docs/PROTOCOL.md` has the messages

What the rooms say comes from strangers. The server checks it, `libs/netplay` checks it again, and the panel only draws
it: it never becomes one of the game's own texts, which have commands in them. If the selected room closes, joining does
nothing for half a second, so that a press doesn't lead into the room that takes its place.

A server without the list still works for rooms with a code. The game asks what a server can do when it makes a room.

`recomp/tests/room_list.sh` runs all these screens without the game, against a room server on the same computer, and
draws a picture of the panel.
