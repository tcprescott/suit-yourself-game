# A server of your own

Players of an online match meet on a server, which passes their messages on. The match itself runs on their own computers.
Usually that is Suit Yourself's server, and there is nothing to do. You can use another one: for a match at home without the
internet, or because you would rather run it yourself.

**Everybody in a room has to choose the same server**, in Play Online > Online settings > Server.

| | Who can join | What you need |
|---|---|---|
| [The game itself](#at-home-from-the-game) | players on your home network | nothing |
| [The server program](#the-server-program) | whoever can reach that computer | a computer that stays on |
| [With encryption, in Docker](#on-the-internet-with-encryption) | anyone on the internet | a small rented server and a name for it |
| [On Cloudflare](#on-cloudflare) | anyone on the internet | a Cloudflare account; no computer to look after |

If you let others use your server, you are the one who runs it. Suit Yourself's online agreement and privacy policy are only
about its own server, and the game tells players so. Depending on where you live and who plays, you may need a policy of your
own: a server sees its players' network addresses, names and moves.

## At home, from the game

1. One player chooses Play Online > Online settings > Server > This computer. The game shows the address for the others, such as `192.168.1.20`.
   If Windows or the Mac asks whether the game may use the network, allow it.
2. The others choose Play Online > Online settings > Server > Another server and type that address.
3. Somebody makes a room. The others join with its code, or find it under "Find a room" if it is public. That only means
   public at home.

The server starts when that player first makes a room or looks for one, and runs until they close the game or choose another
server. Phones work too: their page then comes from this computer, so no phone needs the internet.

If the others can't connect: are all on the same network, and not on a guest Wi-Fi, which often keeps devices apart? Does the
firewall of the first computer let the game receive connections on private networks (TCP port 24517)?

## The server program

It is one small file with nothing to install, in the archive `SuitYourself-Server-VERSION` for your system. Unpack it and start
`suit-yourself-server`. It says which address the others type. Ctrl+C stops it.

It needs hardly any memory or processor time, so any computer will do. For players outside your home, your router has to pass
TCP port 24517 on to that computer ("port forwarding"), and they type your public address. Such a connection **isn't
encrypted**: somebody on the way, such as the operator of a public Wi-Fi, could read names, room codes and moves. So for the
internet, rather use the next way.

| Option | |
|---|---|
| `--port PORT` | another port than 24517 |
| `--bind ADDRESS` | listen on this address only |
| `--behind-proxy` | a web server in front adds the encryption and says in `X-Forwarded-For` who connects. Only that one may reach the port then |
| `--no-list` | no public list: players need a room's code |
| `--max-rooms N` | at most this many rooms at once, 1000 without this |
| `--finish MINUTES` | when told to stop, take no new rooms, but let matches go on for up to this long. A second Ctrl+C stops at once |
| `--pages FOLDER` | show your own web pages too, such as `privacy.html` at `/privacy` |
| `--quiet` | no log |

The program can also run [an inbox for problem reports](../../server/inbox/README.md), but only if you start it as one. Your server gets no reports:
the game sends them to Suit Yourself's own inbox, whatever server you chose.

**On Linux, started with the computer:** put the program into `/usr/local/bin`, and `suit-yourself-server.service` from the
archive into `/etc/systemd/system`. Then `sudo systemctl enable --now suit-yourself-server`. It starts again after a crash.

**In Docker:** there is no finished image to download, so Docker builds it from the source code, which takes about a minute:

    git clone https://github.com/tcprescott/suit-yourself-game
    cd suit-yourself-game/server
    docker compose up -d --build

## On the internet, with encryption

You need a server with a public address (the smallest one that you can rent is enough) with Ubuntu or Debian, and a name that
points to it, such as `play.example.com`. TCP ports 80 and 443 have to be open. Then, on your own computer (Linux, Mac, or WSL
on Windows):

    git clone https://github.com/tcprescott/suit-yourself-game
    cd suit-yourself-game
    server/deploy.sh root@SERVER-ADDRESS play.example.com

That installs Docker there if it is missing, builds the server and starts it, with [Caddy](https://caddyserver.com), which gets
the certificate by itself and renews it. If another web server already uses port 80 or 443 there, it leaves that alone and
says what to add to it. Open `https://play.example.com` in a browser: you should see the page for phones. Players type
`play.example.com` in the game.

- **Your own privacy policy:** put `privacy.html` into `~/suit-yourself/server/pages` on the server, and run
  `docker compose restart server` in `~/suit-yourself/server`. It is at `/privacy`.
- **Update:** `git pull`, and the last command again. While the new one is built, the old one goes on. Then the old server takes no new rooms, waits up to an hour for matches that are
  being played, and is then replaced. The command waits that long too, and goes on by itself if you close it. `docker compose kill` on the server doesn't wait.
- **Look at the log:** `docker compose logs server` in `~/suit-yourself/server`. It has the number of rooms, and for each match how many players it had, how
  long it took, how many left early, and the traffic. It never has names, codes or addresses. Caddy logs neither
  requests nor failed ones, and shouldn't, because they have addresses, names and codes in them. Each log is at most 15 MB.

Without Docker, install Caddy, use `server/caddy/Caddyfile` with your name, and start the
program with `--bind 127.0.0.1 --behind-proxy`. Another web server does as well, if it passes WebSocket connections and the
`Host` header on, and adds the player's address at the end of `X-Forwarded-For`.

## On Cloudflare

There is no computer to look after, and Cloudflare keeps floods of traffic away. For a
handful of players it costs nothing. But an update ends the matches being played, and it takes a little more to set up:
[relay/README.md](../../relay/README.md).

## What it needs, and what it does against abuse

A test with 100 matches of four players at once, each sending ten times a second, used 5 MB of memory and a third of one
processor core (Linux, without encryption). With Caddy in front and one message a second, both together used 100 MB and 2% of a
core. Real matches send
far less: two players sent 178 messages in 8 minutes, 3 kB together.

A room closes after 24 hours at the latest. Each network, which is one home, can make 10 rooms and join 40 times a minute, try 10 wrong codes, have 32 connections, and have
2 rooms in the public list. Phones in a room that takes hundreds count on their own: 300 from one network at once, and 900 that join in a minute. Titles and names there go through the same filter as on our server. Every connection has a limit for
messages and bytes, and one that doesn't keep up is closed. All rooms share one program. If it crashes or its computer restarts, the players' games
[bring the running matches back](coming-back.md) as soon as it runs again, if that takes less than five minutes.

## How it is made

- `libs/netplay/src/server.cpp` is the server, and `tools/roomserver.cpp` there the program. The page for phones
  (`relay/public`) is built into it. It speaks [the same protocol](../../libs/netplay/docs/PROTOCOL.md) as the relay on
  Cloudflare; a change to one needs the same change to the other, and `words.cpp` has the same rules as `relay/src/words.ts`
- `fs_home_server.cpp` runs it inside the game, and `fs_server_screen.cpp` has the screens. The choice is `server` under
  `[online]` in `Config.toml`: nothing for ours, `here`, or an address such as `ws://192.168.1.20:24517`
- an address without `ws://` or `wss://` in front is taken as unencrypted when it is a number, a name of a home network or has
  port 24517, and as encrypted otherwise (`netplay::serverAddress`)
- `deploy.sh` sends the committed files over ssh, and `remote.sh` does the rest on the server, so an update needs nothing else
- our own address is in `fs_online.cpp`, `relay/public/app.js`, `relay/public/privacy.html`, `agreement.py` of the setup window and
  the main README. If another company hosts our server, the privacy policy has to say so first
- `installer/server.py` makes the archives, at the end of `installer/build.sh`
- tests: `libs/netplay/tests`, and `tools/testloop/online.py BUILD home` plays a match with the game as the server
