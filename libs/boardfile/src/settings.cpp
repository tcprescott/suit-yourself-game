#include "boardfile/settings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <set>

#include <yaml-cpp/yaml.h>

#include "boardfile/io.h"
#include "paths.h"
#include "yaml_guard.h"

namespace boardfile {
namespace {

constexpr std::size_t kMaxSettingsSize = 1u << 20; // the largest known file is 42 KB
constexpr std::size_t kMaxLayouts = 255;
constexpr std::size_t kMaxIssues = 500; // of each kind, so that a damaged file can't fill the memory with them

const std::set<std::string> kLanguages = {"en", "de", "fr", "it", "es", "jp"};

const std::set<std::string> kCharacters = {
    "Mario",    "Luigi",  "Peach",      "Yoshi",  "Bowser",    "Toad",   "DonkeyKong",
    "Wario",    "Waluigi", "Daisy",     "Birdo",  "DiddyKong", "BowserJr", "Slime",
    "Princessa", "Kiryl", "Yangus",     "Angelo", "Platypunk", "Bianca", "Alena",
    "Carver",   "Jessica", "Dragonlord", "Stella", "Patty"};

const std::set<std::string> kMusicUses = {
    "map",          "stock",         "ventureCards",      "auction",
    "targetMet",    "win",           "guestAppear",       "guestLeave",
    "badVentureCard", "takeAbreak",  "promotionMii",      "promotionMario",
    "promotionDragonQuest", "forcedBuyout", "domination", "bankruptcy",
    "roundTheBlocks", "roundTheBlocksWin", "roundTheBlocks777", "memoryBlock",
    "dartOfGold",   "slurpodromeSelect", "slurpodromeStart", "slurpodromeRace",
    "slurpodromeWin"};

bool isWebAddress(const std::string& s) {
    return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0;
}

class SettingsReader {
public:
    SettingsResult read(const std::string& yaml) {
        SettingsResult result;
        if (yaml.size() > kMaxSettingsSize) {
            error("", "The file is too large to be a board's settings.");
            result.issues = std::move(issues_);
            return result;
        }
        try {
            if (const std::string problem = YamlGuard::problem(yaml); !problem.empty()) {
                error("", problem);
                result.issues = std::move(issues_);
                return result;
            }
            const YAML::Node root = YAML::Load(yaml);
            if (root.IsMap()) {
                readRoot(root);
                result.settings = std::move(s_);
            } else {
                error("", "This is not a board settings file.");
            }
        } catch (const YAML::Exception& e) {
            error("", std::string("The file is not valid YAML: ") + e.what());
        }
        result.issues = std::move(issues_);
        return result;
    }

private:
    void error(const std::string& field, std::string message) {
        if (errors_++ < kMaxIssues) issues_.push_back({Severity::Error, field, std::move(message)});
    }
    void warning(const std::string& field, std::string message) {
        if (warnings_++ < kMaxIssues) issues_.push_back({Severity::Warning, field, std::move(message)});
    }

    static bool present(const YAML::Node& n) { return n.IsDefined() && !n.IsNull(); }

    bool require(const YAML::Node& n, const std::string& field) {
        if (present(n)) return true;
        error(field, "This setting is missing.");
        return false;
    }

    bool isMap(const YAML::Node& n, const std::string& field) {
        if (n.IsMap()) return true;
        error(field, "This should be a group of settings.");
        return false;
    }
    bool isList(const YAML::Node& n, const std::string& field) {
        if (n.IsSequence()) return true;
        error(field, "This should be a list.");
        return false;
    }

    void text(const YAML::Node& n, const std::string& field, std::string& out) {
        if (n.IsScalar()) {
            out = n.Scalar();
        } else {
            error(field, "This should be text.");
        }
    }

    void integer(const YAML::Node& n, const std::string& field, int& out, int min, int max) {
        int v = 0;
        if (!n.IsScalar() || !YAML::convert<int>::decode(n, v)) {
            error(field, "This should be a whole number.");
        } else if (v < min || v > max) {
            error(field, "This is " + std::to_string(v) + ". It must be from " +
                             std::to_string(min) + " to " + std::to_string(max) + ".");
        } else {
            out = v;
        }
    }

