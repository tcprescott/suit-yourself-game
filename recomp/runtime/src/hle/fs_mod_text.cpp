// Mods that change the game's words, and each board's default target and opponents.
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "fs_mod_looks.h"
#include "fs_mod_text.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "memory.h"
#include "runtime_log.h"

using namespace FsMods;

namespace {
// Texts from mods live just above the memory the game knows (0x81800000), where WiiCompiled has 2 MiB to spare.
// The menus' messages have one part, and the other table, for what the characters in a match say, has another.
constexpr uint32_t kModTexts = 0x81900000u;
constexpr uint32_t kMenuTextsSize = 0xC0000u, kSpeechSize = 0x3E000u, kForNowSize = 0x2000u;
constexpr uint32_t kMenuMessages = 0x8054BB74u, kSpeech = 0x8054BB88u;  // both in Message::Manager, which stays
constexpr std::size_t kLongestText = 4000;

std::string ReadMessage(uint32_t address) {
    std::string text;
    while (const char c = static_cast<char>(Memory::Read8(address++))) text += c;
    return text;
}

// What the menus suggest for a board: 21 boards (18 and 3 tutorials) with Standard Rules, then the same with Easy
// Rules. Each has nine numbers, of which the first is the target and three are the opponents in Tour mode.
constexpr uint32_t kBoardDefaults = 0x80436240u;
constexpr int kDefaultBoards = 18;

struct Default {        // one of those numbers that mods can change
    uint32_t at;
    int32_t before;     // the game's own
    int32_t after;
};
std::vector<Default> g_defaults;

// Asks about each number, from the game's own. One that something else has written since is left alone.
void ChangeBoardDefaults(bool again) {
    if (g_defaults.empty() != again) {
        std::size_t next = 0;
        for (int row = 0; row < 2 * 21; ++row) {
            const int board = row % 21;
            if (board >= kDefaultBoards) continue;
            const std::string rules = row < 21 ? "standard" : "easy";
            const uint32_t at = kBoardDefaults + static_cast<uint32_t>(row) * 0x24u;
            const auto change = [&](uint32_t address, const auto& ask) {
                const auto now = static_cast<int32_t>(Memory::Read32(address));
                if (!again) g_defaults.push_back({address, now, now});
                Default& number = g_defaults[next++];
                if (now != number.after) return;
                number.after = ask(number.before);
                if (number.after != now) Memory::Write32(address, static_cast<uint32_t>(number.after));
            };
            change(at, [&](int32_t before) {
                auto* host = Listeners("board_target");
                return host ? host->number("board_target", {board + 1.0, rules}, before, 1000, kMostCash) : before;
            });
            for (uint32_t seat = 0; seat < 3; ++seat) {
                change(at + 0xCu + seat * 4, [&](int32_t before) {
                    auto* host = Listeners("board_opponent");
                    if (!host || CharacterName(before).empty()) return before;
                    return CharacterNumber(host->choice("board_opponent", {board + 1.0, rules, seat + 1.0}, CharacterName(before), CharacterNames()));
                });
            }
        }
        WriteLog();
    }
}

// One of the game's two tables of messages, and the part of memory for its texts from mods.
struct Texts {
    uint32_t start, end;
    uint32_t table = 0;
    uint32_t free = 0;                              // from here on nothing is used
    std::unordered_map<uint32_t, uint32_t> own;     // the game's own text for each of ours that is in use
    bool ours(uint32_t address) const { return address >= start && address < end; }
};
Texts g_menuTexts{kModTexts, kModTexts + kMenuTextsSize};
Texts g_speech{kModTexts + kMenuTextsSize, kModTexts + kMenuTextsSize + kSpeechSize};

// Messages that say something else for a moment, such as what an arcade game gives this time.
constexpr uint32_t kForNow = kModTexts + kMenuTextsSize + kSpeechSize;
struct ForNow { uint32_t number, at, own; };
std::vector<ForNow> g_forNow;
uint32_t g_forNowUsed = 0;

uint32_t MessageNode(uint32_t number) {
    const uint32_t buckets = Memory::Read32(kMenuMessages), first = Memory::Read32(kMenuMessages + 4);
    for (uint32_t i = 0; i < buckets; ++i)
        for (uint32_t node = Memory::Read32(first + i * 4); node != 0; node = Memory::Read32(node + 8))
            if (Memory::Read32(node) == number) return node;
    return 0;
}

// Asks about every message, or only about those that were not asked about yet.
void ChangeTexts(Texts& texts, bool again) {
    auto* host = Listeners("text");
    if (!host && !again) return;
    const uint32_t buckets = Memory::Read32(texts.table), first = Memory::Read32(texts.table + 4);
    if (buckets == 0 || Memory::Read32(texts.table + 8) == 0) return;
    // In the order of their numbers, so that a mod sees the same on every PC.
    std::vector<std::pair<uint32_t, uint32_t>> messages;
    for (uint32_t i = 0; i < buckets; ++i)
        for (uint32_t node = Memory::Read32(first + i * 4); node != 0; node = Memory::Read32(node + 8))
            messages.emplace_back(Memory::Read32(node), node);
    std::sort(messages.begin(), messages.end());

    // The game adds to a table in steps, and starts over with an empty one.
    if (std::none_of(messages.begin(), messages.end(), [&](const auto& message) { return texts.ours(Memory::Read32(message.second + 4)); })) {
        texts.free = texts.start;
        texts.own.clear();
    }
    struct Changed { uint32_t node, own; std::string text; };
    std::vector<Changed> wanted;
    std::size_t kept = 0, size = 0;
    for (const auto& [number, node] : messages) {
        const uint32_t address = Memory::Read32(node + 4);
        const bool ours = texts.ours(address);
        if (address == 0 || (ours && !again)) continue;
        uint32_t own = address;
        if (ours) {
            const auto found = texts.own.find(address);
            if (found == texts.own.end()) continue;
            own = found->second;
        }
        const std::string before = ReadMessage(own);
        std::string after = host ? host->text("text", {static_cast<double>(number)}, before, kLongestText) : before;
        if (after == before) {
            if (ours) Memory::Write32(node + 4, own);
            continue;
        }
        after = FsModText::Clean(before, after);
        if (ours && ReadMessage(address) == after) {
            ++kept;
            continue;
        }
        size += after.size() + 1;
        wanted.push_back({node, own, std::move(after)});
    }
    // New texts go after the old ones, which a screen may still be showing. When the room is used up, all move to the
    // start of it.
    if (again && texts.free + size > texts.end) {
        for (const auto& [number, node] : messages) {
            const uint32_t address = Memory::Read32(node + 4);
            if (!texts.ours(address) || std::any_of(wanted.begin(), wanted.end(), [&](const Changed& change) { return change.node == node; })) continue;
            wanted.push_back({node, texts.own[address], ReadMessage(address)});
        }
        kept = 0;
        texts.free = texts.start;
        texts.own.clear();
    }
    for (const Changed& change : wanted) {
        if (texts.free + change.text.size() + 1 > texts.end) {
            RT_LOG(RT_TAG_RUNTIME) << "Mods: no room for more texts" << std::endl;
            // Its old place may be another text's by now.
            Memory::Write32(change.node + 4, change.own);
            continue;
        }
        for (std::size_t i = 0; i <= change.text.size(); ++i)
            Memory::Write8(texts.free + static_cast<uint32_t>(i), static_cast<uint8_t>(change.text.c_str()[i]));
        Memory::Write32(change.node + 4, texts.free);
        texts.own[texts.free] = change.own;
        texts.free += static_cast<uint32_t>(change.text.size()) + 1;
        ++kept;
    }
    WriteLog();
    if (kept != 0 || again) RT_LOG(RT_TAG_RUNTIME) << "Mods: changed " << kept << " of " << messages.size() << " texts" << std::endl;
}
} // namespace

