#include "boardfile/settings.h"

#include <algorithm>
#include <cctype>
#include <limits>

#include <yaml-cpp/yaml.h>

#include "boardfile/io.h"
#include "paths.h"

namespace boardfile {
namespace {

using YAML::BeginMap;
using YAML::BeginSeq;
using YAML::EndMap;
using YAML::EndSeq;
using YAML::Key;
using YAML::Value;

class Writer {
public:
    std::string write(const BoardSettings& s) {
        out_ << BeginMap;
        texts("name", s.name);
        texts("desc", s.description);
        entry("ruleSet", s.rules == RuleSet::Easy ? "Easy" : "Standard");
        entry("theme", s.theme == Theme::Mario ? "Mario" : "DragonQuest");
        entry("initialCash", s.initialCash);
        entry("targetAmount", s.targetAmount);
        entry("baseSalary", s.baseSalary);
        entry("salaryIncrement", s.salaryIncrement);
        entry("maxDiceRoll", s.maxDiceRoll);
        layouts(s);
        entry("background", s.background);
        if (!s.mapIcon.empty()) entry("mapIcon", s.mapIcon);
        if (!s.bgmId.empty()) entry("bgmId", s.bgmId);
        music(s);
        tour(s.tour);
        mutators(s.mutators);
        names(s);
        about(s);
        out_ << EndMap;
        return std::string(out_.c_str()) + "\n";
    }

private:
    template <typename T>
    void entry(const std::string& key, const T& value) {
        out_ << Key << key << Value << value;
    }

    void texts(const std::string& key, const LocalizedText& text) {
        out_ << Key << key << Value << BeginMap;
        for (const auto& [language, value] : text) entry(language, value);
        if (!text.count("en")) entry("en", "");
        out_ << EndMap;
    }

    void layouts(const BoardSettings& s) {
        // Older tools only know the numbered form, which stops at 4.
        if (s.layoutFiles.size() <= 4) {
            for (std::size_t i = 0; i < s.layoutFiles.size(); ++i)
                entry("frbFile" + std::to_string(i + 1), s.layoutFiles[i]);
        } else {
            entry("frbFiles", s.layoutFiles);
        }
        if (!s.switchRotationOrigins.empty()) {
            out_ << Key << "switchRotationOriginPoints" << Value << BeginSeq;
            for (const Point& p : s.switchRotationOrigins) {
                out_ << BeginMap;
                entry("x", p.x);
                entry("y", p.y);
                out_ << EndMap;
            }
            out_ << EndSeq;
        }
        if (s.looping) {
            const Looping& l = *s.looping;
            out_ << Key << "looping" << Value << BeginMap;
            entry("mode", l.mode == LoopMode::Both       ? "Both"
                          : l.mode == LoopMode::Vertical ? "Vertical"
                                                         : "None");
            entry("radius", l.radius);
            entry("horizontalPadding", l.horizontalPadding);
            entry("verticalSquareCount", l.verticalSquareCount);
            out_ << EndMap;
        }
    }

    void music(const BoardSettings& s) {
        if (s.music.empty() && s.musicDownloads.empty()) return;
        out_ << Key << "music" << Value << BeginMap;
        if (!s.musicDownloads.empty()) entry("download", s.musicDownloads);
        for (const auto& [use, tracks] : s.music) {
            std::vector<std::string> files;
            for (const MusicTrack& t : tracks) files.push_back(t.file);
            if (files.size() == 1) {
                entry(use, files[0]);
            } else {
                entry(use, files);
            }
        }
        out_ << EndMap;
    }

    void tour(const TourMode& t) {
        out_ << Key << "tourMode" << Value << BeginMap;
        entry("bankruptcyLimit", t.bankruptcyLimit);
        if (t.initialCash) entry("initialCash", *t.initialCash);
        for (int i = 0; i < 3; ++i) entry("opponent" + std::to_string(i + 1), t.opponents[i]);
        entry("clearRank", t.clearRank);
        out_ << EndMap;
    }

    void price(const std::string& key, const PriceChange& c, bool shop) {
        out_ << Key << key << Value << BeginMap;
        entry("numerator", c.numerator);
        entry("denominator", c.denominator);
        entry("constant", c.constant);
        if (shop) entry("affectShopRank", c.affectShopRank);
        out_ << EndMap;
    }

