// What the menus offer as the time for a turn in an online match, and how they write it. See fs_online_timer.h.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <string>

#include "fs_game_menu.h"

namespace OnlineTimer {

// In seconds; 0 is no limit. A preset file can have any other number.
inline constexpr std::array kChoices = {0, 30, 60, 120, 180};
// Among strangers, somebody who just stops playing shouldn't stop everybody.
inline constexpr int kInPublic = 120;

// Extra time, which is used by itself when a player's time is up. Everybody starts with one and gets another whenever
// they have played some turns. It can be used once in a turn.
inline constexpr std::array kExtraChoices = {0, 60, 120, 180};    // seconds; 0 is none at all
inline constexpr std::array kEveryChoices = {2, 4, 6, 8};         // turns
inline constexpr int kExtra = 120, kEvery = 4, kMostSaved = 3;

// "2:05"
inline std::string Digits(int seconds) {
    char text[16];
    std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    return text;
}

// "None", "30 s", "1:30 min", "2 min"
inline std::string LimitText(int seconds) {
    if (seconds == 0) return FsGameMenu::Words("None", "Aucune", "No");
    if (seconds < 60) return std::to_string(seconds) + " s";
    return (seconds % 60 == 0 ? std::to_string(seconds / 60) : Digits(seconds)) + " min";
}

// The next choice up or down. 0 is a click, which goes around.
template <std::size_t N>
int NextChoice(const std::array<int, N>& choices, int now, int by) {
    constexpr int count = static_cast<int>(N);
    int at = static_cast<int>(std::ranges::lower_bound(choices, now) - choices.begin());
    const bool between = at == count || choices[static_cast<std::size_t>(at)] != now;    // from a file
    if (by == 0) return choices[static_cast<std::size_t>((at + (between ? 0 : 1)) % count)];
    if (!between || by < 0) at += by;
    return choices[static_cast<std::size_t>(std::clamp(at, 0, count - 1))];
}

// "every 4 turns"
inline std::string EveryText(int turns) {
    using FsGameMenu::Words;
    return Words("every ", "tous les ", "cada ") + std::to_string(turns) + Words(" turns", " tours", " turnos");
}

} // namespace OnlineTimer
