// The player's own Miis: brings them in from a Wii's or Dolphin's files and gives them to the game.
#pragma once

#include <string>
#include <vector>

namespace mii { struct Mii; }

union SDL_Event;

namespace FsMiis {
void Load();                                               // once, before the game starts
void HandleEvent(const SDL_Event& event);                  // files dropped on the window
void DrawSettings();                                       // the "Miis" menu in the menu bar (F10)
void DrawNotice();                                         // what the last import did, for a few seconds
void UpdateGame();                                         // gives the game the latest Miis
std::string SaveMii(mii::Mii& mii);                        // a changed Mii, or a new one; an error or nothing

struct Changes {
    unsigned count = 0;     // how often the Miis have changed
    int savedSlot = -1;     // where the last change put a Mii from the Mii maker, if that is what it was
};
Changes LatestChanges();

// For the screens in the game's menus (fs_own_miis.cpp).
struct Own {
    int slot;
    std::string name;
};
std::vector<Own> List();
bool Usable();                                             // false: the file with the Miis is damaged
void Change(int slot);                                     // opens the Mii maker with it
bool Remove(int slot);
bool HasDolphin();                                         // looks for Dolphin's Miis
void AddFromDolphin();                                     // the notice says what came of it
void AddFromFile();                                        // opens the system's file window
} // namespace FsMiis
