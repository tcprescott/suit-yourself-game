#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

#include "boardfile/io.h"
#include "boardfile/settings.h"

using namespace boardfile;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static const std::string kBase = R"(
name:
  en: Test Board
  fr: Plateau
desc:
  en: "A board: for tests"
ruleSet: Easy
theme: DragonQuest
initialCash: 1000
targetAmount: 50000
baseSalary: 100
salaryIncrement: 100
maxDiceRoll: 6
background: bg001
tourMode:
  opponent1: Mario
  opponent2: Slime
  opponent3: Patty
)";
static const std::string kLayout = "frbFiles:\n  - test\n";

static std::string replaced(std::string s, const std::string& from, const std::string& to) {
    const auto at = s.find(from);
    CHECK(at != std::string::npos);
    return at == std::string::npos ? s : s.replace(at, from.size(), to);
}

static bool hasIssue(const std::vector<SettingsIssue>& issues, Severity sev,
                     const std::string& field) {
    return std::any_of(issues.begin(), issues.end(), [&](const SettingsIssue& i) {
        return i.severity == sev && i.field == field;
    });
}
static void expect(const std::string& yaml, Severity severity, const std::string& field) {
    const auto r = readSettings(yaml);
    if (!hasIssue(r.issues, severity, field)) std::printf("no issue for: %s\n", field.c_str());
    CHECK(hasIssue(r.issues, severity, field));
}

static void testFull() {
    std::string cards = "ventureCards:\n";
    for (int i = 0; i < 128; ++i) cards += i % 2 ? "  - 1 # on\n" : "  - 0\n";
    const auto r = readSettings(kBase + kLayout + cards + R"(
mapIcon: p_test
looping: {mode: Vertical, radius: 26.5, horizontalPadding: 1, verticalSquareCount: 16}
switchRotationOriginPoints: [{x: -64, y: 32}]
music:
  download: https://example.com/a.zip
  map: [Song_A.50, Song-B]
  stock: Stock.255
  win:
districtNames:
  en: [One, Two]
shopNames:
  en: {5: Paper, 100: Gold}
mutators:
  rollShopPriceMultiplier: {maxRoll: 4}
  shopPrice: {numerator: 1, denominator: 3, affectShopRank: true}
  stockPrice: {enabled: false, constant: -12}
authors:
  - {name: A, url: "https://example.com"}
changelog:
  - {version: 1.10, added: First, changed: [x, y]}
tags: [Special]
notes: |
  Line 1
  Line 2
)");
    CHECK(r.issues.empty());
    for (const auto& i : r.issues) std::printf("%s: %s\n", i.field.c_str(), i.message.c_str());
    if (!r.settings) return;
    const BoardSettings& s = *r.settings;
    CHECK(textFor(s.name, "fr") == "Plateau" && textFor(s.name, "de") == "Test Board");
    CHECK(textFor(s.description, "en") == "A board: for tests");
    CHECK(textFor({}, "en").empty());
    CHECK(s.rules == RuleSet::Easy && s.theme == Theme::DragonQuest);
    CHECK(s.targetAmount == 50000);
    CHECK(s.layoutFiles == std::vector<std::string>{"test"});
    CHECK(s.looping && s.looping->mode == LoopMode::Vertical && s.looping->radius == 26.5);
    CHECK(s.switchRotationOrigins.size() == 1 && s.switchRotationOrigins[0].x == -64);
    CHECK(s.tour.opponents[2] == "Patty" && !s.tour.initialCash);
    CHECK(s.music.size() == 2 && s.music.at("map").size() == 2);
    CHECK(s.music.at("map")[0].volume == 50 && !s.music.at("map")[1].volume);
    CHECK(s.music.at("stock")[0].file == "Stock.255");
    CHECK(s.musicDownloads.size() == 1);
    CHECK(s.ventureCards && !(*s.ventureCards)[0] && (*s.ventureCards)[127]);
    CHECK(s.districtNames.at("en")[1] == "Two");
    CHECK(s.shopNames.at("en").at(100) == "Gold");
    CHECK(s.mutators.rollShopPriceMaxRoll == 4);
    CHECK(s.mutators.shopPrice && s.mutators.shopPrice->denominator == 3 &&
          s.mutators.shopPrice->affectShopRank);
    CHECK(!s.mutators.stockPrice);
    CHECK(s.authors.size() == 1 && s.changelog.size() == 1);
    CHECK(s.changelog[0].version == "1.10" && s.changelog[0].changed.size() == 2);
    CHECK(s.notes == "Line 1\nLine 2\n");

    // Everything survives being written and read again.
    const std::string text = writeSettings(s);
    const auto again = readSettings(text);
    CHECK(again.issues.empty());
    CHECK(again.settings && writeSettings(*again.settings) == text);
    CHECK(again.settings && again.settings->notes == s.notes &&
          again.settings->shopNames == s.shopNames && again.settings->name == s.name &&
          again.settings->ventureCards == s.ventureCards &&
          again.settings->music.at("map")[0].volume == 50 &&
          again.settings->mutators.shopPrice->affectShopRank &&
          again.settings->looping->radius == 26.5);
}

