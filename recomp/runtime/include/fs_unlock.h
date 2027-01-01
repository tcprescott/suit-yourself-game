// Every board and character can be played from the start; see src/hle/fs_unlock.cpp.
#pragma once

namespace FsUnlock {

// Whether everything is available, which is the default. Set saves it.
bool Everything();
void Set(bool everything);

} // namespace FsUnlock
