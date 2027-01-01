# Working in this repository

Several changes are usually under way at once. To keep them from colliding:

- Follow "Adding a feature" in `recomp/README.md`: a page of its own in `recomp/docs`, patches named
  `recomp/patches/50-NAME.patch`, new code in files of its own. Don't add to a shared list or to the end of a shared file.
- Before you build something another change may need too, look at the open pull requests, and share it instead of
  writing it twice.
- Keep pull requests small and merge them soon. Merge `main` into your branch once, right before merging, rather than
  after every other merge.
- After you merge `main`, check that the patches still apply: `recomp/apply_patches.sh` on a clean WiiCompiled checkout.
- Leave the original game's bugs and balance alone, also when a fix looks easy. Only fix bugs that Suit Yourself brought in itself.
  If a feature can't work without touching one, say so in the pull request and in `recomp/docs/changes.md`.
- What Suit Yourself changes by default is strictly quality of life or visual improvements. Anything that changes the balance of the
  game, such as luck, prices, trades or how computer players decide, is off until the player turns it on.
- Players should know exactly what differs from the original game. When a change alters anything that they see or that affects
  play, however small, add it to `recomp/docs/changes.md` in the same pull request, with how to get the original back if they can.
  The website's page of changes is made from that file, so keep its headings, bold lines and tables as they are. If players notice
  nothing, write "Nothing changes for players" in the pull request. A check on GitHub looks for one or the other.
