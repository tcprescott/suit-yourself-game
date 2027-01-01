// boardtool: look at, check and re-save .frb files from the command line.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "boardfile/check.h"
#include "boardfile/io.h"
#include "boardfile/settings.h"

using namespace boardfile;

namespace {

int usage() {
    std::fputs("Usage:\n"
               "  boardtool info <file.frb>...\n"
               "  boardtool check [--csmm] [--big] [--easy] [--all] <layout1.frb> [<layout2.frb>...]\n"
               "      Checks one board. Give all of its layouts, in switch order.\n"
               "      --csmm  allow what CSMM-built discs add, such as event squares\n"
               "      --big   allow 128 squares and 8 shops per district, which need\n"
               "              the FortuneStreetFixes mods\n"
               "      --easy  the board uses Easy rules, so skip the district limits\n"
               "      --all   also list informational notes\n"
               "  boardtool package [--csmm] [--big] [--all] <board folder or .yaml>...\n"
               "      Checks community boards: the settings file and all layouts.\n"
               "  boardtool roundtrip <file.frb>...\n"
               "      Reads and re-writes each file in memory and compares the bytes.\n",
               stderr);
    return 2;
}

bool load(const std::string& path, Board& out) {
    ReadResult r = readBoardFile(path);
    for (const std::string& n : r.notes) std::printf("%s: note: %s\n", path.c_str(), n.c_str());
    if (!r.board) {
        std::printf("%s: error: %s\n", path.c_str(), r.error.c_str());
        return false;
    }
    out = std::move(*r.board);
    return true;
}

int info(const std::vector<std::string>& files) {
    int status = 0;
    for (const std::string& f : files) {
        Board b;
        if (!load(f, b)) {
            status = 1;
            continue;
        }
        std::printf("%s: %zu squares, starting cash %u, target %u, salary %u + %u per level, "
                    "dice 1-%u\n",
                    f.c_str(), b.squares.size(), unsigned{b.initialCash},
                    unsigned{b.targetAmount}, unsigned{b.baseSalary},
                    unsigned{b.salaryIncrement}, unsigned{b.maxDiceRoll});
        for (std::size_t i = 0; i < b.squares.size(); ++i) {
            const Square& s = b.squares[i];
            const char* name = squareTypeName(s.type);
            std::printf("  %3zu  %-26s (%d, %d)", i, name ? name : "Unknown", int{s.x}, int{s.y});
            if (s.hasDistrict()) {
                std::printf("  district %d", int{s.param});
                if (s.type == SquareType::Property)
                    std::printf(", value %u, price %u", unsigned{s.value}, unsigned{s.price});
            }
            std::printf("\n");
        }
    }
    return status;
}

const char* severityName(Severity s) {
    return s == Severity::Error ? "error" : s == Severity::Warning ? "warning" : "info";
}

int package(const std::vector<std::string>& paths, const Limits& limits, bool all) {
    int bad = 0;
    for (const std::string& path : paths) {
        const PackageResult p = loadPackage(path);
        bool ok = p.ok();
        for (const SettingsIssue& i : p.issues) {
            std::printf("%s: %s: %s%s%s [Settings]\n", path.c_str(), severityName(i.severity),
                        i.field.c_str(), i.field.empty() ? "" : ": ", i.message.c_str());
        }
        if (!p.layouts.empty()) {
            std::vector<Issue> issues = checkBoard(p.layouts, limits, p.settings->rules);
            for (Issue& i : checkSettings(*p.settings, p.layouts)) issues.push_back(std::move(i));
            ok &= !hasErrors(issues);
            for (const Issue& i : issues) {
                if (i.severity == Severity::Info && !all) continue;
                const std::string layout =
                    i.layout < 0 ? "" : p.settings->layoutFiles[i.layout] + ".frb: ";
                std::printf("%s: %s: %s%s [%s]\n", path.c_str(), severityName(i.severity),
                            layout.c_str(), i.message.c_str(), issueCodeName(i.code));
            }
        }
        bad += !ok;
    }
    std::printf("%zu of %zu boards have no errors\n", paths.size() - bad, paths.size());
    return bad ? 1 : 0;
}

int check(const std::vector<std::string>& files, const Limits& limits, RuleSet rules, bool all) {
    std::vector<Board> layouts(files.size());
    for (std::size_t i = 0; i < files.size(); ++i)
        if (!load(files[i], layouts[i])) return 1;
    const std::vector<Issue> issues = checkBoard(layouts, limits, rules);
    int shown = 0;
    for (const Issue& i : issues) {
        if (i.severity == Severity::Info && !all) continue;
        ++shown;
        std::printf("%s: %s: %s [%s]\n", files[i.layout < 0 ? 0 : i.layout].c_str(),
                    severityName(i.severity), i.message.c_str(), issueCodeName(i.code));
    }
    if (!shown) std::printf("%s: no problems found\n", files[0].c_str());
    return hasErrors(issues) ? 1 : 0;
}

int roundtrip(const std::vector<std::string>& files) {
    int bad = 0;
    for (const std::string& f : files) {
        std::ifstream in(f, std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        const ReadResult r = readBoard(bytes);
        const bool same = r.board && writeBoard(*r.board).bytes == bytes;
        if (!same) {
            ++bad;
            std::printf("%s: %s\n", f.c_str(), r.board ? "bytes differ" : r.error.c_str());
        }
    }
    std::printf("%zu of %zu files are identical after a round trip\n", files.size() - bad,
                files.size());
    return bad ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string command = argv[1];
    Limits limits;
    RuleSet rules = RuleSet::Standard;
    bool all = false;
    bool big = false;
    const bool checks = command == "check" || command == "package";
    std::vector<std::string> files;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (checks && a == "--csmm") limits = Limits::csmm();
        else if (command == "check" && a == "--easy") rules = RuleSet::Easy;
        else if (checks && a == "--big") big = true;
        else if (checks && a == "--all") all = true;
        else if (a.rfind("--", 0) == 0) return usage();
        else files.push_back(a);
    }
    if (files.empty()) return usage();
    if (big) limits = limits.withBigBoardFixes();
    if (command == "info") return info(files);
    if (command == "check") return check(files, limits, rules, all);
    if (command == "package") return package(files, limits, all);
    if (command == "roundtrip") return roundtrip(files);
    return usage();
}