    void number(const YAML::Node& n, const std::string& field, double& out) {
        double v = 0;
        if (!n.IsScalar() || !YAML::convert<double>::decode(n, v) || !std::isfinite(v)) {
            error(field, "This should be a number.");
        } else {
            out = v;
        }
    }

    bool fileName(const YAML::Node& n, const std::string& field, std::string& out) {
        std::string v;
        text(n, field, v);
        if (!n.IsScalar()) return false;
        if (!isSafeName(v)) {
            error(field, "\"" + v + "\" is not an allowed file name. Use only letters, digits, "
                                    "_ and -, and leave out the file extension.");
            return false;
        }
        out = v;
        return true;
    }

    template <typename T>
    void choice(const YAML::Node& n, const std::string& field, T& out,
                std::initializer_list<std::pair<const char*, T>> options) {
        std::string allowed;
        for (const auto& [name, value] : options) {
            if (n.IsScalar() && n.Scalar() == name) {
                out = value;
                return;
            }
            allowed += (allowed.empty() ? "" : ", ") + std::string(name);
        }
        error(field, "This must be one of: " + allowed + ".");
    }

    // One text, or a list of them.
    std::vector<std::string> texts(const YAML::Node& n, const std::string& field) {
        std::vector<std::string> out;
        if (!present(n)) return out;
        if (n.IsSequence()) {
            for (const YAML::Node& item : n) {
                std::string v;
                if (!present(item)) continue;
                text(item, field, v);
                if (!v.empty()) out.push_back(v);
            }
        } else {
            std::string v;
            text(n, field, v);
            if (!v.empty()) out.push_back(v);
        }
        return out;
    }

    // Calls f(key, value, field) for each entry, and skips keys that are not text.
    template <typename F>
    void each(const YAML::Node& map, const std::string& field, F f) {
        for (const auto& entry : map) {
            if (!entry.first.IsScalar()) {
                error(field, "This has a name that is not text.");
                continue;
            }
            const std::string key = entry.first.Scalar();
            f(key, entry.second, field.empty() ? key : field + "." + key);
        }
    }

    // As `each`, but only for entries whose key is a known language.
    template <typename F>
    void eachLanguage(const YAML::Node& n, const std::string& field, F f) {
        if (!isMap(n, field)) return;
        each(n, field, [&](const std::string& key, const YAML::Node& v, const std::string& path) {
            if (!kLanguages.count(key)) {
                warning(path, "This language is not known, so it is ignored.");
            } else if (present(v)) {
                f(key, v, path);
            }
        });
        if (!present(n["en"])) error(field + ".en", "The English text is missing.");
    }

    void localized(const YAML::Node& root, const std::string& field, LocalizedText& out) {
        const YAML::Node n = root[field];
        if (!require(n, field)) return;
        eachLanguage(n, field, [&](const std::string& lang, const YAML::Node& v,
                                   const std::string& path) { text(v, path, out[lang]); });
    }

