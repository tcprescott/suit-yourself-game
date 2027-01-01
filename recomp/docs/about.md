# About and credits

Suit Yourself > Help and about in the main menu has the version (which leads to [updates](updates.md)),
[Report a problem](problem-reports.md), the credits, who made this and the license. Each line of the credits says what it is for at the bottom of the picture, and choosing it offers to
open its page in the browser. During a match, About under Help in the menu bar has the version and the license.

## Changing the credits

They are in two places: the README's "Credits", and `runtime/src/hle/fs_own_about.cpp`, whose texts are shorter and
also in French and Spanish. Change both. `python3 recomp/tests/credits.py` fails when one names a page that the other
doesn't, and GitHub runs it for each pull request that touches either.
`tools/testloop/about.py` goes through all the pages in the game.
