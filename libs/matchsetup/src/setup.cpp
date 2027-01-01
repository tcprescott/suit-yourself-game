#include "matchsetup/setup.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <set>
#include <sstream>
#include <stdexcept>

#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/yaml.h>

namespace matchsetup {
namespace {

constexpr int kMostMoney = 999999;        // the most the game lets a player hold
constexpr int kLongestMove = 3600;
constexpr int kMostExtraEvery = 100;
constexpr int kMostTradeOffers = 9;
constexpr std::size_t kLongestName = 60, kLongestNotes = 2000;
constexpr std::size_t kMostLayoutBytes = 64u << 10;

using Words = std::vector<const char*>;    // in the order of the enum
const Words kRules{"standard", "easy"};
const Words kTurnOrders{"drawn", "as_picked"};
const Words kArcades{"all", "round_the_blocks"};
const Words kVacantPlots{"none", "some", "half", "all"};
const Words kChats{"normal", "fast", "none"};

struct Bad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// ---- base64 ----

constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const std::vector<std::uint8_t>& bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t left = bytes.size() - i;
        const unsigned group = bytes[i] << 16 | (left > 1 ? bytes[i + 1] << 8 : 0) | (left > 2 ? bytes[i + 2] : 0);
        out += kLetters[group >> 18];
        out += kLetters[group >> 12 & 63];
        out += left > 1 ? kLetters[group >> 6 & 63] : '=';
        out += left > 2 ? kLetters[group & 63] : '=';
    }
    return out;
}

std::vector<std::uint8_t> fromBase64(const std::string& text) {
    std::string clean;
    for (const char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) clean += c;
    if (clean.size() % 4 != 0) throw Bad("a board layout is damaged");
    while (!clean.empty() && clean.back() == '=' && clean.size() % 4 != 2) clean.pop_back();
    std::vector<std::uint8_t> out;
    unsigned group = 0, bits = 0;
    for (const char c : clean) {
        const char* at = std::strchr(kLetters, c);
        if (c == '\0' || at == nullptr) throw Bad("a board layout is damaged");
        group = group << 6 | static_cast<unsigned>(at - kLetters);
        bits += 6;
        if (bits >= 8) out.push_back(static_cast<std::uint8_t>(group >> (bits -= 8)));
    }
    return out;
}

// ---- reading ----

void onlyKnown(const YAML::Node& map, const std::string& where, std::initializer_list<const char*> known) {
    if (!map.IsMap()) throw Bad(where + " has to be a list of names and values");
    std::set<std::string> seen;
    for (const auto& entry : map) {
        const std::string name = entry.first.IsScalar() ? entry.first.Scalar() : "?";
        if (std::none_of(known.begin(), known.end(), [&](const char* one) { return name == one; }))
            throw Bad("this version doesn't know the setting \"" + name.substr(0, 40) + "\"");
        if (!seen.insert(name).second) throw Bad("\"" + name + "\" is there twice");
    }
}

std::string text(const YAML::Node& map, const char* name) {
    const YAML::Node node = map[name];
    if (!node) return {};
    if (!node.IsScalar()) throw Bad(std::string("\"") + name + "\" has to be a text");
    return node.Scalar();
}

std::string needed(const YAML::Node& map, const char* name) {
    if (!map[name]) throw Bad(std::string("\"") + name + "\" is missing");
    return text(map, name);
}

int number(const YAML::Node& map, const char* name) {
    int value;
    if (!map[name].IsScalar() || !YAML::convert<int>::decode(map[name], value))
        throw Bad(std::string("\"") + name + "\" has to be a whole number");
    return value;
}

template <class Enum>
void word(const YAML::Node& map, const char* name, const Words& words, Enum& out) {
    if (!map[name]) return;
    const std::string value = text(map, name);
    const auto found = std::find_if(words.begin(), words.end(), [&](const char* one) { return value == one; });
    if (found == words.end()) throw Bad(std::string("\"") + name + "\" can't be \"" + value.substr(0, 40) + "\"");
    out = static_cast<Enum>(found - words.begin());
}

void readBoard(const YAML::Node& node, Setup& setup) {
    if (!node) throw Bad("\"board\" is missing");
    if (node.IsScalar()) {
        const auto& names = boardNames();
        const auto found = std::find(names.begin(), names.end(), node.Scalar());
        if (found == names.end()) throw Bad("the game has no board \"" + node.Scalar().substr(0, 40) + "\"");
        setup.board = static_cast<int>(found - names.begin());
        return;
    }
    onlyKnown(node, "\"board\"", {"settings", "layouts"});
    CustomBoard board;
    board.settings = needed(node, "settings");
    const YAML::Node layouts = node["layouts"];
    if (!layouts || !layouts.IsMap() || layouts.size() > kMostLayouts) throw Bad("the board needs 1 to 255 layouts");
    for (const auto& layout : layouts) {
        if (!layout.first.IsScalar() || !layout.second.IsScalar()) throw Bad("a board layout is damaged");
        if (!board.layouts.emplace(layout.first.Scalar(), fromBase64(layout.second.Scalar())).second)
            throw Bad("a board layout is there twice");
    }
    setup.customBoard = std::move(board);
}