    void readRoot(const YAML::Node& root) {
        static const std::set<std::string> known = {
            "name", "desc", "ruleSet", "theme", "initialCash", "targetAmount", "baseSalary",
            "salaryIncrement", "maxDiceRoll", "frbFile1", "frbFile2", "frbFile3", "frbFile4",
            "frbFiles", "switchRotationOriginPoints", "looping", "tourMode", "music", "bgmId",
            "background", "mapIcon", "mutators", "districtNames", "ventureCards", "shopNames",
            "changelog", "authors", "notes", "tags"};
        std::set<std::string> seen;
        each(root, "", [&](const std::string& key, const YAML::Node&, const std::string& path) {
            if (!known.count(key)) warning(path, "This setting is not known, so it is ignored.");
            if (!seen.insert(key).second) error(path, "This setting appears twice.");
        });

        localized(root, "name", s_.name);
        localized(root, "desc", s_.description);
        if (require(root["ruleSet"], "ruleSet")) {
            choice(root["ruleSet"], "ruleSet", s_.rules,
                   {{"Easy", RuleSet::Easy}, {"Standard", RuleSet::Standard}});
        }
        if (require(root["theme"], "theme")) {
            choice(root["theme"], "theme", s_.theme,
                   {{"Mario", Theme::Mario}, {"DragonQuest", Theme::DragonQuest}});
        }
        // The board file holds these as 16-bit numbers, but the game takes the
        // target from here, so it can be higher.
        const auto required = [&](const char* field, int& out, int min, int max) {
            if (require(root[field], field)) integer(root[field], field, out, min, max);
        };
        required("initialCash", s_.initialCash, 0, 32767);
        required("targetAmount", s_.targetAmount, 1, 99999999);
        required("baseSalary", s_.baseSalary, 0, 32767);
        required("salaryIncrement", s_.salaryIncrement, 0, 32767);
        required("maxDiceRoll", s_.maxDiceRoll, 4, 9);

        readLayoutFiles(root);
        readSwitchOrigins(root["switchRotationOriginPoints"]);
        if (present(root["looping"])) readLooping(root["looping"]);
        if (require(root["tourMode"], "tourMode")) readTour(root["tourMode"]);

        if (require(root["background"], "background"))
            fileName(root["background"], "background", s_.background);
        if (present(root["mapIcon"]) && fileName(root["mapIcon"], "mapIcon", s_.mapIcon) &&
            s_.mapIcon.size() > 13) {
            error("mapIcon", "The name is longer than the game's limit of 13 characters.");
        }
        if (present(root["bgmId"])) fileName(root["bgmId"], "bgmId", s_.bgmId);
        if (present(root["music"])) readMusic(root["music"]);

        if (present(root["ventureCards"])) readVentureCards(root["ventureCards"]);
        if (present(root["districtNames"])) readDistrictNames(root["districtNames"]);
        if (present(root["shopNames"])) readShopNames(root["shopNames"]);
        if (present(root["mutators"])) readMutators(root["mutators"]);

        if (present(root["authors"])) readAuthors(root["authors"]);
        if (present(root["changelog"])) readChangelog(root["changelog"]);
        s_.tags = texts(root["tags"], "tags");
        if (present(root["notes"])) text(root["notes"], "notes", s_.notes);
    }

    void readLayoutFiles(const YAML::Node& root) {
        const auto add = [&](const YAML::Node& n, const std::string& field) {
            std::string v;
            if (fileName(n, field, v)) s_.layoutFiles.push_back(v);
        };
        const YAML::Node list = root["frbFiles"];
        if (present(list)) {
            if (present(root["frbFile1"]))
                warning("frbFile1", "This is ignored, because frbFiles is also set.");
            if (!isList(list, "frbFiles")) return;
            if (list.size() > kMaxLayouts) return error("frbFiles", "There can be at most 255 layouts.");
            for (std::size_t i = 0; i < list.size(); ++i)
                add(list[i], "frbFiles[" + std::to_string(i) + "]");
            if (list.size() == 0) error("frbFiles", "The board has no layouts.");
            return;
        }
        if (!require(root["frbFile1"], "frbFile1")) return;
        bool gap = false;
        for (int i = 1; i <= 4; ++i) {
            const std::string field = "frbFile" + std::to_string(i);
            if (!present(root[field])) {
                gap = true;
            } else if (gap) {
                error(field, "This is set, but an earlier frbFile is not.");
            } else {
                add(root[field], field);
            }
        }
    }

    void readSwitchOrigins(const YAML::Node& n) {
        const std::string field = "switchRotationOriginPoints";
        if (!present(n) || !isList(n, field)) return;
        for (std::size_t i = 0; i < n.size(); ++i) {
            const std::string path = field + "[" + std::to_string(i) + "]";
            if (!isMap(n[i], path)) continue;
            Point p;
            if (require(n[i]["x"], path + ".x")) number(n[i]["x"], path + ".x", p.x);
            if (require(n[i]["y"], path + ".y")) number(n[i]["y"], path + ".y", p.y);
            s_.switchRotationOrigins.push_back(p);
        }
    }

    void readLooping(const YAML::Node& n) {
        if (!isMap(n, "looping")) return;
        Looping l;
        if (require(n["mode"], "looping.mode")) {
            choice(n["mode"], "looping.mode", l.mode,
                   {{"None", LoopMode::None}, {"Vertical", LoopMode::Vertical},
                    {"Both", LoopMode::Both}});
        }
        const auto part = [&](const std::string& key, double& out) {
            const std::string path = "looping." + key;
            if (require(n[key], path)) number(n[key], path, out);
        };
        part("radius", l.radius);
        part("horizontalPadding", l.horizontalPadding);
        part("verticalSquareCount", l.verticalSquareCount);
        s_.looping = l;
    }

