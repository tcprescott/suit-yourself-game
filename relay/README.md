# Relay and phone page

The server between friends who play online. One player's game runs the match, and
the relay only passes messages on. It also lets phones join a room from a web page. It
is a [Cloudflare Worker](https://developers.cloudflare.com/workers/) with one
[Durable Object](https://developers.cloudflare.com/durable-objects/) for each room,
so there is no machine to look after, and a room with nothing happening costs nothing.

The game's own server is [the plain program](../server/README.md) now, which does the same. This one is still online at
<https://suit-yourself.suit-yourself.workers.dev>, on the free plan, for older versions of the game. To use it, type that
address in Play Online > Online settings > Server > Another server. Do tests with many connections on your own
computer, as below, because the free plan has a limit for each day.

- [`src/index.ts`](src/index.ts) finds the room.
- [`src/room.ts`](src/room.ts) is the room.
- [`src/list.ts`](src/list.ts) is the public list of rooms, and [`src/words.ts`](src/words.ts) its filter.
- [`public`](public) is the web page that phones open, and the [privacy policy](../recomp/docs/privacy.md), as plain files.
- [The protocol](../libs/netplay/docs/PROTOCOL.md) is shared with the game.

## Try it on your computer

    npm ci
    npm run dev      # Listens on ws://127.0.0.1:8787
    npm run check    # Types, and what would be uploaded
    npm test         # Plays the C++ client's tests against it

None of these needs a Cloudflare account.

## Put it online

By hand, in this folder, signed in with `npx wrangler login`:

    npm ci
    ./deploy.sh

Or let [the workflow](../.github/workflows/relay.yml) do it: whenever a change to the
relay reaches `main`, it runs the tests, updates the staging copy (`suit-yourself-staging`),
checks that it answers, and then updates the real one (`suit-yourself`). Until the
repository has these two secrets, it only runs the tests:

- `CLOUDFLARE_ACCOUNT_ID`
- `CLOUDFLARE_API_TOKEN`: an account API token for this one account. The Editor role for
  just those two Workers is enough once both exist, so do the first deploy of the staging
  copy by hand too (`npx wrangler deploy --env staging`).

`deploy.sh` makes up a secret for the Worker the first time, `NETWORK_KEY`, and keeps it afterwards. Without it there is
no public list and nobody can be banned; the rest works.

### Emergency switch for the public list

A single room can't be taken off the list yet. To turn the whole list off, here, signed in as above:

    npx wrangler secret delete NETWORK_KEY --env=

It counts as an update, so matches being played probably end. Nobody can see the list or join from it then, no room can get
into it, and rooms with a code go on working. The room that had to go has lost its connection as well. Bans don't work
while the list is off.

To bring the list back, wait ten minutes, so that it has forgotten its old rooms, and run `./deploy.sh`. Any deploy brings
it back, also the workflow's.

An update ends the matches being played at that moment, so merge changes to the relay
when few people are playing.

The free plan is enough to start with: 100,000 requests a day, where 20 messages from
players count as one request. Past a limit it stops until the next day and doesn't
charge. The paid plan starts at $5 a month.

The public list costs little beside the matches. Opening it is two requests (one for the Worker, one for the list) however
long it stays open, joining from it is four, and a room's own changes are about six for each match. A two-player match of
100 turns is about 150. So the list adds about a twentieth, and the daily limit is still about 600 such matches. The list object
sleeps while nothing changes; at worst it is awake all day, which is 10,800 of the 13,000 GB-seconds a day, so if it
ever gets that busy, the paid plan is due.

## Who can use it

The page may open a phone connection, but no other website can. The game sends no
`Origin`, so any request that has one can't open or join a room as a player.

## What it keeps

While a room is open: its code and a second one for watching, the names of the players and of those who watch, the board's
name, the host's build number, and a scrambled network address of each player whom the host has banned. A public room's title, description,
board and time limit are kept too, in the room and in the list. The list also stores the players' names and the host's
scrambled address.
All of it goes when the room closes, and from the list when the room leaves it. The addresses of those who are connected are
scrambled too, and known only as long as the connection.

They are scrambled with `NETWORK_KEY`, which no room and no list has, because Cloudflare can restore deleted storage for
30 days. Request logs are off, because they would hold names and codes. Players read this in the
[privacy policy](public/privacy.html), so change both. That page and the online agreement are about our own server: if you
run one, put your own policy there.

For each match it adds one line to a table of usage counts (Workers Analytics Engine,
dataset `suit_yourself_usage`). It has no names, codes or addresses. Cloudflare deletes the
lines after three months.

| Column | Meaning |
|---|---|
| `blob1` | The board's name |
| `double1` | Players at the start |
| `double2` | Length in seconds |
| `double3` | Players who dropped out |
| `double4` | Game messages passed on |
| `double5` | 1 if the match ended, 0 if the host left during it |

For example, the most played boards:

```sql
SELECT blob1 AS board, SUM(_sample_interval) AS matches
FROM suit_yourself_usage GROUP BY board ORDER BY matches DESC LIMIT 20
```
