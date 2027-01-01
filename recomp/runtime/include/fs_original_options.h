// The settings of the game's own options, for screens of ours; see hle/fs_original_options.cpp. "Chat speed" is
// fs_chatter.h. All of them count from 0, as the game shows them.
#pragma once

#include <cstdint>

struct CpuContext;

namespace FsOriginalOptions {
int Pace();    // "Game speed": Normal, Fast, A blur!
void SetPace(int pace);
int Music();   // 0 to 4
void SetMusic(int volume);
int Effects();
void SetEffects(int volume);

// ---- For fs_game_menu.cpp, on the game's thread ----
void EachFrame(CpuContext* ctx);    // hands what was set to the game
// When a screen closes: writes the save if something was set. True while that takes; the scene has to stay until then.
bool Saving(CpuContext* ctx, uint32_t scene);
} // namespace FsOriginalOptions
