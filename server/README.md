# A server for online matches

What it takes to run the server on a computer of your own. [The guide](../recomp/docs/own-server.md) says which way fits, and how.
The server itself is a part of [`libs/netplay`](../libs/netplay).

- `compose.yaml` runs it with Docker. `compose.proxy.yaml` and `compose.internet.yaml` add encryption, with the settings in `caddy`.
- `deploy.sh` puts all of that on a computer on the internet, or updates it there. `remote.sh` is its part that runs there.
- `suit-yourself-server.service` is for Linux without Docker.
- [`inbox`](inbox/README.md) takes problem reports from the game. It is a part of the program, but off unless you start it.
- [`pages`](pages/README.md) is for pages of your own, such as a privacy policy.
