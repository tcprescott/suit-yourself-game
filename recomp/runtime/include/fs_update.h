// Tells the player when a newer version of Suit Yourself is out. It asks GitHub once a day, and never downloads or
// installs anything itself. See recomp/docs/updates.md.
#pragma once

#include <string>

namespace FsUpdate {

// On the game thread, in every frame. The first call begins to look, if it is time.
void EveryFrame();

// The newer version that is out, such as "0.1.9", or nothing.
std::string Newer();
// This one's version. A build of our own has none, and then the name of the build; it doesn't look by itself.
std::string Current();
// The commit it was built from, or nothing when that is not known.
std::string Commit();
bool IsTestBuild();

// Whether to look by itself. Saved in the settings.
bool IsOn();
void SetOn(bool on);

// Looks now, whether that is on or not.
void LookNow();
bool Looking();
// What came of it, for the player: a problem, or nothing when it worked. In English, as all problems of downloads.
std::string Problem();
// The newest version that is known, also when it isn't newer than this one. Nothing before the first look.
std::string Newest();

// The page to get it from. OpenPage opens it in the browser; false when there is none to open it.
std::string Page();
bool OpenPage();

// For the menu bar.
void DrawWindow();

} // namespace FsUpdate
