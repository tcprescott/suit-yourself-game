#pragma once

// WiiCompiled's own settings, as items and pages for the menu. They are defined in settings_overlay.cpp
// (patches/menu-bar.patch), because that is where the settings live.

#include "fs_menu.h"

namespace settings_overlay {

FsMenu::Item FullScreenItem();
FsMenu::Item ResolutionMenu();
float ResolutionScale();                  // 0 follows the window
void SetResolutionForPack(float scale);   // not as a choice of the player; see fs_pack_resolution.h
FsMenu::Item FrameRateMenu();
FsMenu::Item AspectRatioMenu();
FsMenu::Item KeepAspectItem();
FsMenu::Item ShowFpsItem();
FsMenu::Item MuteItem();
int Volume();    // 0 to 100
void SetVolume(int percent);

void DrawControlsPage();
void DrawGraphicsPage();
void DrawSoundPage();

void AskToExit();

} // namespace settings_overlay

namespace FsPackResolution {
void PlayerChose(); // for settings_overlay.cpp; see fs_pack_resolution.h
}
