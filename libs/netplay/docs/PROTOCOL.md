# Room protocol, version 2

Each player has one WebSocket to the server, and so does each phone. The relay on
Cloudflare and the server in this library both speak it. Numbers are big-endian. A
string is one length byte, then that many bytes of UTF-8.

## Entering a room

| Request | Meaning |
|---|---|
| `GET /v2/create?max=N` | Open a room for up to N players (2 to 4) |
| `GET /v2/create?max=N&features=F` | The same, and ask which of these features the server has |
| `GET /v2/create?max=N&code=CODE` | Come back to a room as its host; see "A host that comes back" |
| `GET /v2/join/CODE` | Join as a player |
| `GET /v2/watch/CODE` | Join to watch; see "Watching" |
| `GET /v2/return/ID?seat=N` | Come back into a match; see "Coming back into a match" |
| `GET /v2/phone/CODE` | Join as a phone, from a web page |
| `GET /v2/rooms` | Read the public list of rooms; see "The public list" |
| `GET /v2/listed/ID` | Join as a player, from that list |

Players and watchers send two headers. `X-Player-Name` is 1 to 32 bytes of UTF-8, with
percent-encoding, without control characters. `X-Game-Build` is a number up to
4,294,967,295 that must be the same as the host's; the higher one is the newer game.

A request that is turned down still gets a WebSocket, so that a web page can learn
why: the server sends an Error (to players only), and closes with 4000 + the error's
number. It ends every other connection the same way.

## A host that comes back

A host can send a secret of its own with `create`: `X-Room-Key`, 32 digits of `0-9a-f`.
When its connection then ends in any way but a normal close (1000), the room waits for it
for 10 minutes. Players get HostLeft as always. Phones are closed with HostAway, and can
join the same code again and wait there.

The header `X-Room-Features: F` asks for features here, where an older server would take them for a part of the code. The answer is
Features, right after RoomJoined.

With `code` and the same key the host takes the room over, also when its old connection
hasn't been found dead yet. It gets RoomJoined, and PhoneJoined for each phone that is
there. From then on the room takes phones only. Without that room or the right key the
answer is NoSuchRoom. A server that doesn't know any of this ignores the key and the code
and opens a new room. The library's own server also opens a new one, for phones only and with
that code, when nobody has it: it may have restarted.

## Coming back into a match

With the feature 4, on the library's own server. Everybody sends an `X-Room-Key` of their own when they enter. The hash of a key is
its SHA-256 in 64 of the same digits, and a room's ID is the hash of its host's key. Guests and watchers get the ID (RoomId), and the host
the hash of each guest's key (SeatKey).

When a player's connection ends in a locked room in any way but a normal close, the others get PlayerAway, and the seat waits
for two minutes. Then it is PlayerLeft, or the end of the room if it was the host's.

- A player: `GET /v2/return/ID?seat=N&code=CODE`, with the key. The code is left out by who joined from the list, and then the
  answer has none either. The answer is Returned, or an Error: SeatGone without that seat or its key, NoSuchRoom if the room has closed, HostAway if the server knows
  of no such room. Then the host may still come.
- The host adds what the room was, for a server that has forgotten it: `max`, `age` in minutes, `features`, `watch` with the code for
  watching if there is one, and the header `X-Room-Seats: 1:HASH:Ben,2:HASH:Anna` with the names percent-encoded. The room is then open again and locked, all others are
  away, and nobody can watch before AllowWatchers. If the code is taken, it gets another.
- A watcher: `GET /v2/watch/CODE` with the header `X-Room: ID`. HostAway means that they should try again.
- A server that is finishing closes a room with HostAway ten seconds after somebody has gone away, so that all meet
  at the server that takes its place. A room that came back to it stays.

## Features

What has been added to version 2 since. F is the sum of the ones that the host's game knows: 1 for the public list of
rooms, 2 for watching, 4 for coming back into a match, 8 for many phones. A server from before this ignores the question and gives no answer. It ends the connection when it gets a
message that it doesn't know, so the game sends the messages of a feature only when the answer has it.