    void readTour(const YAML::Node& n) {
        if (!isMap(n, "tourMode")) return;
        const auto optional = [&](const std::string& key, int& out, int min, int max) {
            if (present(n[key])) integer(n[key], "tourMode." + key, out, min, max);
        };
        optional("bankruptcyLimit", s_.tour.bankruptcyLimit, 1, 4);
        optional("clearRank", s_.tour.clearRank, 1, 4);
        if (present(n["initialCash"])) {
            int cash = -1;
            optional("initialCash", cash, 0, 99999999);
            if (cash >= 0) s_.tour.initialCash = cash;
        }
        for (int i = 0; i < 3; ++i) {
            const std::string key = "opponent" + std::to_string(i + 1);
            const std::string path = "tourMode." + key;
            if (!require(n[key], path)) continue;
            text(n[key], path, s_.tour.opponents[i]);
            if (n[key].IsScalar() && !kCharacters.count(s_.tour.opponents[i]))
                error(path, "\"" + s_.tour.opponents[i] + "\" is not a character in the game.");
        }
    }

    void readMusic(const YAML::Node& n) {
        if (!isMap(n, "music")) return;
        each(n, "music", [&](const std::string& use, const YAML::Node& v, const std::string& path) {
            if (use == "download") {
                for (const std::string& url : texts(v, path)) {
                    if (isWebAddress(url)) {
                        s_.musicDownloads.push_back(url);
                    } else {
                        error(path, "\"" + url + "\" is not a web address.");
                    }
                }
                return;
            }
            if (!kMusicUses.count(use)) {
                warning(path, "This use of music is not known, so it is ignored.");
                return;
            }
            std::vector<MusicTrack> tracks;
            for (const std::string& name : texts(v, path)) {
                MusicTrack t;
                if (musicTrack(name, t)) {
                    tracks.push_back(t);
                } else {
                    error(path, "\"" + name + "\" is not an allowed music file name.");
                }
            }
            if (!tracks.empty()) s_.music[use] = std::move(tracks);
        });
    }

    static bool musicTrack(const std::string& name, MusicTrack& out) {
        if (name.size() > 48) return false;
        const std::size_t dot = name.find('.');
        if (!isSafeName(name.substr(0, dot))) return false;
        if (dot != std::string::npos) {
            const std::string digits = name.substr(dot + 1);
            if (digits.empty() || digits.size() > 3 ||
                digits.find_first_not_of("0123456789") != std::string::npos) {
                return false;
            }
            const int volume = std::stoi(digits);
            if (volume > 255) return false;
            out.volume = volume;
        }
        out.file = name;
        return true;
    }

    void readVentureCards(const YAML::Node& n) {
        if (!isList(n, "ventureCards")) return;
        if (n.size() != 128) {
            error("ventureCards", "This lists " + std::to_string(n.size()) +
                                      " cards. It must list all 128.");
            return;
        }
        std::array<bool, 128> cards{};
        std::size_t i = 0;
        bool ok = true;
        for (const YAML::Node& card : n) {
            const std::string v = card.IsScalar() ? card.Scalar() : "";
            if (v != "0" && v != "1") {
                error("ventureCards", "Card " + std::to_string(i + 1) + " must be 0 or 1.");
                ok = false;
            }
            cards[i++] = v == "1";
        }
        if (ok) s_.ventureCards = cards;
    }

    void readDistrictNames(const YAML::Node& n) {
        eachLanguage(n, "districtNames", [&](const std::string& lang, const YAML::Node& v,
                                             const std::string& path) {
            if (!isList(v, path)) return;
            std::vector<std::string>& names = s_.districtNames[lang];
            for (const YAML::Node& item : v) {
                names.emplace_back(); // keeps later names in their place
                if (present(item)) text(item, path, names.back());
            }
            if (names.size() > 12) error(path, "There can be at most 12 districts.");
        });
    }