static void testSaving() {
    BoardSettings s = *readSettings(kBase + kLayout).settings;
    s.name["en"] = "It's: \"odd\" #1 \xC3\xA9\n- yes";
    s.notes = "  indented\n\ttab";
    s.maxDiceRoll = 8;
    s.layoutFiles.clear();
    std::vector<Board> layouts(2);
    for (Board& b : layouts) b.squares.resize(3);

    const auto root = std::filesystem::temp_directory_path() /
                      ("boardfile_save_" + std::to_string(std::random_device{}()));
    const std::string file = (root / "sub" / "my_board.yaml").string();
    CHECK(savePackage(s, layouts, file).empty());
    CHECK((s.layoutFiles == std::vector<std::string>{"my_board", "my_board_2"}));
    CHECK(layouts[1].maxDiceRoll == 8 && layouts[1].targetAmount == 32767);
    const auto r = loadPackage((root / "sub").string());
    CHECK(r.ok() && r.issues.empty());
    CHECK(r.settings && r.settings->name == s.name && r.settings->notes == s.notes);
    CHECK(r.settings && r.settings->targetAmount == 50000);
    CHECK(r.layouts == layouts);

    // Nothing is written if the result could not be loaded.
    const auto bad = root / "bad";
    CHECK(!savePackage(s, layouts, (bad / "my board.yaml").string()).empty());
    std::vector<Board> none;
    CHECK(!savePackage(s, none, (bad / "b.yaml").string()).empty());
    s.tour.opponents[0] = "Nobody";
    CHECK(!savePackage(s, layouts, (bad / "b.yaml").string()).empty());
    CHECK(!std::filesystem::exists(bad));
    std::filesystem::remove_all(root);
}