## The public list

A room is private until its host sends ListRoom. The list shows it while somebody can join: not when it is full or in a
match, and again after that. It never shows the code, only an ID that ends when the host takes the room off the list. Whoever
joins by it gets an empty code in RoomJoined, so a room that goes private again is closed to them once they leave.

Who reads the list gets a RoomList at once and whenever something changes, at most about once a second (up to every 20 with many readers), and sends
nothing but pings. `X-Game-Build` decides which rooms are in it; the others are only counted.

RoomList is u8 rooms of older games, u8 rooms of newer games, u8 count, and for each room, newest first:

| Field | |
|---|---|
| string | ID, 12 characters |
| u8 | flags. 0 for now |
| u8, u8 | players there, most players |
| u16 | minutes in the list |
| string, string | title (1 to 64 bytes), description (up to 160) |
| u8, string | board: 0 not decided, 1 original, 2 custom. Its name, up to 64 bytes |
| u8 | mods that are on |
| u16 | seconds for a decision, or 0 |
| strings | the players' names, the host's first |

A title, description or board with a slur, a swear word, a way to contact somebody or characters that can't be seen is refused, and what the list
had before stays. A player's name like that is shown as "Player". `relay/src/words.ts` has the filter; the library's own
server has none.

A ban holds until the room closes, for everyone on the player's network (for IPv6, the first 48 bits of the address), phones too.

The relay takes 100 listed rooms, 2 from one network, and 8 readers from one network. A network is an IPv4 address or the first 64
bits of an IPv6 one. For the first 48 bits, which one person can have, it takes 8 rooms and 40 readers.

## From a player

Each binary message is a type byte, then the fields.

| Type | Name | Fields |
|---|---|---|
| 4 | LockRoom | string board. Host only. The match starts |
| 5 | UnlockRoom | none. Host only. The match is over |
| 6 | RemovePlayer | u8 player. Host only |
| 7 | ToPhone | u8 phone or 255 for all, then up to 16 KB of UTF-8. Host only |
| 8 | ListRoom | u8 0 to take the room off the public list; or u8 1, string title, string description, u8 kind of board, string board, u8 mods, u16 seconds. Host only |
| 9 | BanPlayer | u8 player. Host only. Removes them, and they can't come back |
| 10 | AllowWatchers | u8 who may: 0 nobody, 1 with the room's code, 2 with a code of its own, 3 with the room's code after the host's yes. Host only |
| 11 | RemoveWatcher | u8 watcher. Host only |
| 12 | ToWatcher | u8 watcher, then up to 64 KB, which they get as Data from the host. Host only |
| 13 | ToPhones | See "Many phones". Host only |
| 15 | LetWatcherIn | u8 watcher who has asked. Host only |
| 16 | Data | u8 player or 255 for all others, then up to 64 KB. Only the host may name a player |

## To a player

| Type | Name | Fields |
|---|---|---|
| 16 | Data | u8 who sent it, then the bytes. The server fills in the sender |
| 33 | RoomJoined | string code, u8 your ID, u8 most players, u8 count, then u8 ID and string name for each player already there |
| 34 | PlayerJoined | u8 ID, string name |
| 35 | PlayerLeft | u8 ID |
| 36 | RoomLocked | none |
| 37 | RoomUnlocked | none |
| 38 | Error | u8 code from `ErrorCode` in `protocol.h`, u32 the host's build. Always the last message |
| 39 | PhoneJoined | u8 phone. Host only, like the next two |
| 40 | PhoneLeft | u8 phone |
| 41 | FromPhone | u8 phone, then the text |
| 42 | Features | u8 those of the features asked for that the server has. Once, after RoomJoined, to a host that asked |
| 43 | RoomList | See "The public list". Only to those who read it |
| 44 | Listed | u8 0 not listed, 1 listed, 2 the list is full, 3 too many rooms from this network, 4 words or contact details that aren't allowed. Host only |
| 45 | WatcherJoined | u8 watcher, string name. Host only, like the next |
| 46 | WatcherLeft | u8 watcher, who may only have asked |
| 49 | WatchCode | string code for watching. Host only, after AllowWatchers with 2 |
| 50 | WaitForHost | none. To a watcher, instead of RoomJoined for now |
| 51 | WatcherAsks | u8 watcher, string name. Host only. WatcherJoined follows LetWatcherIn |
| 52 | Returned | string code, u8 your ID, u8 most players, u8 a bit for each who is there, u8 a bit for each who is away. In place of RoomJoined |
| 53 | PlayerAway | u8 ID. This and the next only to those who sent a key |
| 54 | PlayerBack | u8 ID |
| 55 | RoomId | 32 bytes. To guests and watchers |
| 56 | SeatKey | u8 player, 32 bytes. Host only |

