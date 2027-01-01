# modcheck

Tries mods without the game, with the check of the [mod editor](../../recomp/docs/mod-editor.md#what-it-checks). It loads a script in the same sandbox, asks it everything the game asks with a made-up match,
and says what it changed, why it would be switched off, and what else looks wrong ("hint").

    cmake -S tools/modcheck -B build/modcheck
    cmake --build build/modcheck --target modcheck
    build/modcheck/modcheck my_mod.luau        # or a folder of mods, or a page of the documentation

    ok   underdog.luau
           salary: 4 answers changed, such as (player 1, 250) gives 750

The exit code is 0 when every mod works; with `--strict`, hints count as well. What it can't tell is whether the game then does what you had in mind: it knows
the questions and the ranges, not the game.

`ctest --test-dir build/modcheck` tries all examples and every script in the documentation, and looks for events that the
documentation leaves out. When you add an event, add how the game asks it to `HowToAsk()` in
`recomp/runtime/src/fs_mod_check.cpp`; the tool refuses to run until it is there.