static void testProblems() {
    const auto E = Severity::Error;
    const auto W = Severity::Warning;
    const std::string ok = kBase + kLayout;
    CHECK(readSettings(ok).issues.empty());
    CHECK(!readSettings("").settings);
    CHECK(!readSettings("just text").settings);
    CHECK(!readSettings("a: [1, 2").settings);
    CHECK(!readSettings(std::string(2u << 20, ' ')).settings);
    CHECK(!readSettings(std::string(100000, '[')).settings);

    expect(kBase, E, "frbFile1");
    expect(kBase + "frbFiles: []\n", E, "frbFiles");
    expect(kBase + "frbFile1: a\nfrbFile3: c\n", E, "frbFile3");
    expect(ok + "frbFile1: a\n", W, "frbFile1");
    for (const char* bad : {"../secret", "a/b", "C:x", "\"a\\\\b\"", "a.frb", "\"\""})
        expect(kBase + "frbFiles: [" + bad + "]\n", E, "frbFiles[0]");
    expect(replaced(ok, "bg001", "../x"), E, "background");
    expect(ok + "mapIcon: fourteen_chars\n", E, "mapIcon");
    expect(replaced(ok, "ruleSet: Easy", "ruleSet: Hard"), E, "ruleSet");
    expect(replaced(ok, "ruleSet: Easy", ""), E, "ruleSet");
    expect(replaced(ok, "Cash: 1000", "Cash: lots"), E, "initialCash");
    expect(replaced(ok, "Roll: 6", "Roll: 10"), E, "maxDiceRoll");
    expect(replaced(ok, "en: Test Board", "de: Test"), E, "name.en");
    expect(replaced(ok, "fr: Plateau", "xx: Plateau"), W, "name.xx");
    expect(replaced(ok, "Slime", "Sonic"), E, "tourMode.opponent2");
    expect(ok + "music: {map: ../x}\n", E, "music.map");
    expect(ok + "music: {map: x.256}\n", E, "music.map");
    expect(ok + "music: {map: x.y}\n", E, "music.map");
    expect(ok + "music: {download: 'file:///x'}\n", E, "music.download");
    expect(ok + "music: {dance: x}\n", W, "music.dance");
    expect(ok + "ventureCards: [1, 0]\n", E, "ventureCards");
    expect(ok + "shopNames: {en: {101: x}}\n", E, "shopNames.en");
    expect(ok + "mutators: {other: {}}\n", E, "mutators.other");
    expect(ok + "mutators: {shopPrice: {denominator: 0}}\n", E, "mutators.shopPrice.denominator");
    expect(ok + "looping: {mode: Both}\n", E, "looping.radius");
    expect(ok + "authors: [{name: A, url: 'javascript:x'}]\n", W, "authors[0].url");
    expect(ok + "surprise: 1\n", W, "surprise");
    expect(ok + "theme: Mario\n", E, "theme");

    // Aliases work, but a small file must not grow into a huge one through them.
    CHECK(readSettings(ok + "notes: &a hello\ntags: [*a, *a]\n").settings->tags == std::vector<std::string>(2, "hello"));
    std::string bomb = ok + "changelog:\n  - &c\n    version: 1\n    added: &l [x";
    for (int i = 0; i < 20000; ++i) bomb += ",x";
    bomb += "]\n";
    for (int i = 0; i < 60000; ++i) bomb += "  - *c\n";
    CHECK(!readSettings(bomb).settings);
    CHECK(!readSettings(ok + "notes: &n " + std::string(400000, 'x') + "\ntags: [*n,*n,*n,*n,*n,*n,*n,*n,*n,*n,*n]\n").settings);
    std::string doubling = ok + "a0: &a0 [x,x]\n";
    for (int i = 1; i < 200; ++i) {
        const std::string last = "*a" + std::to_string(i - 1);
        doubling += "a" + std::to_string(i) + ": &a" + std::to_string(i) + " [" + last + " ," + last + " ]\n";
    }
    CHECK(!readSettings(doubling).settings);
    CHECK(!readSettings(ok + "notes: &a [*a ]\n").settings);
    CHECK(!readSettings(ok + std::string(5000, 'k') + ": {en: x}\n").settings);
    // Neither may the list of what is wrong with it.
    std::string wrong = ok;
    for (int i = 0; i < 10000; ++i) wrong += "k" + std::to_string(i) + ": x\n";
    CHECK(readSettings(wrong).issues.size() == 500);
    CHECK(!readSettings(wrong + "theme: Mario\n").issues.empty());
    CHECK(hasIssue(readSettings(wrong + "theme: Mario\n").issues, E, "theme"));
    std::string layouts = kBase + "frbFiles: [test";
    for (int i = 0; i < 300; ++i) layouts += ",test";
    expect(layouts + "]\n", E, "frbFiles");

    // Random damage must never crash the reader.
    std::mt19937 rng(1);
    const std::string chars = "{}[]:,-&*!|>'\"%@` \n#\t\0a1";
    for (int i = 0; i < 5000; ++i) {
        std::string bad = ok + "music: {map: [a, b]}\nshopNames: {en: {5: x}}\n";
        for (int k = 0; k < 4; ++k) bad[rng() % bad.size()] = chars[rng() % chars.size()];
        readSettings(bad);
    }
}