## Watching

Up to eight people, numbered from 0 on their own, can be in a room without a player's ID. Nobody can before the host's
AllowWatchers; until then, or with the wrong kind of code, the answer is NoWatchers. A match may run already. They get RoomJoined with the code
they typed and the players, then all that the players get: who comes and goes, the locks, and Data for all, but no
Data for one player. Anything they send ends the connection. Somebody who has asked gets nothing before RoomJoined.

## Phones

A phone sends and gets text messages, up to 2 KB from the phone and 16 KB to it, without
zero characters. It hears only from the host, and only the host hears it. The page
shouldn't send messages just to stay connected.

## Many phones

With the feature 8, on the library's own server, a room takes 250 phones, with numbers from 0 to 249. Without it, it takes eight, because older games end
the connection when they hear of a ninth.

ToPhones has any number of texts for some of the phones each, one after the other: u8 count, the phones' numbers, u16 size, then up to 16 KB of UTF-8.
A phone that has just left is skipped. So the host sends what many are told once, and answers to many at once in one message.

The server counts what goes to the phones of such a room, each text once for every phone: 1 MB a second, after a first 8 MB. Going over ends the host's
connection. Its phones don't count towards the limits of their network below, as a party is in one: they have their own, 300 at once and 900 that join in a minute.

## Rules

- The player who creates a room is the host, with ID 0. Others get the lowest free
  ID, and so do phones, which have numbers of their own from 0 to 7, or more with the feature 8.
- What a player who isn't the host says goes to everyone, so nobody can tell two players
  different things. Naming one player ends the connection.
- Players can't join a locked room. Phones can.
- If the host leaves, the room closes for everyone, unless it had a key and only lost its
  connection: see "A host that comes back" and "Coming back into a match".
- Codes are six characters from `23456789ABCDEFGHJKMNPQRSTVWXYZ`. Upper and lower
  case are the same, and spaces and dashes are ignored.
- The game sends a WebSocket ping after 20 quiet seconds, and gives up after hearing
  nothing for 50.

## Hostile input

The game trusts neither the server nor the other players.

- The client ends the connection when the server sends something that can't be right:
  another room's code, a message from a player who isn't there, or anything malformed.
  So the game only hears of players and phones that are in the room.
- One player's fault mustn't end the match for the rest. A name with control
  characters becomes "?", and a phone's broken text is dropped.
- The client reads at most 256 KB each time it is polled, and closes the connection
  when 32,768 events or 64 MB wait for the game. That is more than the limits below
  allow in a minute.
- What is inside a Data message is the game's to check. Read it field by field with
  `Reader`, check every range, and never copy it into the game's memory as it is.

## Limits

A player may send 100 messages and 256 KB a second, after a first 400 messages and
1 MB. A phone may send 10 messages a second, after a first 40. Going over ends the
connection.

The relay takes 10 new rooms and 40 attempts to join a minute from one network (for IPv6, the first 48 bits), and
closes a room after 24 hours. The library's own server has its limits in
`ServerConfig`.
