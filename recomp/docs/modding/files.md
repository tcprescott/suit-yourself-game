# Replacing files

A mod can bring files that the game uses instead of its own. It is a folder with another folder called `files` in it,
which is laid out like the disc:

```
mods/
  my_music/
    files/
      sound/
        stream/
          NAME OF THE ORIGINAL.brstm
    mod.luau         only if the mod has a script too
```

The path and the name have to be those of the file on the disc. To see them, look into the disc's files with a program such
as Dolphin: right-click the game, Properties, Filesystem.

| Folder | What is in it |
| --- | --- |
| `files/sound/stream` | Music, as `.brstm` |
| `files/bg/langEN` | The boards' backgrounds in an English game, as `.cmpres`. Other languages have folders of their own |
| `files/chara` | Character models |
| `files/param` | The original boards, as `.frb` |

- The game looks for these files when it starts. After a change, restart it. Tools > Mods reminds you.
- If two mods replace the same file, the last one by name wins.
- A new model or background needs parts with the same names as the old one, or the game stops when it loads it. Changing the
  colours of the original is safe; putting another character's model in its place is not.
- If the game doesn't start or stops on one screen, take the mod out of the folder first.

## Often there is an easier way

- For **a new board**, don't replace an original one. Use the [board editor](../board-editor.md), or put the board in the
  [`boards` folder](../custom-boards.md). It then gets its own place in the list, with its own music and background.
- For **pictures**, use a [texture pack](../texture-packs.md), which needs no restart.
- To change **words**, use the `text` event. The language files hold all messages at once, so two mods that replace them
  can't be combined.

## Tools

These come from the community and are not part of Suit Yourself:

- [BrawlCrate](https://github.com/soopercool101/BrawlCrate) opens Wii model files and makes `.brstm` music
- [Fortune Street Modding](https://fortunestreetmodding.github.io) has guides for boards, music and backgrounds

## Don't share the game's files

A file made from the game's own still belongs to Nintendo and Square Enix, also after you have changed it. Share only what
you made yourself or may pass on. Mods with files don't travel in online matches; see [Sharing a mod](sharing.md).
