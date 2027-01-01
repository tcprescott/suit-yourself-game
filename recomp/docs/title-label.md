# Title screen label

The top left corner of the title screen says "Suit Yourself" and which version it is, with the build small beside it: the
commit that `setup.sh` ran from, with a + if files had been changed since. A build that isn't a release has no version, and
shows only the build. When a [newer version](updates.md) is out, a third line says so.

`installer/build.sh` sets the version with `FS_BUILD_NAME=v0.2.0` for `setup.sh`. That is also what the About screen and the
look for updates go by. `FS_TEST_VERSION=0.2.0` shows a version in a test build. `FS_BUILD_COMMIT` names the build where
there is no git.

## How it is made

- `runtime/src/hle/fs_title_label.cpp`, `patches/title-label.patch`, `patches/aurora-picture-area.patch`: the label
  on the title screen.
