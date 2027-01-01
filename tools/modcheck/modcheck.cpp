// Tries mods without the game, as the mod editor does, and says what they changed. See README.md.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "fs_mod_check.h"
#include "fs_mod_events.h"

namespace fs = std::filesystem;

namespace {

struct Script { std::string name, source; };

std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The parts of a page between ```lua and ```.
void FromPage(const fs::path& path, std::vector<Script>& out) {
    std::ifstream file(path);
    std::string line, source;
    int number = 0, start = 0;
    while (std::getline(file, line)) {
        ++number;
        if (start == 0 && line.starts_with("```lua")) {
            start = number;
            source.clear();
        } else if (start != 0 && line.starts_with("```")) {
            out.push_back({path.filename().string() + ", line " + std::to_string(start), source});
            start = 0;
        } else if (start != 0) {
            source += line + "\n";
        }
    }
}

void Find(const fs::path& path, std::vector<Script>& out) {
    if (fs::is_directory(path)) {
        std::set<fs::path> inside;
        for (const auto& entry : fs::directory_iterator(path)) inside.insert(entry.path());
        for (const auto& each : inside)
            if (fs::is_directory(each) || each.extension() == ".luau" || each.extension() == ".md") Find(each, out);
    } else if (path.extension() == ".md") {
        FromPage(path, out);
    } else {
        out.push_back({path.filename() == "mod.luau" ? path.parent_path().filename().string() : path.filename().string(), Read(path)});
    }
}

// Tries one mod. Returns whether it works, and with `strict` also whether there is nothing to say about it.
bool Try(const Script& script, bool strict) {
    ModCheck::Check check(script.name, script.source);
    while (!check.step(1000)) {}
    const ModCheck::Report& report = check.report();
    // The documentation also shows scripts that run but do the wrong thing. The check has to notice those.
    const bool wrong = strict && script.source.starts_with("-- Wrong");
    const bool works = report.good() && !report.handled.empty() && (!strict || report.findings.empty() != wrong);
    std::printf("%s %s\n", works ? "ok  " : "FAIL", script.name.c_str());
    for (const auto& finding : report.findings)
        std::printf("       %s%s%s\n", finding.error ? "" : "hint: ", finding.line > 0 ? ("line " + std::to_string(finding.line) + ": ").c_str() : "", finding.words.c_str());
    if (report.good() && report.handled.empty()) std::printf("       it has no game.on for any event and no game.card\n");
    for (const auto& [event, change] : report.changes)
        std::printf("       %s: %d %s, such as %s\n", event.c_str(), change.first, event.starts_with("card ") ? "times played" : event == "audience_chose" ? "questions to the audience" : "answers changed", change.second.c_str());
    if (works && report.changes.empty()) {
        std::string handled;
        for (const auto& event : report.handled) handled += (handled.empty() ? "" : ", ") + event;
        std::printf("       it handles %s, and changed nothing in this match\n", handled.c_str());
    }
    for (const auto& line : report.printed) std::printf("       printed: %s\n", line.c_str());
    return works;
}

// Whether each page names every event with its arguments, as in `salary(player, amount)`.
bool Documented(const fs::path& page) {
    const std::string text = Read(page);
    bool all = true;
    for (const auto& event : FsMods::kModEvents) {
        const std::string call = "`" + std::string(event.name) + "(" + event.arguments + ")`";
        if (text.find(call) != std::string::npos) continue;
        std::printf("FAIL %s doesn't have %s\n", page.filename().string().c_str(), call.c_str());
        all = false;
    }
    return all;
}

} // namespace

int main(int count, char** arguments) {
    std::vector<std::string> given(arguments + 1, arguments + count);
    if (given.empty()) {
        std::puts("usage: modcheck [--strict] MOD.luau|FOLDER|PAGE.md ...\n       modcheck --documented PAGE.md ...");
        return 2;
    }
    for (const auto& event : ModCheck::Unknown()) {
        std::printf("FAIL fs_mod_check.cpp doesn't know how the game asks %s\n", event.c_str());
        return 1;
    }
    bool good = true;
    if (given.front() == "--documented") {
        for (std::size_t i = 1; i < given.size(); ++i) good = Documented(given[i]) && good;
        return good ? 0 : 1;
    }
    const bool strict = given.front() == "--strict";    // hints count as well
    if (strict) given.erase(given.begin());
    std::vector<Script> scripts;
    for (const auto& path : given) {
        if (!fs::exists(path)) {
            std::printf("FAIL %s does not exist\n", path.c_str());
            return 1;
        }
        Find(path, scripts);
    }
    for (const auto& script : scripts) good = Try(script, strict) && good;
    if (scripts.empty()) std::puts("FAIL no scripts found");
    return good && !scripts.empty() ? 0 : 1;
}