// ---- writing ----

// Scripts are easiest to read as they are, but not every text survives that in YAML.
void writeLong(YAML::Emitter& out, const std::string& value) {
    YAML::Emitter trial;
    trial << YAML::BeginMap << YAML::Key << "a" << YAML::Value << YAML::Literal << value;
    trial << YAML::Key << "b" << YAML::Value << 1 << YAML::EndMap;
    bool same = false;
    try {
        same = !value.empty() && value.find('\r') == std::string::npos && trial.good() && YAML::Load(trial.c_str())["a"].Scalar() == value;
    } catch (const YAML::Exception&) {
    }
    if (same) out << YAML::Literal << value;
    else out << YAML::DoubleQuoted << value;
}

bool plainText(const std::string& value) {
    return std::none_of(value.begin(), value.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return (byte < 0x20 && c != '\n' && c != '\t' && c != '\r') || byte == 0x7F;
    });
}

bool utf8(const std::string& value) {
    for (std::size_t i = 0; i < value.size();) {
        const auto first = static_cast<unsigned char>(value[i]);
        const std::size_t more = first < 0x80 ? 0 : first >= 0xC2 && first < 0xE0 ? 1 : (first & 0xF0) == 0xE0 ? 2 : first >= 0xF0 && first < 0xF5 ? 3 : 9;
        if (more == 9 || i + more >= value.size()) return false;
        unsigned code = more == 0 ? first : first & (0x3Fu >> more);
        for (std::size_t k = 1; k <= more; ++k) {
            const auto next = static_cast<unsigned char>(value[i + k]);
            if ((next & 0xC0) != 0x80) return false;
            code = code << 6 | (next & 0x3F);
        }
        if ((more == 2 && (code < 0x800 || (code >= 0xD800 && code < 0xE000))) || (more == 3 && (code < 0x10000 || code > 0x10FFFF))) return false;
        i += more + 1;
    }
    return true;
}

bool goodText(const std::string& value) { return plainText(value) && utf8(value); }

template <class Enum>
bool known(Enum value, const Words& words) {
    return static_cast<int>(value) >= 0 && static_cast<std::size_t>(value) < words.size();
}

} // namespace

const std::vector<std::string>& boardNames() {
    static const std::vector<std::string> names{
        "Yoshi's Island", "Mario Circuit", "Peach's Castle", "Mario Stadium", "Delfino Plaza", "Super Mario Bros.",
        "Bowser's Castle", "Starship Mario", "Good Egg Galaxy", "Castle Trodain", "Ghost Ship", "Colossus",
        "Mt Magmageddon", "Slimenia", "Robbin' Hood Ruins", "Alefgard", "Alltrades Abbey", "The Observatory"};
    return names;
}