    void readShopNames(const YAML::Node& n) {
        eachLanguage(n, "shopNames", [&](const std::string& lang, const YAML::Node& v,
                                         const std::string& path) {
            if (!isMap(v, path)) return;
            for (const auto& entry : v) {
                int model = 0;
                if (!YAML::convert<int>::decode(entry.first, model) || model < 1 || model > 100) {
                    error(path, "Shop models are numbered from 1 to 100.");
                    continue;
                }
                if (present(entry.second)) {
                    text(entry.second, path + "." + std::to_string(model),
                         s_.shopNames[lang][model]);
                }
            }
        });
    }

    // Reads the "enabled" flag that every mutator may have.
    bool mutatorEnabled(const YAML::Node& n, const std::string& path) {
        if (!isMap(n, path)) return false;
        bool enabled = true;
        flag(n["enabled"], path + ".enabled", enabled);
        return enabled;
    }

    void flag(const YAML::Node& n, const std::string& field, bool& out) {
        if (present(n) && (!n.IsScalar() || !YAML::convert<bool>::decode(n, out)))
            error(field, "This should be true or false.");
    }

    void readMutators(const YAML::Node& n) {
        if (!isMap(n, "mutators")) return;
        constexpr int kMax = 32767;
        each(n, "mutators", [&](const std::string& key, const YAML::Node& v,
                                const std::string& path) {
            if (key == "rollShopPriceMultiplier") {
                if (!mutatorEnabled(v, path)) return;
                int maxRoll = 0;
                if (require(v["maxRoll"], path + ".maxRoll"))
                    integer(v["maxRoll"], path + ".maxRoll", maxRoll, 2, 9);
                if (maxRoll) s_.mutators.rollShopPriceMaxRoll = maxRoll;
            } else if (key == "shopPrice" || key == "stockPrice") {
                if (!mutatorEnabled(v, path)) return;
                PriceChange c;
                const auto part = [&](const std::string& name, int& out, int min) {
                    if (present(v[name])) integer(v[name], path + "." + name, out, min, kMax);
                };
                part("numerator", c.numerator, 0);
                part("denominator", c.denominator, 1);
                part("constant", c.constant, -kMax);
                if (key == "shopPrice") {
                    flag(v["affectShopRank"], path + ".affectShopRank", c.affectShopRank);
                    s_.mutators.shopPrice = c;
                } else {
                    s_.mutators.stockPrice = c;
                }
            } else {
                error(path, "This rule change is not known, so the board would play wrong.");
            }
        });
    }

    void readAuthors(const YAML::Node& n) {
        if (!isList(n, "authors")) return;
        for (std::size_t i = 0; i < n.size(); ++i) {
            const std::string path = "authors[" + std::to_string(i) + "]";
            if (!isMap(n[i], path)) continue;
            Author a;
            if (require(n[i]["name"], path + ".name")) text(n[i]["name"], path + ".name", a.name);
            if (present(n[i]["url"])) {
                text(n[i]["url"], path + ".url", a.url);
                if (!isWebAddress(a.url)) {
                    warning(path + ".url", "\"" + a.url + "\" is not a full web address, so it "
                                           "is ignored.");
                    a.url.clear();
                }
            }
            s_.authors.push_back(std::move(a));
        }
    }

    void readChangelog(const YAML::Node& n) {
        if (!isList(n, "changelog")) return;
        for (std::size_t i = 0; i < n.size(); ++i) {
            const std::string path = "changelog[" + std::to_string(i) + "]";
            if (!isMap(n[i], path)) continue;
            Change c;
            if (require(n[i]["version"], path + ".version"))
                text(n[i]["version"], path + ".version", c.version);
            c.added = texts(n[i]["added"], path + ".added");
            c.changed = texts(n[i]["changed"], path + ".changed");
            c.removed = texts(n[i]["removed"], path + ".removed");
            s_.changelog.push_back(std::move(c));
        }
    }

