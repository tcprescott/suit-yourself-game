// Suit Yourself > Replays: the matches that can be played again, with who played and how each ended. It is a list with
// details (fs_list_panel.h). fs_replay.h plays them, and fs_replay_about.h reads what is shown.
#include "fs_own_screens.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "fs_list_panel.h"
#include "fs_match_entry.h"
#include "fs_match_log.h"
#include "fs_replay.h"
#include "fs_replay_about.h"
#include "runtime_config.h"

namespace FsOwnScreens {
using FsGameMenu::Words;
namespace ReplayList {    // named, because the runtime's files are compiled together

struct Listed {
    Replay::Match match;
    Replay::About about;
};

Replay::About Read(const std::string& path) {
    constexpr std::streamoff kEnd = 16384;    // the last turns; a line with the standings has less than 1 KB
    std::ifstream file(RuntimeConfigFile::PathFromUtf8(path), std::ios::binary);
    std::string first, end;
    std::getline(file, first);
    file.clear();
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size > 0) {
        file.seekg(std::max<std::streamoff>(0, size - kEnd));
        end.resize(static_cast<size_t>(std::min(size, kEnd)));
        file.read(end.data(), static_cast<std::streamsize>(end.size()));
        end.resize(static_cast<size_t>(std::max<std::streamsize>(0, file.gcount())));
    }
    return Replay::AboutLog(first, end);
}

// Asked in every frame, but the folder is only read now and then, and each log once.
const std::vector<Listed>& Matches() {
    using Clock = std::chrono::steady_clock;
    static std::vector<Listed> list;
    static Clock::time_point asked, read;
    static bool ever = false;
    const Clock::time_point now = Clock::now();
    const bool opened = !ever || now - std::exchange(asked, now) > std::chrono::seconds(1);
    asked = now;
    if (!opened && now - read < std::chrono::seconds(5)) return list;
    ever = true;
    read = now;
    std::vector<Listed> fresh;
    for (Replay::Match& match : Replay::Matches()) {
        const auto known = std::ranges::find(list, match.path, [](const Listed& listed) { return listed.match.path; });
        // After a while away the same log may have gone on, if it was being written then.
        Replay::About about = known == list.end() || opened ? Read(match.path) : known->about;
        fresh.push_back({std::move(match), std::move(about)});
    }
    list = std::move(fresh);
    return list;
}

std::string Written(const char* format, const std::tm& time) {
    char text[32];
    return {text, std::strftime(text, sizeof text, format, &time)};
}
// "Today", "Yesterday" or a date, and the time of the day.
std::string When(std::time_t time) {
    if (time == 0) return {};
    const std::time_t now = std::time(nullptr);
    std::tm today = *std::localtime(&now), yesterday = today;
    yesterday.tm_mday -= 1;
    yesterday.tm_hour = 12;
    yesterday.tm_isdst = -1;
    std::mktime(&yesterday);
    const std::tm then = *std::localtime(&time);
    const auto same = [&](const std::tm& day) { return day.tm_year == then.tm_year && day.tm_yday == then.tm_yday; };
    const std::string day = same(today) ? Words("Today", "Aujourd'hui", "Hoy") : same(yesterday) ? Words("Yesterday", "Hier", "Ayer") : Written("%Y-%m-%d", then);
    return day + Written(" %H:%M", then);
}

FsListPanel::Entry Line(const Listed& listed) {
    using FsListPanel::Tone;
    const auto& [match, about] = listed;
    FsListPanel::Entry entry{.key = match.path, .name = about.board.empty() ? match.name : about.board, .mark = When(about.time)};
    entry.under = entry.mark;
    std::vector<size_t> order{0, 1, 2, 3};
    std::ranges::stable_sort(order, [&](size_t a, size_t b) { return about.worth[a] > about.worth[b]; });
    std::string players;
    for (const size_t i : order) {
        if (about.names[i].empty()) continue;
        players += (players.empty() ? "" : "\n") + about.names[i] + (about.worth[i] != 0 ? ": " + std::to_string(about.worth[i]) : "");
    }
    entry.texts.push_back({Words("Net worth at the end", "Fortune à la fin", "Patrimonio final"), players, Tone::Soft});
    if (about.target > 0)
        entry.texts.push_back({Words("Rules", "Règles", "Reglas"), (about.easy ? Words("Easy Rules", "Règles simples", "Reglas sencillas") : Words("Standard Rules", "Règles standard", "Reglas normales")) +
                                   ", " + Words("target ", "objectif ", "objetivo ") + std::to_string(about.target), Tone::Soft});
    if (about.turns > 0) entry.texts.push_back({Words("Turns", "Tours", "Turnos"), std::to_string(about.turns), Tone::Soft});
    entry.actions.push_back({Words("Watch", "Regarder", "Ver"), [path = match.path] { if (Replay::PlayNext(path, true)) FsMatchEntry::Request(); }});
    return entry;
}
} // namespace ReplayList

const FsGameMenu::Screen& Replays() {
    static const FsListPanel::List list{
        .entries = [](int) {
            std::vector<FsListPanel::Entry> lines;
            for (const ReplayList::Listed& listed : ReplayList::Matches()) lines.push_back(ReplayList::Line(listed));
            return lines;
        },
        .below = [] {
            const bool on = MatchLog::IsOn();
            return std::vector<FsListPanel::Action>{{Words("Record matches: ", "Enregistrer les parties : ", "Grabar partidas: ") + (on ? Words("on", "oui", "sí") : Words("off", "non", "no")),
                                                     [on] { MatchLog::SetOn(!on); }}};
        },
        .help = [] {
            return MatchLog::IsOn() ? Words("Your last ten matches, to watch again.", "Vos dix dernières parties, à revoir.", "Tus últimas diez partidas, para verlas otra vez.")
                                    : Words("Your next matches aren't recorded.", "Vos prochaines parties ne sont pas enregistrées.", "Tus próximas partidas no se graban.");
        },
        .empty = [](int) {
            return MatchLog::IsOn() ? Words("Matches that you play from now on appear here.", "Vos prochaines parties apparaîtront ici.", "Aquí aparecerán tus próximas partidas.")
                                    : Words("Turn on \"Record matches\" to watch your next matches again.", "Activez « Enregistrer les parties » pour revoir vos prochaines parties.",
                                            "Activa \"Grabar partidas\" para volver a ver tus próximas partidas.");
        }};
    static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Replays", "Rediffusions", "Repeticiones"); }, .parent = &OwnMenu()});
    return screen;
}
} // namespace FsOwnScreens
