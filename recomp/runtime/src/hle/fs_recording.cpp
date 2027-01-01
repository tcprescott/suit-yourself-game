#include "fs_recording.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>

namespace Replay {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace reading {
constexpr int kModeTurnMenu = 4, kModeOtherMenu = 95, kModeQuickSave = 97;

bool Numbers(const std::string& line, const char* name, uint32_t (&out)[4]) {
    const std::size_t at = line.find(name);
    if (at == std::string::npos) return false;
    const char* text = line.c_str() + at + std::strlen(name);
    for (uint32_t& number : out) {
        char* end;
        number = static_cast<uint32_t>(std::strtoull(text, &end, 10));
        if (end == text) return false;
        text = end + 1;
    }
    return true;
}

std::vector<uint8_t> Bytes(const std::string& line, const char* name) {
    std::vector<uint8_t> out;
    std::size_t at = line.find(name);
    if (at == std::string::npos) return out;
    const auto digit = [&](std::size_t i) {
        const char c = i < line.size() ? line[i] : '"';
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    for (at += std::strlen(name); digit(at) >= 0 && digit(at + 1) >= 0; at += 2) out.push_back(static_cast<uint8_t>(digit(at) << 4 | digit(at + 1)));
    return out;
}

bool HasSharedDraws(const std::string& firstLine) { return firstLine.find("\"shared_draws\":true") != std::string::npos; }
// Whether somebody in these match settings played on another computer.
bool OthersPlayed(const std::vector<uint8_t>& settings) {
    constexpr std::size_t kSeat = 4, kSeatSize = 0x84, kUsed = 0, kElsewhere = 0x5C;
    for (std::size_t seat = kSeat; seat < kSeat + 4 * kSeatSize; seat += kSeatSize) {
        const auto set = [&](std::size_t at) { return std::any_of(settings.begin() + at, settings.begin() + at + 4, [](uint8_t byte) { return byte != 0; }); };
        if (set(seat + kUsed) && set(seat + kElsewhere)) return true;
    }
    return false;
}
} // namespace reading
using namespace reading;

// Why a log can't be played again, by its first line, or nothing. Only a log with the start of its match can. A match that
// was saved in the very first turn and went on later has none either, and only its settings tell.
std::string WhyNot(const std::string& firstLine) {
    constexpr std::size_t kResumed = 0x234;    // four bytes of the match settings
    const std::vector<uint8_t> settings = Bytes(firstLine, "\"settings\":\"");
    if (firstLine.find("\"shared_draws\":false") != std::string::npos) return "it is the log of a replay, or of an online match that you joined later to watch";
    if (firstLine.find("\"from_the_beginning\":true") == std::string::npos || settings.size() != kMatchSettingsSize ||
        !std::all_of(settings.begin() + kResumed, settings.begin() + kResumed + 4, [](uint8_t byte) { return byte == 0; }))
        return "its log doesn't have the start of the match. It went on from a quick save, or the log was switched on later";
    if (!HasSharedDraws(firstLine) && OthersPlayed(settings)) return "it is an online match from an older version, which didn't keep what the players drew together";
    return {};
}

std::string Read(const std::filesystem::path& path, Recording& out) {
    std::ifstream file(path, std::ios::binary);
    return Read(file, out);
}

std::string Read(std::istream& file, Recording& out) {
    std::string line;
    if (!std::getline(file, line)) return "it can't be read";
    if (std::string why = WhyNot(line); !why.empty()) return why;
    if (HasSharedDraws(line)) out.shared.emplace();
    struct Size {
        std::size_t decisions, audience;
        SharedLog::Recorded::Size shared;
    };
    std::map<uint32_t, Size> turns;    // what there was when each turn began, by the number of decisions before it
    out.settings = Bytes(line, "\"settings\":\"");
    if (!Numbers(line, "\"seed\":[", out.seed)) return "it has no match settings";
    if (const std::size_t at = line.find("\"trade_offers\":"); at != std::string::npos) out.tradeOffers = std::atoi(line.c_str() + at + std::strlen("\"trade_offers\":"));
    const std::vector<uint8_t> setup = Bytes(line, "\"match_setup\":\"");
    out.setup.assign(setup.begin(), setup.end());
    while (std::getline(file, line)) {
        if (out.shared) {
            if (const auto turn = SharedLog::TurnIn(line)) turns.insert_or_assign(*turn, Size{out.decisions.size(), out.audience.size(), out.shared->size()});
            if (const auto back = SharedLog::BackIn(line)) {
                // Everybody played this turn again, as the host had it.
                const auto turn = turns.find(*back);
                if (turn == turns.end()) break;    // The log hasn't got it, after a break in the connection.
                out.decisions.resize(turn->second.decisions);
                out.audience.resize(turn->second.audience);
                out.shared->cut(turn->second.shared, *back);
                // Who conceded in it has still done so.
                for (auto& [decisions, player] : out.conceded) decisions = std::min(decisions, out.decisions.size());
            }
            out.shared->add(line);
        }
        if (const std::size_t at = line.find("\"event\":\"concede\",\"player\":"); at != std::string::npos)
            out.conceded.emplace_back(out.decisions.size(), line[at + std::strlen("\"event\":\"concede\",\"player\":")] - '1');
        if (const char* const opens = "\"event\":\"arcade_opens\",\"seed\":"; line.find(opens) != std::string::npos)
            out.arcades.push_back(static_cast<uint32_t>(std::strtoul(line.c_str() + line.find(opens) + std::strlen(opens), nullptr, 10)));
        if (const auto votes = FsAudience::FromLog(line)) out.audience.push_back(*votes);
        if (line.find("\"event\":\"decision\"") == std::string::npos) continue;
        Recorded next{};
        const std::vector<uint8_t> data = Bytes(line, "\"data\":\"");
        if (data.size() != kDecisionSize || !Numbers(line, "\"random\":[", next.random)) break;    // the last line may be cut off
        std::copy(data.begin(), data.end(), next.data);
        next.frame = static_cast<uint32_t>(std::strtoul(line.c_str() + std::strlen("{\"frame\":"), nullptr, 10));
        out.decisions.push_back(next);
    }
    // A match that ended in a quick save stops in the turn menu instead, where the players can go on with it.
    if (!out.decisions.empty() && Mode(out.decisions.back()) == kModeQuickSave) {
        const auto inMenus = [](int mode) { return mode == kModeQuickSave || mode == kModeOtherMenu || mode == kModeTurnMenu; };
        while (!out.decisions.empty() && inMenus(Mode(out.decisions.back()))) out.decisions.pop_back();
    }
    return out.decisions.empty() ? "nobody decided anything in it" : "";
}

} // namespace Replay
