// Party mode: the match that is set up on a phone. It fills in the game's settings for a match "With friends" and goes
// straight to where the game starts it. Only for fs_party.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct CpuContext;

namespace FsPartySetup {

struct Player {
    bool here = false;        // someone has this controller
    std::string name;         // UTF-8, or empty
    int character = -1;       // -1: any
};
using Players = std::array<Player, 4>;    // by controller

enum class Stage {
    None,     // a match, or a screen on the way to one
    Title,    // the title screen, or no save is chosen yet
    Menus,    // a match can be set up
};
Stage Now();

// Once in each frame, before the buttons are read.
void EveryFrame(CpuContext* ctx, const Players& players);
// The state for the phone with this controller, as the members of a JSON object after "t".
std::string Describe(int controller, bool lead, const Players& players);

// The custom boards to choose from, in one or more messages for a phone. The version changes with them.
const std::vector<std::string>& CustomBoardNames(int* version);

// What the phones ask for. These check everything themselves, and ignore what can't be.
void Begin();                                           // from the title screen to the menus
void Set(const std::string& what, int value);           // "board", "easy", "target" or "broke"
bool Playable(int character);
void Start();

// Whether the game should press A on its way through the title screen in this frame.
bool PressesA();

} // namespace FsPartySetup
