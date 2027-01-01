// Uses the editor with a keyboard, without a window or graphics card. Mods are checked as in the game.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include "fs_mod_check.h"
#include "modeditor/editor.h"

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static std::string read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
static void write(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
    static int minutes = 0; // so that the change can't fall within the same tick of the disk's clock
    fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::minutes(++minutes));
}

struct Bench {
    fs::path folder;
    int saves = 0;
    std::vector<modeditor::Finding> found; // by the last check that ended
    double longest = 0;                    // milliseconds of a frame
    modeditor::Editor editor;
    bool open = true;

    explicit Bench(const fs::path& where) : folder(where), editor(host()) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {1200, 700};
        io.DeltaTime = 1.0f / 60;
        io.ConfigInputTrickleEventQueue = false;
        io.ConfigMacOSXBehaviors = false;
        io.Fonts->AddFontDefault();
        modeditor::Editor::loadFont(14, 1);
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsAlpha8(&pixels, &w, &h);
        // ImGui keeps the clipboard itself when there is no system behind it.
        frame(3);
    }
    ~Bench() { ImGui::DestroyContext(); }

    modeditor::Host host() {
        modeditor::Host h;
        h.folder = folder.string();
        h.events = {{"salary", "player, amount", "The salary."}, {"dice", "player, kind, number", "A roll."}};
        h.mods = [this] {
            std::vector<modeditor::ModEntry> all;
            for (const auto& file : fs::directory_iterator(folder))
                if (file.path().extension() == ".luau") all.push_back({file.path().filename().string(), file.path().string(), modeditor::ModEntry::State::Running, ""});
            return all;
        };
        h.check = [this](const std::string& name, const std::string& source) {
            return [this, check = std::make_shared<ModCheck::Check>(name, source)](std::vector<modeditor::Finding>& out) {
                const bool done = check->step(3);
                for (const auto& each : check->report().findings) out.push_back({each.line, each.error, each.words});
                if (done) found = out;
                return done;
            };
        };
        h.saved = [this] { ++saves; };
        h.openFolder = [] {};
        return h;
    }
    void frame(int n = 1) {
        for (; n > 0; --n) {
            const auto start = std::chrono::steady_clock::now();
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration);
            if (open) open = editor.draw();
            ImGui::End();
            ImGui::Render();
            longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
    }
    void wait(int milliseconds) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
        frame(3);
    }
    void key(ImGuiKey key, ImGuiKey mod = ImGuiKey_None) {
        ImGuiIO& io = ImGui::GetIO();
        if (mod != ImGuiKey_None) io.AddKeyEvent(mod, true);
        io.AddKeyEvent(key, true);
        frame(2);
        io.AddKeyEvent(key, false);
        if (mod != ImGuiKey_None) io.AddKeyEvent(mod, false);
        frame(2);
    }
    void type(const std::string& text) {
        ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
        frame(3);
    }
};

