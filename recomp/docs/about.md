# About and credits

Suit Yourself > Help and about in the main menu is a [panel with tabs](list-panels.md):

- **About** has the version, which also looks for [updates](updates.md), [Report a problem](problem-reports.md), who made this, and the license.
- **Community**, **Downloads** and **Projects** are the credits. Beside each name is what it is for and, where the project states one, its
  license. Choosing one opens its page in the browser.

During a match, About under Help in the menu bar has the version and the license.

## Changing the credits

They are in two places: the README's "Credits", and `runtime/src/hle/fs_own_about.cpp`, whose texts are also in
French and Spanish, and name the licenses. Change both. Take a license from the project's own license file, and leave it empty when there is
none. `python3 recomp/tests/credits.py` fails when one names a page that the other
doesn't, and GitHub runs it for each pull request that touches either.
`tools/testloop/about.py` goes through all the pages in the game.
