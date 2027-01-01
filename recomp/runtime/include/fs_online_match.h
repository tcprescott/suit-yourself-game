// A match with others over a room: every computer plays the whole match, and only the players' decisions travel.
// See recomp/docs/online-play.md. Everything here runs on the game's thread.
#pragma once

#include <cstdint>
#include <string>
#include <optional>
#include <vector>

#include "abi_bridge.h"
#include "fs_audience_vote.h"
#include "fs_online_auction.h"
#include "netplay/fair.h"
#include "netplay/protocol.h"

namespace OnlineMatch {

// The draw for the turn order, which anyone may move along, and windows that also close by themselves, sooner or later
// on another computer. So these decisions can be missing or come too often, and they change nothing else.
constexpr bool IsWindow(int mode) { return mode == 2 || mode == 124 || mode == 132; }
// These don't have to come in the same order everywhere, so they aren't counted. In an auction the host says what counts.
constexpr bool IsLoose(int mode) { return IsWindow(mode) || mode == OnlineAuction::kMode; }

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
// For tests, when the match has come to another mode: goes to an arcade game, a venture card or an auction, if a switch says so.
void ForTests(CpuContext* ctx, uint32_t progress, int mode, uint32_t turn);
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
// The cards that can still be under this place, or none if it has one already. `taken` gets how many places have been chosen.
std::vector<uint8_t> CardsLeft(uint32_t board, uint32_t place, uint32_t* taken = nullptr);
// Takes away the cards that the game laid out under all other places, until one is drawn for them.
void HideCards();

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
// A bid that everybody gets. Does nothing in a replay.
void BidCounts(int bidder, uint32_t price);

// The votes of the audience on the question with this number, which the host counts: whether that is done here, the host's
// message to everybody, and what has arrived.
bool CountsAudience();
void SendAudienceVotes(uint32_t number, const FsAudience::Votes& votes);
std::optional<FsAudience::Votes> AudienceVotes(uint32_t number);

bool Playing();
// Whether the match that is played here was online from its first turn on, and not joined later to watch it.
bool FromTheStart();
// The match log is about to close.
void LogEnds();
// The time of this seat, which is played here, is up, and its player still has extra time. Tells everybody.
void UseExtraTime(int seat);
// Also while it is still loading.
bool InMatch();
// Which player of the room decides for this seat, or -1 when that is a computer player.
int PlayerOf(int seat);
// The seat, which is played here, concedes with its next decision, so that it happens at the same point everywhere.
void Concede(int seat);

} // namespace OnlineMatch
