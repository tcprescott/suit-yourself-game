// A match with others over a room: every computer plays the whole match, and only the players' decisions travel.
// See recomp/docs/online-play.md. Everything here runs on the game's thread.
#pragma once

#include <cstdint>
#include <string>
#include <optional>

#include "abi_bridge.h"
#include "fs_online_auction.h"
#include "netplay/fair.h"
#include "netplay/protocol.h"

namespace OnlineMatch {

// Called by OnlineRoom.
// `number` counts the messages of each player. Those of a player who has left count up to the one before `number`, and with
// `extra` this copy has got some after that, because the server stopped before it could pass them on to everybody.
void Received(uint8_t from, const netplay::Bytes& message, uint32_t number);
void PlayerLeft(uint8_t player, uint32_t number, bool extra);
void RoomLost();

// For somebody who starts to watch, from the host: the match so far (CatchUp in fs_online_catchup.h). Empty without one.
netplay::Bytes ForWatcher();
// On their computer: goes into that match, or, when it is playing it already, to where the match is now.
enum class Followed { Yes, NotYet, No };    // Not yet: ask again when the first turn has begun.
Followed Follow(const netplay::Bytes& match, std::string& problem);
// An arcade game has to end before that can be done.
bool CanFollow();
// The match has had its first turn here.
bool Begun();

// Once a frame, whatever the game is doing.
void EveryFrame();
// While a scene of the menus runs.
void InScene(uint32_t scene);

// Around the match, called by the wrappers in fs_match_log.cpp.
void MatchStarting(CpuContext* ctx);
// False when the match has to stand still in this frame, because something hasn't arrived.
bool BeforeStep(CpuContext* ctx, uint32_t progress);
// A turn is about to begin, within a step.
void TurnBegins(CpuContext* ctx);
void AfterStep(CpuContext* ctx, uint32_t progress);
void MatchEnding();
// Somebody on this computer decided something: Game::ST_PROGRESS_STREAM_DATA.
void Decided(uint32_t data);

// The game looks in its Game::GameLog for what a player elsewhere decided, and then takes it.
void Asked(uint32_t log, int mode, int player);
void Taken(int player);

// The player does something: Game::GameInputUI.
void Acts(CpuContext* ctx, uint32_t input);
// A venture card is chosen: Gm_ChanceBoard.
void DrawCard(uint32_t board, uint32_t place);

// An arcade game opens, and what it gives: Game::ST_MINIGAME_RESULT.
void ArcadeOpens();
void ArcadeEnds(uint32_t result);
// Everybody has chosen in it: the draw that decides what was hidden. Nothing until all players' parts are in, so ask again
// in the next frame.
std::optional<netplay::Hash> ArcadeDrawn();

// The auction in which they bid now, if there is one.
std::optional<OnlineAuction::Now> Auction();
void SendAuction(const netplay::Bytes& what);
void AuctionOver();

bool Playing();
// The time of this seat, which is played here, is up, and its player still has extra time. Tells everybody.
void UseExtraTime(int seat);
// Also while it is still loading.
bool InMatch();
// Which player of the room decides for this seat, or -1 when that is a computer player.
int PlayerOf(int seat);
// The seat, which is played here, concedes with its next decision, so that it happens at the same point everywhere.
void Concede(int seat);

} // namespace OnlineMatch
