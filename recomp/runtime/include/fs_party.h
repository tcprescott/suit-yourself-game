// Party mode: phones as controllers. A phone opens a web page, joins with a code and takes the place of one of the four
// controllers. Its buttons work everywhere, and when a match waits for that player, the phone shows the choices
// themselves. The connection is netplay::Client, the messages are libs/party; see recomp/docs/party-mode.md.
//
// Everything here runs on the game thread.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "fs_audience_vote.h"

struct CpuContext;

namespace FsParty {

// Once in each frame, before the buttons are read.
void EveryFrame(CpuContext* ctx);
// Whether phones can join. Unless FsPartyJoin knows better, everybody then has a controller of
// their own, and the keyboard plays for those without a phone.
bool On();
// Whether a phone holds controller 0 to 3, and the Wii Remote buttons it presses in this frame.
bool Holds(int controller);
// How many phones that are there now play for this player of the match. Two are a team.
int PhonesOf(int player);
uint32_t Buttons(int controller);
// The audience: how many phones are there that have no place, their votes on a question of FsAudience::Now, also when it has
// just closed, and what the result was, for them to see.
int Audience();
FsAudience::Votes CountVotes(uint32_t number);
void TellAudience(const std::string& chosen, int votes);
// The controller whose phone is away while the match waits for it, or -1. The keyboard plays for it meanwhile.
int Orphan();

// A screen of a match waits for its player, who pressed nothing. `ui` is a Game::GameInputUI. True when the phone
// answered it.
bool Answer(CpuContext* ctx, uint32_t ui);
// For the functions that have the game's wrappers, right before the game's own: Game::MenuWindowUI::Open in fs_seats.cpp
// and SetSelector in fs_saved_matches.cpp. They note what a menu says.
void MenuOpens(const CpuContext* ctx);
void MenuGetsLine(const CpuContext* ctx);

// The "Phones" window of the menu bar (F10).
void DrawSettings();

// ---- hle/fs_party_screen.cpp ----

// Draws the code on the screen where everyone joins (fs_party_join.h), and in a match when somebody wants it. Once in
// each frame of the window.
void Draw();
void BetweenFrames();    // for its font
bool ShowsCode();             // during a match; off when one begins
void ShowCode(bool shows);
// A line in the match that goes away by itself, in the color of a player (0 to 3).
void ShowLine(const std::string& who, const std::string& what, int player = -1);

// ---- hle/fs_party_art.cpp ----

// The game's own small pictures, one message for a phone each; none when the disc can't be read.
const std::vector<std::string>& Art();
// The one for a square of the board, or an empty name.
std::string ArtOfSquare(int square);

// ---- what it shows ----

struct Room {
    std::string code;       // empty: not connected yet
    std::string address;    // of the page: "https://example.org"
    std::string problem;    // in words, or empty
    bool match = false;     // a match is being played
    bool shut = false;      // no new phones
    bool arcade = false;    // an arcade game, which fills the screen
    struct Place {
        bool taken = false, away = false;
        std::string name;                   // the team's, if several people share it
        int phones = 0;                     // that are there now
        std::vector<std::string> people;    // everyone's own name
    };
    std::array<Place, 4> places;
};
void OpenRoom();
void CloseRoom();
// Takes the place away from the phone of controller 0 to 3. New phones can't join from then on, or it would be back at once.
void RemovePhone(int controller);
void LetNewPhones(bool join);
void SeatsChanged();    // somebody without a phone took a place or left it
Room Look();

} // namespace FsParty
