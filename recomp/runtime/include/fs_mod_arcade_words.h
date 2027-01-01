// What the settings of all arcade games share: asking mods, and putting the new numbers into the game's own words.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "fs_mods_shared.h"
#include "memory.h"

namespace FsMods {

// Asks about one setting after another for the player in turn. Not `on` when no mod listens.
class ArcadeSettings {
public:
    ArcadeSettings() : host_(Listeners("arcade_setting")), player_(Memory::Read32(kCurrentPlayer)) {}
    bool on() const { return host_ != nullptr && player_ < kPlayerCount; }
    int32_t ask(const char* name, int32_t number, int32_t high) {
        const int32_t after = host_->number("arcade_setting", {scripting::Player{static_cast<int>(player_)}, std::string(name)}, number, 0, high);
        changed_ = changed_ || after != number;
        return after;
    }
    bool changed() const { return changed_; }
    // From 1, as the game shows it.
    int32_t level() const { return static_cast<int32_t>(Memory::Read32(PlayerAddress(static_cast<int>(player_)) + 0x400u)) + 1; }

private:
    scripting::Host* host_;
    uint32_t player_;
    bool changed_ = false;
};

// Takes the "(50<g> x your level)" out of a text, which every language has, and puts something else there. A text without
// it gets that at the end of its first line.
inline std::string InBrackets(std::string text, const std::string& instead) {
    const std::size_t from = text.find('('), to = from == std::string::npos ? from : text.find(')', from);
    if (to != std::string::npos) {
        std::size_t start = from;
        if (instead.empty()) start = from >= 3 && text.compare(from - 3, 3, "<n>") == 0 ? from - 3 : from > 0 && text[from - 1] == ' ' ? from - 1 : from;
        return text.replace(start, to + 1 - start, instead);
    }
    if (instead.empty()) return text;
    const std::size_t line = text.find("<n>");
    return text.insert(line == std::string::npos ? text.size() : line, " " + instead);
}

inline void ShowPercent(uint32_t message, int32_t percent) {
    if (const std::string text = MessageNow(message); !text.empty()) SetMessageForNow(message, InBrackets(text, "(" + std::to_string(percent) + "%)"));
}
inline void HideBrackets(uint32_t message) {
    if (const std::string text = MessageNow(message); !text.empty()) SetMessageForNow(message, InBrackets(text, ""));
}

} // namespace FsMods
