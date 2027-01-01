// Who plays a seat in a match: a person, the computer, or somebody on another machine. A seat can change hands at any
// moment, also in the middle of a turn, and a player can concede. See recomp/docs/seats.md.
//
// Everything here runs on the game's thread, between the game's frames or inside one, and never while a screen is
// drawn. Seats count from 0. A change takes effect in the next frame at the earliest; when the seat is deciding
// something that can't change hands halfway, it waits for a moment where it can.
#pragma once

#include <cstdint>

struct CpuContext;

namespace FsSeats {

enum class Plays {
    Nobody,
    Person,
    Computer,     // a computer player from the start
    StandIn,      // the computer, for a player who can take the seat back
    Conceded,     // the computer, until the match is over
    Elsewhere,    // the decisions come from another machine, whoever makes them there
};
Plays Who(int seat);

// The computer plays the seat from its next decision on, until TakeBack. What is open and can be cancelled is, and
// the computer decides anew; an answer that is due now is the computer's. Works on a seat that is played elsewhere
// too, for the one machine that takes it over; on the others it stays Elsewhere.
bool HandOver(int seat);
// Gives the seat back to whoever had it before HandOver. In the seat's own turn that is at its next turn menu.
bool TakeBack(int seat);
// The computer makes only the decision that the seat is asked for now, for a player whose time is up. Rolling the
// dice counts as one decision, and so do the whole walk, and a whole deal. False when nothing is asked of the seat.
bool DecideOnce(int seat);
// The computer plays the rest of the seat's own turn, which its player can't stop. They have the seat back when the next
// turn begins, whoever's that is.
bool FinishTurn(int seat);
// An arcade game is about to open. In an online match, a stand-in plays it by pressing buttons as its player would.
void ArcadeOpens();
// The buttons that the game gets from a controller, which are the stand-in's then. `shared` is for all players.
uint32_t Buttons(int controller, bool shared, uint32_t buttons);
// Whether the computer decides now because of one of these two.
bool TimeIsUp(int seat);
// The player gives up: the computer plays the seat to the end, and it comes last. The match ends at once when only
// one player who did not concede is left, or no person. On every machine of a match, at the same decision.
bool Concede(int seat);
// The same at once, for an online match, where all computers have to do it after the same decision.
void ConcedeNow(int seat);
bool Conceded(int seat);
// Whether the match is over because of that. Not every machine of the match gets here after the same decision.
bool ConcededMatch();
// The seat is a computer player's of this machine from now on, for good: its player is gone. What they had open is
// cancelled first, because the computer has no plan for the rest of somebody else's walk.
void GiveAway(int seat);
// While a player chooses, such as whether to buy a shop, a button opens their card in the corner. The game never switches
// that off for a computer player. So it has to be off before a seat becomes one for good, or from then on the panel in the
// corner takes every answer of a computer for that button, and flickers. Does nothing outside of that seat's own turn.
void CloseShortcut(int seat);
// Whether a seat that was given away is still leaving what its player had open.
bool BacksOut();
// The turn begins again from a kept state, so nothing is open any more that somebody could be leaving.
void TurnAgain();

// The seat that the game waits for now, or -1.
int Deciding();

// Around the match and its frames (fs_match_log.cpp).
void MatchStarting();
void BeforeFrame(CpuContext* ctx, uint32_t progress);
// The match has no frames of its own while an arcade game runs. In an online match, a seat can be handed over then too.
void DuringArcade();
void MatchEnding();

// Whether computer players wait a few turns before they offer the same player another trade.
bool ComputersWait();
void SetComputersWait(bool wait);

// The "Players" window, opened from the menu bar (F10).
void DrawWindow();

} // namespace FsSeats