    void mutators(const Mutators& m) {
        if (!m.rollShopPriceMaxRoll && !m.shopPrice && !m.stockPrice) return;
        out_ << Key << "mutators" << Value << BeginMap;
        if (m.rollShopPriceMaxRoll) {
            out_ << Key << "rollShopPriceMultiplier" << Value << BeginMap;
            entry("maxRoll", *m.rollShopPriceMaxRoll);
            out_ << EndMap;
        }
        if (m.shopPrice) price("shopPrice", *m.shopPrice, true);
        if (m.stockPrice) price("stockPrice", *m.stockPrice, false);
        out_ << EndMap;
    }

    void names(const BoardSettings& s) {
        if (!s.districtNames.empty()) entry("districtNames", s.districtNames);
        if (!s.shopNames.empty()) entry("shopNames", s.shopNames);
        if (s.ventureCards) {
            out_ << Key << "ventureCards" << Value << BeginSeq;
            for (bool on : *s.ventureCards) out_ << (on ? 1 : 0);
            out_ << EndSeq;
        }
    }

    void about(const BoardSettings& s) {
        if (!s.authors.empty()) {
            out_ << Key << "authors" << Value << BeginSeq;
            for (const Author& a : s.authors) {
                out_ << BeginMap;
                entry("name", a.name);
                if (!a.url.empty()) entry("url", a.url);
                out_ << EndMap;
            }
            out_ << EndSeq;
        }
        if (!s.changelog.empty()) {
            out_ << Key << "changelog" << Value << BeginSeq;
            for (const Change& c : s.changelog) {
                out_ << BeginMap;
                entry("version", c.version);
                if (!c.added.empty()) entry("added", c.added);
                if (!c.changed.empty()) entry("changed", c.changed);
                if (!c.removed.empty()) entry("removed", c.removed);
                out_ << EndMap;
            }
            out_ << EndSeq;
        }
        if (!s.tags.empty()) entry("tags", s.tags);
        if (!s.notes.empty()) entry("notes", s.notes);
    }

    YAML::Emitter out_;
};

} // namespace

std::string writeSettings(const BoardSettings& settings) { return Writer().write(settings); }

std::string savePackage(BoardSettings& settings, std::vector<Board>& layouts,
                        const std::string& path) {
    if (layouts.empty()) return "The board has no layouts.";
    const std::filesystem::path file = toPath(path);
    const std::string stem = toUtf8(file.stem());
    if (!isSafeName(stem)) {
        return "\"" + stem + "\" can't be a file name. Use only letters, digits, _ and -.";
    }

    if (settings.layoutFiles.size() != layouts.size()) {
        settings.layoutFiles = {stem};
        for (std::size_t i = 1; i < layouts.size(); ++i)
            settings.layoutFiles.push_back(stem + "_" + std::to_string(i + 1));
    }
    const auto amount = [](int v) {
        return static_cast<std::uint16_t>(
            std::clamp<int>(v, 0, std::numeric_limits<std::int16_t>::max()));
    };
    for (Board& b : layouts) {
        b.initialCash = amount(settings.initialCash);
        b.targetAmount = amount(settings.targetAmount); // the settings hold the full target
        b.baseSalary = amount(settings.baseSalary);
        b.salaryIncrement = amount(settings.salaryIncrement);
        b.maxDiceRoll = amount(settings.maxDiceRoll);
        b.loopMode = settings.looping ? settings.looping->mode : LoopMode::None;
    }

    // What was written must load again, or the player would lose the board.
    const std::string yaml = writeSettings(settings);
    for (const SettingsIssue& i : readSettings(yaml).issues) {
        if (i.severity == Severity::Error) return i.field + ": " + i.message;
    }

    std::error_code ec;
    const std::filesystem::path folder = file.parent_path();
    if (!folder.empty()) std::filesystem::create_directories(folder, ec);
    if (ec) return "Could not make the board's folder: " + ec.message();
    // The settings go last, so a new board only shows up once it is complete.
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const std::string error =
            writeBoardFile(layouts[i], toUtf8(folder / toPath(settings.layoutFiles[i] + ".frb")));
        if (!error.empty()) return error;
    }
    return writeFile(yaml.data(), yaml.size(), file);
}

} // namespace boardfile