static void testPackage() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "boardsettings_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto write = [&](const char* name, const std::string& text) {
        std::ofstream(dir / name, std::ios::binary) << text;
    };
    CHECK(!loadPackage((dir / "none.yaml").string()).ok());
    CHECK(!loadPackage(dir.string()).ok());

    Board b;
    b.squares.resize(3);
    CHECK(writeBoardFile(b, (dir / "test.frb").string()).empty());
    write("board.yaml", kBase + kLayout);
    for (const fs::path& p : {dir, dir / "board.yaml"}) {
        const PackageResult r = loadPackage(p.string());
        CHECK(r.ok() && r.issues.empty() && r.layouts.size() == 1);
    }

    b.maxDiceRoll = 7;
    CHECK(writeBoardFile(b, (dir / "test.frb").string()).empty());
    PackageResult r = loadPackage(dir.string());
    CHECK(r.ok() && hasIssue(r.issues, Severity::Warning, "maxDiceRoll"));

    write("board.yaml", kBase + "frbFiles: [test, Test]\n");
    r = loadPackage(dir.string());
    CHECK(!r.ok() && r.settings && r.layouts.empty());
    CHECK(r.issues.back().message.find("capital letters") != std::string::npos);

    write("test.frb", "not a board");
    write("board.yaml", kBase + kLayout);
    CHECK(!loadPackage(dir.string()).ok());

    write("second.yml", "");
    CHECK(!loadPackage(dir.string()).settings);
    fs::remove_all(dir);
}

static void testMatch() {
    BoardSettings s;
    s.initialCash = 1500;
    s.targetAmount = 10000;
    s.background = "bg002";
    Board b;
    b.squares.resize(3);
    CHECK(checkSettings(s, {b}).empty());
    s.targetAmount = 1500;
    CHECK(checkSettings(s, {b}).size() == 1 && checkSettings(s, {b})[0].code == IssueCode::LowTarget);
    s.targetAmount = 99999999;
    CHECK(checkSettings(s, {b}).size() == 1 && checkSettings(s, {b})[0].code == IssueCode::HighTarget);
    s.targetAmount = 10000;
    b.squares[2].type = SquareType::LiftStart;
    CHECK(checkSettings(s, {b}).size() == 1 && checkSettings(s, {b})[0].square == 2);
    s.background = "bg001";
    CHECK(checkSettings(s, {b}).empty());

    // Cards that need something the board lacks.
    s.ventureCards.emplace();
    (*s.ventureCards)[59] = (*s.ventureCards)[96] = true;
    CHECK(checkSettings(s, {b}).empty());
    s.rules = RuleSet::Easy;
    CHECK(checkSettings(s, {b}).size() == 1 && checkSettings(s, {b})[0].message.find("60, 97.") != std::string::npos);
    s.ventureCards.emplace();
    (*s.ventureCards)[44] = true;
    b.squares[0].type = SquareType::Arcade;
    CHECK(checkSettings(s, {b}).size() == 1 && checkSettings(s, {b})[0].code == IssueCode::CardNeedsSquare);
    Board c = b;
    c.squares[1].type = SquareType::TakeABreak;
    CHECK(checkSettings(s, {c}).empty());
    s.ventureCards.reset();
    b.squares[1].type = SquareType::Event;
    b.squares[1].param = 45;
    CHECK(checkSettings(s, {c, b}).size() == 1 && checkSettings(s, {c, b})[0].layout == 1 && checkSettings(s, {c, b})[0].square == 1);
}

int main() {
    testMatch();
    testFull();
    testProblems();
    testPackage();
    testSaving();
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