bool isPlainName(const std::string& name) {
    if (name.empty() || name.size() > 100 || !goodText(name)) return false;
    if (name.find_first_of("/\\:*?\"<>|\n\t\r") != std::string::npos) return false;
    if (name.front() == '.' || name.front() == ' ' || name.back() == '.' || name.back() == ' ') return false;
    // Windows takes these for devices, whatever comes after a dot.
    std::string stem = name.substr(0, name.find('.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$") return false;
    return !(stem.size() >= 4 && (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) &&
             (stem.size() == 4 ? std::isdigit(static_cast<unsigned char>(stem[3])) != 0 : static_cast<unsigned char>(stem[3]) >= 0x80 && stem.size() == 5));
}

std::string check(const Setup& setup) {
    if (setup.name.empty() || setup.name.size() > kLongestName || !goodText(setup.name) || setup.name.find_first_of("\n\r\t") != std::string::npos)
        return "the name has to be one line of 1 to 60 letters";
    if (setup.notes.size() > kLongestNotes || !goodText(setup.notes)) return "the notes are too long or damaged";
    if (!known(setup.rules, kRules) || !known(setup.turnOrder, kTurnOrders) || !known(setup.arcade, kArcades) || !known(setup.vacantPlots, kVacantPlots) ||
        (setup.chat && !known(*setup.chat, kChats)))
        return "a setting has a value that doesn't exist";
    if (setup.customBoard) {
        const CustomBoard& board = *setup.customBoard;
        if (board.settings.empty() || board.settings.size() > kMostModBytes || !goodText(board.settings)) return "the board's settings are too long or damaged";
        if (board.layouts.empty() || board.layouts.size() > kMostLayouts) return "the board needs 1 to 255 layouts";
        for (const auto& [name, bytes] : board.layouts)
            if (!isPlainName(name) || bytes.empty() || bytes.size() > kMostLayoutBytes) return "a board layout has a name or size that can't be used";
    } else if (setup.board < 0 || static_cast<std::size_t>(setup.board) >= boardNames().size()) {
        return "the game has no such board";
    }
    if (setup.target < 1 || setup.target > kMostMoney) return "the target has to be 1 to 999999";
    if (setup.cash && (*setup.cash < 1 || *setup.cash > kMostMoney)) return "the ready cash has to be 1 to 999999";
    if (setup.bankruptcies < 1 || setup.bankruptcies > 3) return "1 to 3 bankruptcies can end the match";
    if (setup.vacantPlots != VacantPlots::None && setup.rules == Rules::Easy) return "vacant plots need the Standard Rules";
    if (setup.speed < 1 || setup.speed > 3) return "the speed has to be 1, 2 or 3";
    if (setup.moveSeconds < 0 || setup.moveSeconds > kLongestMove) return "the time for a turn has to be 0 to 3600 seconds";
    if (setup.extraSeconds < 0 || setup.extraSeconds > kLongestMove) return "the extra time has to be 0 to 3600 seconds";
    if (setup.extraEvery < 1 || setup.extraEvery > kMostExtraEvery) return "extra time comes again after 1 to 100 turns";
    if (setup.tradeOffers < 0 || setup.tradeOffers > kMostTradeOffers) return "the trade offers per turn have to be 0 to 9";
    if (setup.mods.size() > kMostMods) return "there are more than 32 mods";
    std::set<std::string> names;
    for (const Mod& mod : setup.mods) {
        if (!isPlainName(mod.name) || !names.insert(mod.name).second) return "a mod has a name that can't be used";
        if (mod.source.size() > kMostModBytes || !goodText(mod.source)) return "the mod " + mod.name + " is too long or damaged";
    }
    return {};
}

ReadResult read(const std::string& input) {
    const auto wrong = [](const std::string& why) { return ReadResult{std::nullopt, why}; };
    if (input.size() > kMostBytes) return wrong("the file is too big");
    // Aliases can make a short text enormous, and deep nesting can use up the stack. Neither is needed here, so look
    // at the text's structure before building anything from it.
    struct Look : YAML::EventHandler {
        int depth = 0;
        void in() { if (++depth > 4) throw Bad("the file is damaged"); }
        void OnDocumentStart(const YAML::Mark&) override {}
        void OnDocumentEnd() override {}
        void OnNull(const YAML::Mark&, YAML::anchor_t) override {}
        void OnAlias(const YAML::Mark&, YAML::anchor_t) override { throw Bad("the file is damaged"); }
        void OnScalar(const YAML::Mark&, const std::string&, YAML::anchor_t, const std::string&) override {}
        void OnSequenceStart(const YAML::Mark&, const std::string&, YAML::anchor_t, YAML::EmitterStyle::value) override { in(); }
        void OnSequenceEnd() override { --depth; }
        void OnMapStart(const YAML::Mark&, const std::string&, YAML::anchor_t, YAML::EmitterStyle::value) override { in(); }
        void OnMapEnd() override { --depth; }
    };
    try {
        std::istringstream stream(input);
        Look look;
        YAML::Parser(stream).HandleNextDocument(look);

        const YAML::Node root = YAML::Load(input);
        if (!root.IsMap() || !root["match_setup"]) return wrong("it isn't a match setup");
        if (number(root, "match_setup") != kVersion) return wrong("it was made by another version of Suit Yourself");
        onlyKnown(root, "the file", {"match_setup", "name", "notes", "rules", "board", "target", "ready_cash", "bankruptcies",
                                     "turn_order", "arcade", "computer_trades", "vacant_plots", "speed", "turn_seconds", "move_seconds", "extra_seconds", "extra_every",
                                     "trade_offers_per_turn", "chat", "mods"});
        Setup setup;
        setup.name = needed(root, "name");
        setup.notes = text(root, "notes");
        word(root, "rules", kRules, setup.rules);
        readBoard(root["board"], setup);
        needed(root, "target");
        setup.target = number(root, "target");
        if (root["ready_cash"]) setup.cash = number(root, "ready_cash");
        if (root["bankruptcies"]) setup.bankruptcies = number(root, "bankruptcies");
        word(root, "turn_order", kTurnOrders, setup.turnOrder);
        word(root, "arcade", kArcades, setup.arcade);
        if (root["computer_trades"] && !YAML::convert<bool>::decode(root["computer_trades"], setup.computerTrades))
            return wrong("\"computer_trades\" has to be true or false");
        word(root, "vacant_plots", kVacantPlots, setup.vacantPlots);
        if (root["speed"]) setup.speed = number(root, "speed");
        // Until 0.2.0 there was a time for each decision, and a turn could take four times that.
        if (root["move_seconds"]) setup.moveSeconds = std::min(std::clamp(number(root, "move_seconds"), -1, kLongestMove) * 4, kLongestMove);
        if (root["turn_seconds"]) setup.moveSeconds = number(root, "turn_seconds");
        if (root["extra_seconds"]) setup.extraSeconds = number(root, "extra_seconds");
        if (root["extra_every"]) setup.extraEvery = number(root, "extra_every");
        if (root["trade_offers_per_turn"]) setup.tradeOffers = number(root, "trade_offers_per_turn");
        if (root["chat"]) word(root, "chat", kChats, setup.chat.emplace());
        if (const YAML::Node mods = root["mods"]) {
            if (!mods.IsSequence()) return wrong("\"mods\" has to be a list");
            for (const auto& mod : mods) {
                onlyKnown(mod, "a mod", {"name", "source"});
                setup.mods.push_back({needed(mod, "name"), needed(mod, "source")});
            }
        }
        const std::string problem = check(setup);
        if (!problem.empty()) return wrong(problem);
        return {std::move(setup), {}};
    } catch (const Bad& bad) {
        return wrong(bad.what());
    } catch (const YAML::Exception& bad) {
        return wrong(bad.mark.is_null() ? "it can't be read" : "line " + std::to_string(bad.mark.line + 1) + " can't be read");
    }
}

std::string write(const Setup& setup) {
    YAML::Emitter out;
    const auto put = [&](const char* name) -> YAML::Emitter& { return out << YAML::Key << name << YAML::Value; };
    out << YAML::Comment("The settings of a match in Suit Yourself, the same for everyone who plays with this file.");
    out << YAML::Newline << YAML::BeginMap;
    put("match_setup") << kVersion;
    put("name") << YAML::DoubleQuoted << setup.name;
    if (!setup.notes.empty()) {
        put("notes");
        writeLong(out, setup.notes);
    }
    put("rules") << kRules[static_cast<std::size_t>(setup.rules)];
    if (!setup.customBoard) put("board") << YAML::DoubleQuoted << boardNames()[static_cast<std::size_t>(setup.board)];
    put("target") << setup.target;
    if (setup.cash) put("ready_cash") << *setup.cash;
    put("bankruptcies") << setup.bankruptcies << YAML::Comment("how many end the match");
    put("turn_order") << kTurnOrders[static_cast<std::size_t>(setup.turnOrder)] << YAML::Comment("drawn, as_picked");
    put("arcade") << kArcades[static_cast<std::size_t>(setup.arcade)] << YAML::Comment("all, round_the_blocks");
    put("computer_trades") << setup.computerTrades;
    put("vacant_plots") << kVacantPlots[static_cast<std::size_t>(setup.vacantPlots)] << YAML::Comment("none, some, half, all");
    put("speed") << setup.speed << YAML::Comment("1 is the original, up to 3");
    put("turn_seconds") << setup.moveSeconds << YAML::Comment("online; 0 is no limit");
    put("extra_seconds") << setup.extraSeconds << YAML::Comment("once that is up; 0 is none");
    put("extra_every") << setup.extraEvery << YAML::Comment("turns, until a player gets it again");
    put("trade_offers_per_turn") << setup.tradeOffers << YAML::Comment("to the same player; 0 is no limit");
    if (setup.chat) put("chat") << kChats[static_cast<std::size_t>(*setup.chat)] << YAML::Comment("normal, fast, none");
    // The long parts come last, so that the rest can be read at a glance.
    if (setup.customBoard) {
        put("board") << YAML::BeginMap;
        put("settings");
        writeLong(out, setup.customBoard->settings);
        put("layouts") << YAML::BeginMap;
        for (const auto& [name, bytes] : setup.customBoard->layouts)
            out << YAML::Key << YAML::DoubleQuoted << name << YAML::Value << toBase64(bytes);
        out << YAML::EndMap << YAML::EndMap;
    }
    put("mods") << YAML::BeginSeq;
    for (const Mod& mod : setup.mods) {
        out << YAML::BeginMap;
        put("name") << YAML::DoubleQuoted << mod.name;
        put("source");
        writeLong(out, mod.source);
        out << YAML::EndMap;
    }
    out << YAML::EndSeq << YAML::EndMap;
    return std::string(out.c_str()) + "\n";
}

} // namespace matchsetup
