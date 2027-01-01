// Takes the private parts out of a problem report. With a console.log and a match log (without its ending) as
// arguments, it prints what a report would have of them: "unit.sh --keep FOLDER report_text" leaves the program in FOLDER.
// With: recomp/runtime/src/fs_report_text.cpp
#include "fs_report_text.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>

using namespace ReportText;

namespace {
int failures = 0;

void same(int line, const std::string& got, const std::string& wanted) {
    if (got == wanted) return;
    std::printf("line %d:\n  got    %s\n  wanted %s\n", line, got.c_str(), wanted.c_str());
    ++failures;
}
#define SAME(got, wanted) same(__LINE__, got, wanted)
#define CHECK(what) same(__LINE__, (what) ? "yes" : "no", "yes")

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void words() {
    Cleaner c;
    c.word("Tom", "<name>");
    c.word("Tom Smith", "<name 2>");
    c.word("  ", "<never>");
    c.word("Ren\xC3\xA9", "<name 3>");
    c.word("KXQP7", "<room code>");
    c.folder("D:\\Games\\Smith family\\disc", "<disc>");
    c.folder("/", "<never>");
    SAME(c.clean("Tom and tom, Tom's Tommy atom Tom_board"), "<name> and <name>, <name>'s Tommy atom <name>_board");
    SAME(c.clean("Tom Smith won. TOM SMITH"), "<name 2> won. <name 2>");
    SAME(c.clean("Ren\xC3\xA9 Ren\xC3\xA9" "e Tom\xC3\xA9"), "<name 3> Ren\xC3\xA9" "e Tom\xC3\xA9");
    SAME(c.clean("room KXQP7, kxqp7."), "room <room code>, <room code>.");
    SAME(c.clean("a D:\\Games\\Smith family\\disc\\files b"), "a <disc>\\files b");
    SAME(c.clean("d:/games/smith family/DISC"), "<disc>");
    SAME(c.clean("\"D:\\\\Games\\\\Smith family\\\\disc\""), "\"<disc>\"");
    SAME(c.clean("D:\\Games\\Smith family\\discs"), "D:\\Games\\Smith family\\discs");
    SAME(c.cleanJson(R"({"event":"tom","tom":1,"tom_x":"Tom's shop"})"), R"({"event":"tom","tom":1,"tom_x":"<name>'s shop"})");
}

void patterns() {
    const Cleaner c;
    SAME(c.clean("C:\\Users\\Thomas Smith\\x /home/tom/y /Users/tom"), "C:\\Users\\<user>\\x /home/<user>/y /Users/<user>");
    SAME(c.clean("C:\\\\Users\\\\Tom\\\\x /run/media/tom/disk"), "C:\\\\Users\\\\<user>\\\\x /run/media/<user>/disk");
    SAME(c.clean("open ~/Smith family/games/Castle.txt: a/b"), "open ~/<folders>/Castle.txt: a/b");
    SAME(c.clean("\"%USERPROFILE%\\\\Tom's\\\\x\\\\y.txt\" ~/a/b ~/c/d /usr/e/f"), "\"%USERPROFILE%\\\\<folders>\\\\y.txt\" ~/<folders>/b ~/<folders>/d /usr/e/f");
    SAME(c.clean("~ a~/b/c 50%/2 ~/x.txt ~//x"), "~ a~/b/c 50%/2 ~/x.txt ~//x");
    SAME(c.clean("mail tom.smith+x@mail.example.org."), "mail <e-mail>.");
    SAME(c.clean("0x80@ 5@home a @ b.c"), "0x80@ 5@home a @ b.c");
    SAME(c.clean("from 192.168.1.20:8787 and 8.8.8.8."), "from <network address>:8787 and <network address>.");
    SAME(c.clean("127.0.0.1 32.0.15.9144 27.3.1 1.2.3.4.5 v1.2.3.4"), "127.0.0.1 32.0.15.9144 27.3.1 1.2.3.4.5 v1.2.3.4");
    SAME(c.clean("fe80::1ff:fe23:4567:890a 2001:db8:0:0:0:0:0:1"), "<network address> <network address>");
    SAME(c.clean("00:1F:32:aa:bb:cc 00-1f-32-aa-bb-cc 12:34:56 std::add aurora::gpu 2026-12-31"),
         "<network address> <network address> 12:34:56 std::add aurora::gpu 2026-12-31");
    SAME(c.clean("token=abc123 \"password\": \"x y\" key=F1 Authorization: Bearer abc monkey=1"),
         "token=<hidden> \"password\": \"<hidden> y\" key=<hidden> Authorization: Bearer <hidden> monkey=1");
    SAME(c.clean("[aurora] [0] [aurora::gpu::cache] SQLite version 3.51.3"), "[aurora] [0] [aurora::gpu::cache] SQLite version 3.51.3");
}

void console() {
    Cleaner c;
    c.word("Ana", "<name>");
    SAME(Console("[runtime] args=--x\r\n[runtime] args=\n[runtime] Party mode: room ABCD\n[runtime] Party mode: back in room ABCD\n"
                 "[runtime] Online: from 1: 0041\n[runtime] Online: settings 00\n[runtime] Online: on screen: Ana left.", c),
         "[runtime] args=<hidden>\n[runtime] args=\n[runtime] Party mode: room <room code>\n[runtime] Party mode: back in room <room code>\n"
         "[runtime] Online: on screen: <name> left.\n(2 lines with raw messages of an online match are left out)\n");
    const std::string log = "[runtime] Match log: ~/x/2026-12-31 07-37-36 Castle.txt\n[aurora] [1] [aurora::system_info] CPU model: Apple M3 Max\n"
                            "  Device: Apple M3 Max (IntegratedGPU)\n[runtime-config] video.widescreen=true window=1100x690 native=1x1\n"
                            "[runtime] Match log: C:\\y\\2026-12-31 08-00-00 Delfino Plaza.txt\n[gx] GX worker started\n";
    SAME(MatchLogName(log), "2026-12-31 08-00-00 Delfino Plaza");
    SAME(MatchLogName("nothing"), "");
    SAME(Computer(log), "Processor: Apple M3 Max\nGraphics card: Apple M3 Max (IntegratedGPU)\nWindow: 1100x690\n");
    CHECK(GotGoing(log) && !GotGoing("[aurora] x"));
}

void settings() {
    SAME(Settings("# note\nx = 1\n[video]\nvsync = false\ngraphics_api = \"vulkan\"\nscale = 1.5\n[online]\nname = \"Tom\"\n[paths]\ndvd_root = \"/home/tom\"\n"
                  "roots = [\n \"a = 1\",\n]\nz = true\n[keys]\nup = [\"W\", \"Up\"]\n[\"Tom's\"]\nk = 2\nt = \"\"\"\nq = 3\n\"\"\"\nafter = 4\n[empty]\n"),
         "x = 1\n[video]\nvsync = false\ngraphics_api = \"vulkan\"\nscale = 1.5\n[online]\nname = (a text, left out)\n[paths]\ndvd_root = (a text, left out)\n"
         "roots = (a list, left out)\nz = true\n[keys]\nup = [\"W\", \"Up\"]\n[other]\nk = 2\nt = (a text, left out)\nafter = 4\n");
}

void matches() {
    // "Tom" in the settings as the game writes it, and in the setup as our own text.
    const std::string lines = R"({"event":"start","board_name":"Tom's board","settings":"ffff0054006f006d0000","match_setup":"546f6d2773","players":["Luigi","Tom","roll","Guest"],"squares":[{"name":"Shop #1"}]})"
                              "\n{\"event\":\"roll\",\"value\":4}\n{\"event\":\"decision\",\"data\":\"0054006f006d\"}\n";
    const Match m = CleanMatch("Tom rolls 4\n    roll pays Tom\n", lines, {});
    SAME(m.lines, R"({"event":"start","board_name":"Player 2's board","settings":"ffff0078007800780000","match_setup":"7878782773","players":["Luigi","Player 2","Player 3","Guest"],"squares":[{"name":"Shop #1"}]})"
                  "\n{\"event\":\"roll\",\"value\":4}\n{\"event\":\"decision\",\"data\":\"0054006f006d\"}\n");
    SAME(m.text, "Player 2 rolls 4\n    Player 3 pays Player 2\n");
    CHECK(CleanMatch("Tom", "", {}).text.empty() && CleanMatch("Tom", R"({"players":["Luigi","To)", {}).lines.empty());
}

void rest() {
    SAME(Shorten("a\nb\nc\nd\n", 100, 100), "a\nb\nc\nd\n");
    SAME(Shorten("aa\nbb\ncc\ndd\nee\n", 4, 4), "aa\n(3 lines are left out here)\nee\n");
    const std::string where = "https://github.com/a/b";
    {
        Cleaner known;
        known.word("dorothea", "<name 1>");
        SAME(CleanMatch("Dorothea rolls 4\n", "{\"players\":[\"Dorothea\",\"Luigi\"]}\n", known).text, "Player 1 rolls 4\n");
    }
    SAME(JsonText("a \"b\\\"\r\n\x01 \xC3\xA9\xF0\x9F\x98\x80"), "\"a \\\"b\\\\\\\" \\n  \xC3\xA9\xF0\x9F\x98\x80\"");
    SAME(JsonText("\xFF.\xC3.\xC0\xAF.\xED\xA0\x80.\xF0\x9F"), "\"?.?.??.???.??\"");
    SAME(ReportNumber("{\"number\":\"K7M2QX\"}\n201"), "K7M2QX");
    for (const char* wrong : {"", "{\"number\":\"K7M", "{\"number\":\"K7M2Q%\"}", "{\"number\":\"k7m2qx\"}", "{\"problem\":\"x\"}"}) SAME(ReportNumber(wrong), "");
    const auto logs = std::filesystem::temp_directory_path() / "report_text_logs";
    std::filesystem::remove_all(logs);
    for (const char* name : {"base_100_pid7", "base_300_pid8", "base_200_pid9", "retro_rewind_50_pid1", "x", "base_x_pid3"}) std::filesystem::create_directories(logs / name);
    std::ofstream(logs / "base_200_pid9" / "crash_summary.json") << "{}";
    std::ofstream(logs / "base_200_pid9" / "report-offered") << "";
    const auto runs = Runs(logs, 8);
    CHECK(runs.size() == 3 && runs[0].started == 200 && runs[0].crashed && runs[0].offered && runs[1].started == 100 && !runs[1].crashed && runs[2].started == 50);
    std::filesystem::create_directories(logs / "base_350_pid10");
    std::ofstream(logs / "base_350_pid10" / "crash_freeze.txt") << "";
    CHECK(Runs(logs, 8)[0].frozen && Runs(logs, 8)[0].crashed);
    std::ofstream(logs / "base_350_pid10" / "crash_seh.txt") << "";
    CHECK(!Runs(logs, 8)[0].frozen && Runs(logs, 8)[0].crashed);
    // The system gave this process a number that an earlier run had.
    std::filesystem::create_directories(logs / "base_400_pid10");
    CHECK(Runs(logs, 10).size() == 5 && Runs(logs, 10)[0].started == 350 && Runs(logs, 10)[0].crashed);
    CHECK(Runs(logs / "none", 1).empty());
    std::filesystem::remove_all(logs);
    CHECK(IsGameName("Yoshi") && IsGameName("Player 2") && !IsGameName("Player X") && !IsGameName("yoshi1"));

    // Whatever is in a log, reading it ends and stays within the text.
    std::mt19937 random(3);
    const std::string letters = "a1:.@/\\ \"=-[]{},\n\xC3\xA9Tkey=token:Users/home~";
    Cleaner c;
    c.word("a", "<x>");
    c.folder("a/a", "<y>");
    for (int i = 0; i < 30000; ++i) {
        std::string text = i % 2 ? "[runtime] " : "{\"players\":[\"";
        for (unsigned n = random() % 60; n > 0; --n) text += random() % 8 ? letters[random() % letters.size()] : static_cast<char>(random());
        Console(text, c), Settings(text), CleanMatch(text, text, c), Computer(text), MatchLogName(text), Shorten(text, random() % 40, random() % 40);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        const std::string log = read(argv[1]);
        std::printf("%s\n%s\n", Computer(log).c_str(), Shorten(Console(log, {}), 6000, 6000).c_str());
        if (argc > 2) {
            const Match m = CleanMatch(read(std::string(argv[2]) + ".txt"), read(std::string(argv[2]) + ".jsonl"), {});
            std::printf("%s\n%s\n", m.text.c_str(), m.lines.c_str());
        }
        return 0;
    }
    words();
    patterns();
    console();
    settings();
    matches();
    rest();
    std::printf(failures ? "%d checks failed\n" : "all passed\n", failures);
    return failures != 0;
}
