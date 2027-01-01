// See fs_audience.h.
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#include "fs_audience.h"

#include <algorithm>
#include <utility>

#include "fs_game_menu.h"
#include "fs_match_log.h"
#include "fs_mod_cards.h"
#include "fs_mod_memory.h"
#include "fs_mods_shared.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_party.h"
#include "fs_replay.h"
#include "memory.h"

namespace FsAudience {
namespace {
// Keys in the memory of mods. Theirs are made from names, so one of theirs is in here once in many millions.
constexpr uint32_t kKeys = 0xA0D1E500u, kCards = kKeys + 0xF0, kLastNumber = kKeys + 0xFF;    // the words of a question come first
constexpr std::size_t kMostWords = 70;
constexpr uint32_t kTurnCount = FsMods::kBoard + 0x53FCu;

bool IsPlaying(int player) {
    const uint32_t at = FsMods::PlayerAddress(player);
    return Memory::Read8(at + 0x470u) != 0 && static_cast<int32_t>(Memory::Read32(at + 0x464u)) <= 0;
}

std::optional<Kept> Open() {
    std::vector<uint32_t> words;
    while (words.size() < kMostWords) {
        const auto word = FsModMemory::Recall(kKeys + static_cast<uint32_t>(words.size()));
        if (!word) break;
        words.push_back(static_cast<uint32_t>(*word));
    }
    return words.empty() ? std::nullopt : Unpack(words);
}
void Forget() {
    for (uint32_t i = 0; i < kMostWords; ++i) FsModMemory::Remember(kKeys + i, std::nullopt);
}
bool Keep(const Kept& kept) {
    Forget();
    const std::vector<uint32_t> words = Pack(kept);
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (FsModMemory::Remember(kKeys + static_cast<uint32_t>(i), static_cast<int32_t>(words[i]))) continue;
        Forget();
        return false;
    }
    return true;
}

std::string NameOf(const std::variant<std::string, scripting::Player>& choice) {
    const auto* player = std::get_if<scripting::Player>(&choice);
    return player ? MatchLog::PlayerName(player->index) : std::get<std::string>(choice);
}

Votes Count(const Kept& kept) {
    if (OnlineMatch::Playing()) return OnlineMatch::AudienceVotes(kept.number).value_or(Votes{});
    if (const auto recorded = Replay::AudienceVotes(kept.number)) return *recorded;
    return FsParty::CountVotes(kept.number);
}
} // namespace

bool Reserved(uint32_t key) { return (key & 0xFFFFFF00u) == kKeys; }

bool Ask(const scripting::Question& question) {
    if (FsModMemory::Recall(kKeys)) return false;
    Kept kept{static_cast<uint32_t>(FsModMemory::Recall(kLastNumber).value_or(0)) + 1, 0, false, question};
    int turns = question.turns;
    for (int i = 0; question.turns == 0 && i < static_cast<int>(FsMods::kPlayerCount); ++i) turns += IsPlaying(i);
    kept.closes = static_cast<int32_t>(Memory::Read32(kTurnCount)) + 1 + std::max(turns, 1);
    if (!FsModMemory::Remember(kLastNumber, static_cast<int32_t>(kept.number)) || !Keep(kept)) return false;
    if (Now() && FsParty::Audience() > 0) FsParty::ShowLine(FsGameMenu::Words("Audience", "Public", "Público"), question.text);
    return true;
}

bool GiveCard(int player, int card) {
    const uint32_t key = kCards + static_cast<uint32_t>(player);
    return FsModCards::Works(card) && !FsModMemory::Recall(key) && FsModMemory::Remember(key, card);
}
int TakeCard(int player) {
    const uint32_t key = kCards + static_cast<uint32_t>(player);
    const int card = FsModMemory::Recall(key).value_or(0);
    if (card != 0) FsModMemory::Remember(key, std::nullopt);
    return card >= 1 && card <= scripting::kVentureCards && FsModCards::Works(card) ? card : 0;
}

void TurnBegins(int32_t turn) {
    auto kept = Open();
    if (!kept) return Forget();    // what is there is no question
    if (kept->due || turn < kept->closes) return;
    kept->due = true;
    Keep(*kept);
}

bool Ready() {
    if (FsModMemory::Recall(kKeys + 2) != 1) return true;
    const auto kept = Open();
    if (!kept) return true;
    if (OnlineMatch::CountsAudience()) OnlineMatch::SendAudienceVotes(kept->number, OnlineMatch::AudienceVotes(kept->number).value_or(FsParty::CountVotes(kept->number)));
    return OnlineMatch::AudienceVotes(kept->number).has_value();
}

void BeforeStep(CpuContext* ctx) {
    if (FsModMemory::Recall(kKeys + 2) != 1) return;
    const auto kept = Open();
    Forget();
    if (!kept) return;
    const Votes votes = Count(*kept);
    std::vector<bool> possible;
    for (const auto& choice : kept->question.choices) {
        const auto* player = std::get_if<scripting::Player>(&choice);
        possible.push_back(player == nullptr || IsPlaying(player->index));
    }
    const std::size_t chosen = Winner(votes, possible, (FsModMemory::Chance() ^ kept->number * 0x9E3779B97F4A7C15u) * 0xBF58476D1CE4E5B9u >> 32);
    const auto& choice = kept->question.choices[chosen];
    const auto* player = std::get_if<scripting::Player>(&choice);
    {
        const MatchLog::Step step("audience", {{"question", static_cast<int>(kept->number)}, {kVotesFor[0], votes[0]}, {kVotesFor[1], votes[1]}, {kVotesFor[2], votes[2]}, {kVotesFor[3], votes[3]}});
        if (auto* host = FsMods::Listeners("audience_chose")) {
            host->tell("audience_chose", {kept->question.name, player ? scripting::Argument(*player) : scripting::Argument(static_cast<double>(chosen + 1))}, votes[chosen]);
            FsMods::WriteLog();
            FsModCards::ShowCash(ctx);
        }
    }
    if (votes[chosen] == 0) return;
    const std::string tag = FsGameMenu::Words("Audience", "Public", "Público"), line = FsGameMenu::Words("The choice is: ", "Le choix : ", "Elección: ") + NameOf(choice);
    if (OnlineMatch::Playing()) OnlineRoom::Tell(line, "Audience");
    else FsParty::ShowLine(tag, line);
    FsParty::TellAudience(NameOf(choice), votes[chosen]);
}

std::optional<Poll> Now() {
    if (!FsModMemory::InMatch() || Replay::Playing() || (OnlineMatch::Playing() && !OnlineMatch::CountsAudience())) return std::nullopt;
    const auto kept = Open();
    if (!kept || kept->due) return std::nullopt;
    Poll poll{kept->number, kept->closes, kept->question.text, {}};
    for (const auto& choice : kept->question.choices) poll.choices.push_back(NameOf(choice));
    return poll;
}

} // namespace FsAudience
