# netplay

A small C++17 library for playing online with friends. The host opens a room and
gets a six-character code. Friends type the code, and a server passes messages
between them. Phones can join a room too, from a web page, and talk to the host.

The server is the small program in this library ([how to run it](../../recomp/docs/own-server.md)), which the game's own
server runs too, or the [relay on Cloudflare](../../relay/README.md). Both speak
[the same protocol](docs/PROTOCOL.md).

It contains no Nintendo code or data. [Online play](../../recomp/docs/online-play.md) says how the game uses it.

## Build

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build --parallel 13

To use it from another CMake project, call `add_subdirectory(netplay)` and link
the `netplay` target. Encrypted (`wss://`) addresses need mbedTLS 3: set
`NETPLAY_MBEDTLS` to its targets first. Without it they are turned down.

## Run a server

    roomserver

`roomserver --help` lists its options, and [the guide](../../recomp/docs/own-server.md) explains them. It listens on TCP port 24517 unless told otherwise. It keeps nothing on disk, and
its log never has names, room codes or addresses in it.

For a game on a home network, or a direct connection, run it on the host's PC and
have everyone connect to that PC. The game can also run a `netplay::Server` itself.

## Use

```cpp
#include "netplay/client.h"

netplay::ClientConfig config;
config.caFile = "cacert.pem";  // Who to trust.
netplay::Client client(config);
client.create("wss://relay.example.com", "Yoshi", build);  // Or join(server, code, name, build).

// Every frame:
client.poll();
netplay::Event e;
while (client.nextEvent(e)) {
    // RoomJoined: e.player is our ID and e.text is the code. The host is 0.
    // Data: e.player sent e.data.
    // Closed: e.error says why.
}
client.send(netplay::kHostId, &decision, sizeof(decision));
```

- Everyone in a room must have the same **build** number. A player with another
  one is turned away, and learns the host's, so the game can say who must update.
- Messages between two players arrive whole and in order, or the connection ends.
- When a guest leaves, the others get `PlayerLeft`. When the host leaves, the
  room closes. This is how the original online mode works too.
- After a lost connection in a match, `comeBack()` gets a player back in, also when
  the server has restarted. `Delivery` resends what was lost.

## Tests

The tests run a real server and real clients on one PC. Four stand-in games play
whole matches by the original's method: guests send decisions to the host, which
sends them to everyone. The tests cover delays of up to 0.3 seconds each way,
connections as slow as 6 KB a second, a player dropping out during their turn,
silent and stalled connections, phones, malformed messages, and servers that
crash at random moments of a match.

`tests/tls.sh MBEDTLS_SOURCE` tests encryption with made-up certificates, and
`relay/test/run.sh` plays the same tests against the Cloudflare relay.

## Not covered

- **Secrets from the server.** Whoever runs it could read or change messages. The
  library's own server has no encryption at all, so it is for home networks.
- Carrying on after the host leaves.
- **Choosing the rules.** The game has to exchange boards, characters and rules
  as ordinary messages.