std::string FsMods::MessageNow(uint32_t number) {
    const uint32_t node = MessageNode(number), at = node ? Memory::Read32(node + 4) : 0;
    return at ? ReadMessage(at) : std::string();
}

void FsMods::SetMessageForNow(uint32_t number, const std::string& text) {
    const uint32_t node = MessageNode(number), size = static_cast<uint32_t>(text.size()) + 1;
    if (node == 0 || g_forNowUsed + size > kForNowSize) return;
    const uint32_t at = kForNow + g_forNowUsed;
    for (uint32_t i = 0; i < size; ++i) Memory::Write8(at + i, static_cast<uint8_t>(text.c_str()[i]));
    g_forNow.push_back({number, at, Memory::Read32(node + 4)});
    Memory::Write32(node + 4, at);
    g_forNowUsed += size;
}

void FsMods::PutMessagesBack() {
    // The last first, for a message that was set twice. The table can have been read again since.
    for (auto one = g_forNow.rbegin(); one != g_forNow.rend(); ++one)
        if (const uint32_t node = MessageNode(one->number); node != 0 && Memory::Read32(node + 4) == one->at) Memory::Write32(node + 4, one->own);
    g_forNow.clear();
    g_forNowUsed = 0;
}

void FsMods::TextLoaded(uint32_t table) {
    ChangeBoardDefaults(false);     // here because it runs before any menu
    FsModLooks::ChangeColors();
    // SaveLoad::setupBannerData also reads the menus' messages, into a table on the stack.
    if (table != kMenuMessages && table != kSpeech) return;
    if (table == kMenuMessages) PutMessagesBack();
    Texts& texts = table == kMenuMessages ? g_menuTexts : g_speech;
    texts.table = table;
    ChangeTexts(texts, false);
}

void FsMods::AskAgain() {
    ChangeBoardDefaults(true);
    FsModLooks::ChangeColors();
    PutMessagesBack();
    for (Texts* texts : {&g_menuTexts, &g_speech})
        if (texts->table != 0) ChangeTexts(*texts, true);
}
