# scripting

Runs mods written in [Luau](https://luau.org), each in its own sandbox. Scripts
can only use what the app gives them. There is no file, network or clock access.

```lua
-- examples/salary.luau
game.on("can_collect_salary", function(player, allowed)
	return player.suits >= 3
end)
```

This library knows nothing about the recompiled game. The app
(`recomp/runtime/src/hle/fs_mods.cpp`) decides which events exist, answers questions about players through `GameView`, and calls
`Host::number` or `Host::flag` from its hooks:

```cpp
#include "scripting/host.h"

scripting::Host host(gameView, {"can_collect_salary", "salary"});
if (!host.load("salary.luau", source)) { /* show host.log().back() */ }

// After the game's own function has run:
amount = host.number("salary", player, amount, 0, 9999999);
```

## Rules

- Mods run in load order, and each handler gets the previous mod's answer.
- A mod that fails is switched off and its answer is dropped, so the game's own
  result stays in place.
- Loading a mod again under the same name swaps in the new version, which starts afresh. If the new one is refused, the
  old one runs on.
- `print` goes to `Host::onPrint`, at most 20 lines for each event.
- Limits per mod: 16 MB of memory, 1,000,000 steps to load and 100,000 per
  event, shared by all of the mod's handlers for it, of which it may have 1,000.
  A step is a loop turn, a function call, a call of a function in `string`,
  `table`, `buffer` or `utf8`, or a comparison while sorting.
- Searching text costs the length of the text times that of the pattern. Above
  10 million, the search is refused.
- A 250 ms limit catches slow library calls. It depends on the speed of the PC,
  so in an online match the players must agree before a mod is stopped that way.
- `math.random` is removed. `game.random` is a hash of the number that `GameView::chance` gives, the mod's name, the event, its
  arguments and how often the handler has called it. Nothing is used up, so it doesn't matter who asks how often.
- `game.memory` and `player.memory` hold whole numbers, which the app keeps (`GameView::recall` and `remember`) under a hash
  of the mod's and the number's name. Scripts can change them only in the events named with `Host::letRemember`.

Known gaps for online play: `pairs` has no fixed order for tables keyed by
tables or functions, and functions such as `math.sin` can differ between system
libraries.

## Build

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build

The first configure downloads Luau at a pinned commit. Luau is under the MIT
license. Built and tested on Linux and macOS.

Scripts run on the game's own threads, whose stacks are 1 MB. The tests pass with
512 KB (`ulimit -s 512` before running them) and crash with 256 KB.

`tests/hostile` holds scripts that try to freeze the game, use up memory or
reach outside the sandbox. The test fails unless every one is stopped. When you
add a function that scripts can call, add a hostile script for it too.
