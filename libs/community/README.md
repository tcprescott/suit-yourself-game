# community

Finds and downloads boards from the Custom Street community site, with their music and backgrounds, and texture packs.
The windows for it are drawn with Dear ImGui. Whoever uses it brings the function that downloads a file (`Fetch`), so
nothing here talks to the network by itself.

It also reads GitHub's answer about the newest release of Suit Yourself (`release.h`), for `recomp/docs/updates.md`.

## Where things come from

| What | From | Terms |
| --- | --- | --- |
| Boards | `boards.json` and `boards/NAME.zip` on <https://fortunestreetmodding.github.io> | The site's repository is CC0 |
| Music, backgrounds | The links in a board's file and in the list, only on `https://nikkums.io/cswt/` | None stated. Some music comes from other games |
| Faithful UHD Fortune Street | GameBanana's public API, mod 691121 | CC BY-NC-ND 4.0 |
| HQ Texture Pack | The player downloads it from Google Drive and adds the .zip files | None stated |

Files go from their own server to the player, on the player's request. We don't host, bundle or change any of them. Look
at the music and backgrounds again before a public release.

The list is asked for at most once an hour, unless the player presses Refresh. A board is kept after its picture was
shown, so installing it doesn't download it twice.

## When a site is asked

| Site | When |
| --- | --- |
| `fortunestreetmodding.github.io` | For the list, when the boards are opened. For a board, when the player looks at it |
| `nikkums.io` | For the size of a board's music and background, when the player looks at a board that has them. For the files, when the player downloads them |
| `gamebanana.com` | When the player downloads the texture pack. It sends the download on to a server of its choice |

Every request carries the player's network address, as all do, and "SuitYourself" as the name of the program. Nothing
else about the player is sent.

## What is on disk

A board has a folder of its own in `boards`: the `.yaml` and `.frb` files, its icon, `NAME.brstm` for each piece of
music that the `.yaml` names, `BACKGROUND.cmpres` and what else came with the background. `community.txt` tells which
board and version it is. A board that the player changed is kept as `NAME-edited` when it is updated.

A texture pack is a folder in `texture_packs` with pictures named like Dolphin's (`tex1_...png` or `.dds`).

Downloads are strangers' files. Only files with expected names and types are unpacked, to a folder aside, within limits
for size and number, and a board has to be readable before it goes in the list.

## Tests

```
cmake -S . -B build && cmake --build build && ./build/community_tests
```

To try every board of the site, make a copy of it from a clone of its repository (needs PyYAML):

```
python3 -I tests/site_replica.py CLONE COPY
./build/community_tests COPY/fortunestreetmodding.github.io
```

`recomp/tests/community_shot.sh` uses the same copy to run the windows as they are in the game, and saves pictures.
