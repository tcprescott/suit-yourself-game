#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <thread>

#include <miniz.h>

#include "boardfile/io.h"
#include "community/boards.h"
#include "community/pack.h"
#include "community/packs.h"
#include "community/release.h"
#include "files.h"
#include "json.h"
#include "zip.h"

namespace fs = std::filesystem;
using namespace community;

namespace {

int failures = 0;
#define CHECK(cond)                                                                             \
    do {                                                                                        \
        if (!(cond)) {                                                                          \
            ++failures;                                                                         \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond);                      \
        }                                                                                       \
    } while (0)

using Files = std::vector<std::pair<std::string, std::string>>;

std::string makeZip(const Files& files) {
    mz_zip_archive zip{};
    mz_zip_writer_init_heap(&zip, 0, 0);
    for (const auto& [name, bytes] : files) {
        // miniz refuses to write unsafe names, so they are put in afterwards.
        mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(), 6);
    }
    void* data = nullptr;
    std::size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&zip, &data, &size);
    std::string out(static_cast<char*>(data), size);
    mz_free(data);
    mz_zip_writer_end(&zip);
    return out;
}

std::string replaced(std::string s, const std::string& from, const std::string& to) {
    for (std::size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
}

std::string board(int target, const std::string& extra = "") {
    return "name:\n  en: Test\ndesc:\n  en: A test.\nruleSet: Easy\ntheme: Mario\ninitialCash: 1000\ntargetAmount: " + std::to_string(target) +
           "\nbaseSalary: 100\nsalaryIncrement: 50\nmaxDiceRoll: 6\nfrbFiles:\n  - test\nbackground: bgTest\nlooping:\n  mode: None\n  radius: 0\n  horizontalPadding: 0\n  verticalSquareCount: 0\ntourMode:\n  bankruptcyLimit: 1\n  opponent1: Mario\n  opponent2: Luigi\n  opponent3: Peach\n  clearRank: 2\n" + extra;
}

std::string layout() {
    boardfile::Board b;
    b.squares.resize(3);
    b.squares[0].type = boardfile::SquareType::Bank;
    b.squares[1].x = 64;
    b.squares[2].x = 128;
    const auto written = boardfile::writeBoard(b);
    return std::string(written.bytes.begin(), written.bytes.end());
}

template <typename F>
bool eventually(F done) {
    for (int i = 0; i < 500; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

void testJson() {
    const auto j = readJson(R"({"a": [1, -2.5, 1e3, true, null], "b": "x\n\u00e9\ud83d\ude00\/", "c": {}})");
    CHECK(j && (*j)["a"].list.size() == 5 && (*j)["a"].list[1].number == -2.5 && (*j)["a"].list[2].number == 1000);
    CHECK(j && (*j)["b"].string == "x\n\xC3\xA9\xF0\x9F\x98\x80/" && (*j)["nothing"]["at all"].text().empty());
    for (const char* bad : {"", "{", "[1,]", "\"\\ud83d\"", "\"\\u12", "nul", "[1] 2", "{\"a\" 1}", "-", "1e999", "\"\\"})
        CHECK(!readJson(bad));
    CHECK(!readJson(std::string(100000, '[')));
    std::string many = "[0";
    for (int i = 0; i < 600000; ++i) many += ",0";
    CHECK(!readJson(many + "]"));
    // Damaged text may be refused, but nothing else.
    std::mt19937 random(1);
    const std::string good = R"([{"slug":"a-b","nameEn":"\u00e9","frbFiles":["x"],"authors":[{"name":"n"}],"lastUpdated":1.5e12}])";
    for (int i = 0; i < 20000; ++i) {
        std::string s = good;
        for (int k = 0; k < 3; ++k) s[random() % s.size()] = static_cast<char>(random());
        s.resize(random() % (s.size() + 1));
        (void)readCatalog(s);
    }
}

void testCatalog() {
    const std::string list = R"([{"slug":"hotel","nameEn":" The \n Hotel","descEn":"d","authors":[{"name":"A"},{"name":"B"}],"currentVersion":3,)"
                             R"("lastUpdated":1700000000000,"uploadDate":1600000000000,"ruleSet":"Easy","frbFiles":["a","b"],"background":"bgX",)"
                             R"("backgroundData":{"name":"X","download":["https://drive.google.com/x","https://nikkums.io/cswt/Backgrounds/bgX.background.zip"]}},)"
                             R"({"slug":"../evil","nameEn":"E"},{"slug":"noname"},{"slug":"plain","nameEn":"P"},{"slug":"hotel","nameEn":"Second"}])";
    const auto entries = readCatalog(list);
    CHECK(entries && entries->size() == 2);
    if (entries && !entries->empty()) {
        const Entry& e = entries->front();
        CHECK(e.name == "The Hotel" && e.authors == "A, B" && e.version == "3" && e.easy && e.layouts == 2);
        CHECK(e.updated == 1700000000000 && e.backgroundUrl == "https://nikkums.io/cswt/Backgrounds/bgX.background.zip");
        CHECK(boardUrl(e) == "https://fortunestreetmodding.github.io/boards/hotel.zip");
    }
    // The site puts the list in a string.
    const std::string wrapped = "\"" + replaced(replaced(list, "\\", "\\\\"), "\"", "\\\"") + "\"";
    CHECK(readCatalog(wrapped) && readCatalog(wrapped)->size() == 2);
    CHECK(!readCatalog("{}") && !readCatalog("[]") && !readCatalog("<html>"));

    CHECK(isMediaUrl("https://nikkums.io/cswt/BGM/a.music.zip"));
    for (const char* bad : {"http://nikkums.io/cswt/a.zip", "https://nikkums.io.evil.com/cswt/a", "https://nikkums.io/cswt/../a", "file:///etc/passwd",
                            "https://nikkums.io/cswt/a b", "https://nikkums.io/cswt/a\n-o x", "-o", ""})
        CHECK(!isMediaUrl(bad));

    const auto file = readModFile(R"({"_sVersion":"v3","_aFiles":[
        {"_sFile":"old.zip","_nFilesize":5,"_tsDateAdded":1,"_sDownloadUrl":"https://gamebanana.com/dl/1"},
        {"_sFile":"new.zip","_nFilesize":6,"_tsDateAdded":2,"_sDownloadUrl":"https://gamebanana.com/dl/2"},
        {"_sFile":"new.exe","_nFilesize":6,"_tsDateAdded":3,"_sDownloadUrl":"https://gamebanana.com/dl/3"},
        {"_sFile":"bad.zip","_nFilesize":6,"_tsDateAdded":4,"_sDownloadUrl":"https://evil.com/dl/4"}]})");
    CHECK(file && file->url == "https://gamebanana.com/dl/2" && file->size == 6 && file->version == "v3");
    CHECK(!readModFile("{}"));
}

void testNames() {
    for (const char* good : {"a.frb", "Song.50.brstm", "tex1_4x4_$_6.png", "a b.png", "COM.png", "console.png"}) CHECK(isSafeFileName(good));
    for (const char* bad : {"", ".", "..", ".hidden", "a/b", "a\\b", "C:x", "a.", "a ", "NUL", "nul.png", "com1.yaml", "a\nb", "a\x7f", "x?"}) CHECK(!isSafeFileName(bad));
}

void testZip(const fs::path& folder) {
    const fs::path file = folder / "a.zip", out = folder / "out";
    const std::atomic<bool> no{false};
    std::vector<std::string> seen;
    const auto where = [&](const std::string& name) { seen.push_back(name); return isSafeFileName(name) ? out / name : fs::path(); };
    writeFile(file, makeZip({{"one.txt", std::string(100000, 'x')}, {"two.txt", ""}}));
    CHECK(unzip(file, {1000000, 10}, where, no).empty());
    CHECK(readFile(out / "one.txt", 1000000) == std::string(100000, 'x') && fs::exists(out / "two.txt"));
    CHECK(!unzip(file, {99999, 10}, where, no).empty());
    CHECK(!unzip(file, {1000000, 1}, where, no).empty());
    CHECK(unzip(file, {1000000, 10}, where, std::atomic<bool>(true)) == kCancelled);
    // A path that leads out of the folder never reaches the disk.
    seen.clear();
    writeFile(file, replaced(makeZip({{"aa/bb.txt", "x"}}), "aa/bb.txt", "../bb.txt"));
    CHECK(unzip(file, {1000000, 10}, where, no).empty() && seen == std::vector<std::string>{"../bb.txt"} && !fs::exists(folder / "bb.txt"));
    writeFile(file, "no zip");
    CHECK(!unzip(file, {1000000, 10}, where, no).empty() && !unzip(folder / "missing.zip", {1, 1}, where, no).empty());
    // Damaged files must be refused or read, without harm.
    const std::string good = makeZip({{"one.txt", std::string(3000, 'x') + "abc"}, {"two.txt", "some more text"}});
    std::mt19937 random(2);
    for (int i = 0; i < 3000; ++i) {
        std::string s = good;
        for (int k = 0; k < 4; ++k) s[random() % s.size()] = static_cast<char>(random());
        writeFile(file, s);
        (void)unzip(file, {1000000, 10}, where, no);
    }
}

void testSizes() {
    CHECK(sizeInHeaders("HTTP/1.1 302 Found\r\nContent-Length: 5\r\n\r\nHTTP/2 200\r\ncontent-length: 34000000\r\n\r\n") == 34000000u);
    CHECK(!sizeInHeaders("HTTP/1.1 302 Found\r\nContent-Length: 5\r\n\r\nHTTP/2 200\r\n\r\n"));
    CHECK(!sizeInHeaders("") && !sizeInHeaders("content-length:") && !sizeInHeaders("Content-Length: x\n") && !sizeInHeaders("Content-Length: 99999999999999999999999\n"));
    CHECK(siteOf("https://nikkums.io/cswt/a.zip") == "nikkums.io" && siteOf("nonsense").empty());
}

void testBoards(const fs::path& folder) {
    std::map<std::string, std::string> site;
    std::mutex mutex;
    std::vector<std::string> asked;
    const Fetch fetch = [&](const std::string& url, const fs::path& target, std::uint64_t limit, Progress& progress) -> std::string {
        const std::lock_guard lock(mutex);
        asked.push_back(url);
        const auto it = site.find(url);
        if (it == site.end()) return "Not found.";
        if (it->second.size() > limit) return "Too large.";
        progress.done = it->second.size();
        return writeFile(target, it->second) ? "" : "No.";
    };
    const auto count = [&](const std::string& part) {
        const std::lock_guard lock(mutex);
        return std::count_if(asked.begin(), asked.end(), [&](const auto& url) { return url.find(part) != std::string::npos; });
    };
    const auto put = [&](const std::string& url, const std::string& bytes) { const std::lock_guard lock(mutex); site[url] = bytes; };
    const std::string music = "music:\n  download:\n    - https://evil.com/a.zip\n    - https://nikkums.io/cswt/BGM/test.music.zip\n  map: Song.50\n";
    const std::string zipUrl = std::string(kSite) + "boards/test.zip";
    put(catalogUrl(), R"([{"slug":"test","nameEn":"Test","lastUpdated":1000,"currentVersion":1,"background":"bgTest","backgroundData":{"name":"T","download":"https://nikkums.io/cswt/Backgrounds/bgTest.background.zip"}}])");
    put(zipUrl, makeZip({{"test.yaml", board(5000, music)}, {"test.frb", layout()}, {"sub/icon.png", "png"}, {"run.exe", "x"}, {"NUL.png", "x"}}));
    put("https://nikkums.io/cswt/BGM/test.music.zip", makeZip({{"x/Song.50.brstm", "song"}, {"Other.brstm", "x"}}));
    put("https://nikkums.io/cswt/Backgrounds/bgTest.background.zip", makeZip({{"bgTest.cmpres", "bg"}, {"bgTest.scene", "s"}, {"icon.png", "other"}, {"a.txt", "x"}}));

    std::atomic<int> measured{0};
    std::atomic<bool> tells{true};
    const Measure measure = [&](const std::string& url, Progress&) -> std::optional<std::uint64_t> {
        ++measured;
        if (!tells) return std::nullopt;
        return url.find("music.zip") != std::string::npos ? 34000000u : 1200000u;
    };
    Boards boards(folder / "boards", folder / "community", fetch, measure);
    boards.refresh();
    CHECK(eventually([&] { return !boards.loadingList(); }) && boards.list()->size() == 1);
    Entry e = boards.list()->front();
    CHECK(boards.media(e, {}).background && !boards.media(e, {}).measured && measured == 0); // nothing is asked before the board is there
    CHECK(eventually([&] { return boards.preview(e)->ready; }) && boards.preview(e)->error.empty() && boards.preview(e)->layouts.size() == 1);
    if (!boards.preview(e)->error.empty()) std::printf("preview: %s\n", boards.preview(e)->error.c_str());
    CHECK(boards.installed().empty() && !boards.takeChanged());

    // What comes with it is measured once, and nothing of it is downloaded.
    const auto sized = [&] { return boards.media(e, *boards.preview(e)); };
    CHECK(eventually([&] { return sized().measured; }) && sized().music && sized().background && sized().site == "nikkums.io");
    CHECK(sized().bytes == 35200000u && sizeText(*sized().bytes) == "35.2 MB" && measured == 2 && count("nikkums") == 0);
    tells = false;
    boards.refresh(true);
    CHECK(eventually([&] { return sized().measured; }) && !sized().bytes);

    const auto install = [&](bool media) {
        boards.install(e, media);
        CHECK(eventually([&] { return !boards.status("test").busy(); }));
        return boards.status("test");
    };
    const fs::path home = folder / "boards" / "test";
    CHECK(install(false).step == Status::Step::Done);
    CHECK(count("test.zip") == 1); // the preview's
    CHECK(boards.installed().count("test") && !boards.installed()["test"].media && !boards.installed()["test"].edited && boards.takeChanged());
    CHECK(fs::exists(home / "test.frb") && fs::exists(home / "icon.png") && !fs::exists(home / "run.exe") && !fs::exists(home / "NUL.png"));
    CHECK(!fs::exists(home / "Song.50.brstm"));

    CHECK(install(true).message.empty());
    CHECK(readFile(home / "Song.50.brstm", 100) == "song" && !fs::exists(home / "Other.brstm"));
    CHECK(readFile(home / "bgTest.cmpres", 100) == "bg" && fs::exists(home / "bgTest.scene") && readFile(home / "icon.png", 100) == "png");
    CHECK(boards.installed()["test"].media && count("evil.com") == 0);

    // A new version keeps the music, and a board that the player changed.
    writeFile(home / "test.yaml", board(7777, music));
    boards.rescan();
    CHECK(boards.installed()["test"].edited);
    put(zipUrl, makeZip({{"test.yaml", board(6000, music)}, {"test.frb", layout()}}));
    e.updated = 2000;
    e.version = "2";
    CHECK(install(true).message.find("test-edited") != std::string::npos);
    CHECK(count("music.zip") == 1 && count("background.zip") == 1);
    CHECK(readFile(home / "Song.50.brstm", 100) == "song" && readFile(home / "test.yaml", 10000) == board(6000, music));
    CHECK(readFile(folder / "boards" / "test-edited" / "test.yaml", 10000) == board(7777, music));
    CHECK(boards.installed().size() == 1 && boards.installed()["test"].version == "2" && !boards.installed()["test"].edited);

    // A board that is no good leaves the old one alone.
    e.updated = 3000;
    put(zipUrl, makeZip({{"test.yaml", "nonsense"}, {"test.frb", "x"}}));
    CHECK(install(true).step == Status::Step::Failed && boards.installed()["test"].version == "2");
    put(zipUrl, makeZip({{"test.yaml", replaced(board(1, ""), "- test", "- ../../test")}, {"test.frb", layout()}}));
    CHECK(install(true).step == Status::Step::Failed);

    // Without its music it can still be played.
    CHECK(boards.remove("test").empty() && !fs::exists(home) && boards.installed().empty());
    put(zipUrl, makeZip({{"test.yaml", board(5000, music)}, {"test.frb", layout()}}));
    { const std::lock_guard lock(mutex); site.erase("https://nikkums.io/cswt/BGM/test.music.zip"); }
    const Status partly = install(true);
    CHECK(partly.step == Status::Step::Done && partly.message.find("Music: Not found.") != std::string::npos && !boards.installed()["test"].media);

    // The player's own folder of the same name is left alone.
    CHECK(boards.remove("test").empty());
    fs::create_directories(home);
    writeFile(home / "mine.yaml", "mine");
    CHECK(install(false).step == Status::Step::Done && boards.installed()["test"].folder.filename() == "test-2" && fs::exists(home / "mine.yaml"));
    CHECK(fs::is_empty(folder / "community" / "unpack"));

    // Offline, the list from the last time is still there.
    { const std::lock_guard lock(mutex); site.clear(); }
    Boards later(folder / "boards", folder / "community", fetch);
    later.refresh(true);
    CHECK(eventually([&] { return !later.loadingList(); }) && later.list()->size() == 1 && later.listError() == "Not found.");
}

void testPacks(const fs::path& folder) {
    std::map<std::string, std::string> site{
        {modUrl(691121), R"({"_aFiles":[{"_sFile":"p.zip","_tsDateAdded":1,"_sDownloadUrl":"https://gamebanana.com/dl/7"}]})"},
        {"https://gamebanana.com/dl/7", makeZip({{"UI/Menu (1)/tex1_4x4_0000000000000001_6.png", "a"}, {"read.txt", "x"}, {"con/tex1_4x4_0000000000000002_6.dds", "b"}, {"preview.png", "x"}})}};
    const Fetch fetch = [&](const std::string& url, const fs::path& target, std::uint64_t, Progress&) -> std::string {
        return site.count(url) && writeFile(target, site[url]) ? "" : "Not found.";
    };
    Packs all(folder / "texture_packs", folder / "community", fetch);
    const Pack &faithful = packs()[0], &hq = packs()[1];
    const auto wait = [&](const Pack& pack) {
        CHECK(eventually([&] { return !all.status(pack.id).busy(); }));
        return all.status(pack.id);
    };
    all.download(faithful);
    CHECK(wait(faithful).step == Status::Step::Done && all.installed()["faithful-uhd"] == 2 && all.takeChanged());
    CHECK(fs::exists(all.folder("faithful-uhd") / "UI" / "Menu (1)" / "tex1_4x4_0000000000000001_6.png"));
    CHECK(fs::exists(all.folder("faithful-uhd") / "_con_" / "tex1_4x4_0000000000000002_6.dds"));
    writeFile(folder / "1.zip", makeZip({{"ST7/tex1_4x4_0000000000000001_6.png", "a"}}));
    writeFile(folder / "2.zip", makeZip({{"ST7/Dice/tex1_4x4_0000000000000003_6.png", "a"}}));
    all.add(hq, {folder / "1.zip", folder / "2.zip"});
    CHECK(wait(hq).step == Status::Step::Done && all.installed()["hq"] == 2);
    writeFile(folder / "3.zip", makeZip({{"a.txt", "a"}}));
    all.add(hq, {folder / "3.zip"});
    CHECK(wait(hq).step == Status::Step::Failed && all.installed()["hq"] == 2);
    CHECK(all.remove("hq").empty() && all.installed().size() == 1 && !fs::exists(all.folder("hq")));
}

} // namespace

// Installs every board of a copy of the site; see site_replica.py.
void testSite(const fs::path& site, const fs::path& folder) {
    const Fetch fetch = [&](const std::string& url, const fs::path& target, std::uint64_t limit, Progress&) -> std::string {
        if (url.rfind(kSite, 0) != 0) return "Not here.";
        const auto bytes = readFile(site / url.substr(std::string(kSite).size()), limit);
        return bytes && writeFile(target, *bytes) ? "" : "Not found.";
    };
    Boards boards(folder / "all", folder / "all_work", fetch);
    boards.refresh();
    CHECK(eventually([&] { return !boards.loadingList(); }));
    const auto list = boards.list();
    std::size_t bad = 0;
    for (const Entry& e : *list) boards.install(e, false);
    for (const Entry& e : *list) {
        while (boards.status(e.slug).busy()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        const Status status = boards.status(e.slug);
        if (status.step != Status::Step::Done) std::printf("%s: %s\n", e.slug.c_str(), status.message.c_str()), ++bad;
    }
    std::printf("%zu boards, %zu refused, %zu installed\n", list->size(), bad, boards.installed().size());
    CHECK(boards.installed().size() == list->size() - bad);
}

void testRelease() {
    for (const char* good : {"0.1.8", "v0.1.8"}) CHECK(readVersion(good) && readVersion(good)->text() == "0.1.8");
    for (const char* bad : {"", "v", "vv0.1.8", "V0.1.8", "0.1", "0.1.", "0.1.8.", "0.1.8.1", "0.1.8-rc1", " 0.1.8", "0.1.8 ", "0.-1.8", "0.+1.8", "0..8",
                            "0.1.123456", "0.1.99999999999999999999", "0.1.8/../../evil", "8391223"})
        CHECK(!readVersion(bad));
    CHECK(!readVersion(std::string_view("0.1.8\0", 6)));
    CHECK(*readVersion("0.1.10") > *readVersion("0.1.9") && *readVersion("1.0.0") > *readVersion("0.99.99") && *readVersion("v0.2.0") == *readVersion("0.2.0"));

    const std::string answer = R"({"tag_name":"v0.1.9","name":"<b>Anything</b>","html_url":"https://evil.example/","draft":false,"prerelease":false,"body":"%s%n",
        "assets":[{"name":"SuitYourself-0.1.9-Setup.exe","state":"uploaded","browser_download_url":"https://evil.example/a.exe"},
                  {"name":"SuitYourself-0.1.9-x86_64.AppImage","state":"uploaded"},{"name":"SuitYourself-0.1.9.dmg","state":"starter"}]})";
    const auto windows = readRelease(answer, System::Windows);
    CHECK(windows && windows->version == *readVersion("0.1.9"));
    CHECK(community::kHasReleases);
    CHECK(windows && windows->page == "https://github.com/" SUIT_YOURSELF_RELEASES "/releases/tag/v0.1.9");
    CHECK(readRelease(answer, System::Linux));
    CHECK(!readRelease(answer, System::Mac)); // still being added
    CHECK(readRelease(replaced(answer, "starter", "uploaded"), System::Mac));
    CHECK(!readRelease(replaced(answer, "\"draft\":false", "\"draft\":true"), System::Windows));
    CHECK(!readRelease(replaced(answer, "\"prerelease\":false", "\"prerelease\":true"), System::Windows));
    CHECK(!readRelease(replaced(answer, "v0.1.9", "v0.1.9/../../../evil"), System::Windows));
    CHECK(!readRelease(replaced(answer, "\"v0.1.9\"", "19"), System::Windows));
    CHECK(!readRelease(replaced(answer, "\"v0.1.9\"", "[\"v0.1.9\"]"), System::Windows));
    for (const char* bad : {"", "null", "[]", "{}", "\"v0.1.9\"", "<html>", R"({"message":"Not Found"})", R"({"tag_name":"v0.1.9"})", R"({"tag_name":"v0.1.9","assets":{}})",
                            R"({"tag_name":"v0.1.9","assets":[1,null,[],"x"]})"})
        CHECK(!readRelease(bad, System::Windows));
    // Cut off or damaged anywhere, it is read as a version or not at all.
    std::mt19937 random(1);
    for (std::size_t i = 0; i < answer.size(); ++i) CHECK(!readRelease(answer.substr(0, i), System::Windows));
    for (int i = 0; i < 20000; ++i) {
        std::string damaged = answer;
        for (int n = 0; n < 3; ++n) damaged[random() % damaged.size()] = static_cast<char>(random());
        if (const auto release = readRelease(damaged, System::Windows))
            CHECK(release->page.find_first_not_of("v0123456789.", std::string("https://github.com/" SUIT_YOURSELF_RELEASES "/releases/tag/").size()) == std::string::npos);
    }
}

void testPack() {
    std::mt19937 random(1);
    std::vector<std::uint8_t> bytes(5120);
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::uint8_t>(i % 40 < 20 ? random() % 128 : 0);
    const auto packed = pack(bytes);
    CHECK(packed.size() < bytes.size() / 2);
    CHECK(unpack(packed.data(), packed.size(), bytes.size()) == bytes);
    CHECK(!unpack(packed.data(), packed.size(), bytes.size() - 1));
    CHECK(!unpack(packed.data(), packed.size(), bytes.size() + 1));
    CHECK(!unpack(packed.data(), packed.size() / 2, bytes.size()));
    CHECK(!unpack(packed.data(), 0, bytes.size()));
    for (int i = 0; i < 2000; ++i) {
        auto damaged = packed;
        for (int n = 0; n < 3; ++n) damaged[random() % damaged.size()] = static_cast<std::uint8_t>(random());
        if (const auto got = unpack(damaged.data(), damaged.size(), bytes.size())) CHECK(got->size() == bytes.size());
    }
}

int main(int argc, char** argv) {
    const fs::path folder = fs::temp_directory_path() / ("community_" + std::to_string(std::random_device{}()));
    fs::create_directories(folder / "zip");
    testJson();
    testPack();
    testRelease();
    testCatalog();
    testNames();
    testZip(folder / "zip");
    testSizes();
    testBoards(folder);
    testPacks(folder);
    if (argc > 1) testSite(argv[1], folder);
    fs::remove_all(folder);
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