int main() {
    const fs::path folder = fs::temp_directory_path() / ("modeditor_" + std::to_string(std::random_device{}()));
    fs::create_directories(folder);
    {
        // A new mod, made, changed and saved with the keyboard.
        Bench b(folder);
        b.key(ImGuiKey_N, ImGuiMod_Ctrl);
        b.type("My mod");
        b.key(ImGuiKey_Enter);
        const fs::path file = folder / "My mod.luau";
        CHECK(fs::exists(file) && b.saves == 1 && !b.editor.unsaved());
        const std::string start = read(file);
        b.key(ImGuiKey_Home, ImGuiMod_Ctrl);
        b.type("local x = 1 ");
        CHECK(b.editor.unsaved() && read(file) == start);
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(!b.editor.unsaved() && b.saves == 2 && read(file) == "local x = 1 " + start);

        // Brackets and quotes come out as typed.
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        for (const char c : std::string("game.on(\"dice\")")) b.type(std::string(1, c));
        b.key(ImGuiKey_Escape); // the suggestions
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(read(file) == "game.on(\"dice\")\n");

        // Another program saves it: the editor follows.
        write(file, "local other = 2\r\nlocal more = 3\r\n");
        b.frame(3);
        CHECK(!b.editor.unsaved());
        b.key(ImGuiKey_Home, ImGuiMod_Ctrl);
        b.type("--");
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(read(file) == "--local other = 2\r\nlocal more = 3\r\n");

        // But not over what was typed here.
        b.type("mine");
        write(file, "theirs");
        b.frame(3);
        CHECK(b.editor.unsaved() && read(file) == "theirs");
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(!b.editor.unsaved() && read(file) == "--minelocal other = 2\r\nlocal more = 3\r\n");

        // A deleted file comes back when it is saved.
        fs::remove(file);
        b.frame(3);
        CHECK(b.editor.unsaved());
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(fs::exists(file) && !b.editor.unsaved());

        // The same name, in other letters, is taken; names that Windows can't have are refused.
        const int before = b.saves;
        for (const char* name : {"MY MOD", "a/b", "nul", "..", ""}) {
            b.key(ImGuiKey_N, ImGuiMod_Ctrl);
            b.type(name);
            b.key(ImGuiKey_Enter);
            CHECK(b.saves == before);
            b.key(ImGuiKey_Escape);
        }
        CHECK(std::distance(fs::directory_iterator(folder), fs::directory_iterator()) == 1);

        // Leaving with changes asks first.
        b.type("x");
        CHECK(b.editor.unsaved());
        b.editor.leave();
        b.frame(3);
        CHECK(b.open && b.editor.leaving());
        b.key(ImGuiKey_Escape);
        CHECK(b.open && !b.editor.leaving() && b.editor.unsaved());
        b.key(ImGuiKey_S, ImGuiMod_Ctrl);
        b.editor.leave();
        b.frame(1);
        CHECK(!b.open);
    }
    {
        // Files that the text box would damage stay closed.
        write(folder / "bad.luau", "local x = '\xff\xfe'");
        Bench b(folder);
        b.editor.open("bad.luau");
        b.frame(2);
        b.type("x");
        CHECK(!b.editor.unsaved());
        // Any text can be tried while it is being typed, also one that never ends.
        write(folder / "loop.luau", "while true do ");
        b.wait(250);
        b.editor.open("loop.luau");
        b.frame(3);
        b.key(ImGuiKey_End, ImGuiMod_Ctrl);
        b.type("end");
        b.wait(450);
        b.key(ImGuiKey_Period);
        for (int i = 0; i < 1000; ++i) b.editor.print("loop.luau", "line " + std::to_string(i));
        b.frame(3);
        CHECK(b.open && b.editor.unsaved());
    }
    {
        // Mistakes and hints come a moment after typing, and go once they are repaired.
        write(folder / "check.luau", "game.on('salary', function(player, amount)\n\treturn player.csh\nend)\n");
        Bench b(folder);
        b.editor.open("check.luau");
        b.wait(450);
        CHECK(b.found.size() == 1 && b.found[0].error && b.found[0].line == 2);
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        b.type("local n = 0 game.on('salary', function(player, amount) n += 1 return amount end)");
        b.wait(450);
        CHECK(b.found.size() == 1 && !b.found[0].error && b.found[0].line == 1);
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        b.type("game.on('salary', function(player, amount) return amount end)");
        b.wait(450);
        CHECK(b.found.empty());
        // Slow scripts are checked a little at a time, and typing goes on.
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        b.type("game.on('land', function(p, s, c) for i = 1, 60000 do end return c end)");
        std::this_thread::sleep_for(std::chrono::milliseconds(450));
        b.longest = 0;
        b.frame(5);
        b.type(" -- more");
        CHECK(b.open && b.longest < 40);
        // A mistake that is repaired goes soon, also when the rest of the check takes long.
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        b.type("game.on('land', function(p, s, c) for i = 1, 60000 do end retrn c end)");
        b.wait(450);
        CHECK(b.editor.findings().size() == 1 && b.editor.findings()[0].error);
        b.found = b.editor.findings();
        b.key(ImGuiKey_A, ImGuiMod_Ctrl);
        b.type("game.on('land', function(p, s, c) for i = 1, 60000 do end return c end)");
        b.wait(450);
        CHECK(b.editor.findings().size() == 1);
        b.wait(550);
        CHECK(b.editor.findings().empty() && b.found.size() == 1); // the check itself is still going on
        std::printf("longest frame with a slow script: %.1f ms\n", b.longest);
    }
    fs::remove_all(folder);
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures != 0;
}