    BoardSettings s_;
    std::vector<SettingsIssue> issues_;
    std::size_t errors_ = 0, warnings_ = 0;
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

class PackageLoader {
public:
    PackageResult load(const std::string& path) {
        std::filesystem::path file = toPath(path);
        std::error_code ec;
        if (std::filesystem::is_directory(file, ec) && !findSettings(file)) return std::move(r_);
        if (!listFolder(file.parent_path())) return std::move(r_);

        const std::uintmax_t size = std::filesystem::file_size(file, ec);
        if (ec || size > kMaxSettingsSize) {
            add(Severity::Error, "", ec ? "Could not open the settings file."
                                        : "The settings file is too large.");
            return std::move(r_);
        }
        std::ifstream in(file, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        SettingsResult s = readSettings(text);
        r_.issues = std::move(s.issues);
        r_.settings = std::move(s.settings);
        if (r_.settings) loadLayouts(file.parent_path());
        return std::move(r_);
    }

private:
    void add(Severity severity, const std::string& field, std::string message) {
        r_.issues.push_back({severity, field, std::move(message)});
    }

    // Lists the names in a folder. Comparing against real names, instead of
    // asking whether a file exists, gives the same answer on Windows and Linux.
    bool listFolder(const std::filesystem::path& folder) {
        std::error_code ec;
        std::filesystem::directory_iterator it(folder.empty() ? "." : folder, ec), end;
        for (; !ec && it != end; it.increment(ec)) names_.insert(toUtf8(it->path().filename()));
        if (ec) add(Severity::Error, "", "Could not open the board's folder.");
        return !ec;
    }

    bool findSettings(std::filesystem::path& folder) {
        if (!listFolder(folder)) return false;
        std::vector<std::string> found;
        for (const std::string& name : names_) {
            const std::string ext = lower(toUtf8(toPath(name).extension()));
            if (ext == ".yaml" || ext == ".yml") found.push_back(name);
        }
        names_.clear();
        if (found.size() != 1) {
            add(Severity::Error, "", found.empty()
                                         ? "The folder has no .yaml settings file."
                                         : "The folder has more than one .yaml file.");
            return false;
        }
        folder /= toPath(found[0]);
        return true;
    }

    void loadLayouts(const std::filesystem::path& folder) {
        const BoardSettings& s = *r_.settings;
        bool ok = true;
        for (const std::string& name : s.layoutFiles) {
            const std::string file = name + ".frb";
            if (!names_.count(file)) {
                ok = false;
                std::string message = file + " is missing.";
                for (const std::string& other : names_) {
                    if (lower(other) == lower(file))
                        message += " The folder has " + other + ", with different capital letters.";
                }
                add(Severity::Error, "frbFiles", message);
                continue;
            }
            ReadResult layout = readBoardFile(toUtf8(folder / toPath(file)));
            for (const std::string& note : layout.notes)
                add(Severity::Warning, "frbFiles", file + ": " + note);
            if (layout.board) {
                r_.layouts.push_back(std::move(*layout.board));
            } else {
                ok = false;
                add(Severity::Error, "frbFiles", file + ": " + layout.error);
            }
        }
        if (!ok) r_.layouts.clear();
        if (!r_.layouts.empty()) compare(s, r_.layouts.front());
    }

    // Both files hold these. The target may differ, because the game takes it
    // from the settings.
    void compare(const BoardSettings& s, const Board& b) {
        const auto same = [&](const char* field, int settings, int board) {
            if (settings != board) {
                add(Severity::Warning, field, "This is " + std::to_string(settings) +
                                                  " here but " + std::to_string(board) +
                                                  " in the board file. The board file is used.");
            }
        };
        same("initialCash", s.initialCash, b.initialCash);
        same("baseSalary", s.baseSalary, b.baseSalary);
        same("salaryIncrement", s.salaryIncrement, b.salaryIncrement);
        same("maxDiceRoll", s.maxDiceRoll, b.maxDiceRoll);
        const LoopMode mode = s.looping ? s.looping->mode : LoopMode::None;
        if (mode != b.loopMode) {
            add(Severity::Warning, "looping.mode",
                "The looping mode here does not match the board file.");
        }
    }

    PackageResult r_;
    std::set<std::string> names_;
};

} // namespace

const std::string& textFor(const LocalizedText& text, const std::string& language) {
    static const std::string empty;
    auto it = text.find(language);
    if (it == text.end() || it->second.empty()) it = text.find("en");
    return it == text.end() ? empty : it->second;
}

SettingsResult readSettings(const std::string& yaml) { return SettingsReader().read(yaml); }

bool PackageResult::ok() const {
    return settings && !layouts.empty() &&
           std::none_of(issues.begin(), issues.end(),
                        [](const SettingsIssue& i) { return i.severity == Severity::Error; });
}

PackageResult loadPackage(const std::string& path) { return PackageLoader().load(path); }

} // namespace boardfile
