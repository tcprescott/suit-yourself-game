// FS_TEST_STATE=FILE: one line of JSON whenever something changes, with the screen, the match and the words on screen.
// The last line is what the game shows now. tools/state.py reads it.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_test_state.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace FsTestState {
namespace {
constexpr uint32_t kSceneManager = 0x80817DC4, kScene = 0x2A8;    // what Game::GameSceneBase::GetNowScene reads
constexpr uint32_t kProgress = 0x80817708, kMode = 0x38;          // Game::GameProgress
constexpr uint32_t kRefreshes = 0x8081899C;                       // of the screen since the start, 60 a second
constexpr uint32_t kTurn = 0x53FC, kTarget = 0x540C, kLastRoll = 0x5734;                          // in the board
constexpr uint32_t kLevel = 0x400, kTurns = 0x404, kCash = 0x408, kSquare = 0x40C, kNetWorth = 0x4B0;    // in a player
constexpr uint32_t kLayoutWidth = 0x18, kLayoutHeight = 0x1C;                                     // nw4r::lyt::Layout
// nw4r::lyt::Pane: its size, and its scale and place in the picture. kPaneOrigin is the part of it that is at that place.
constexpr uint32_t kPaneWidth = 0x4C, kPaneHeight = 0x50, kPaneScale = 0x84, kPaneScaleY = 0x98, kPaneX = 0x90, kPaneY = 0xA0;
constexpr uint32_t kPaneAlpha = 0xB9, kPaneOrigin = 0xBA;
constexpr uint32_t kText = 0xD8, kFontWidth = 0xE8, kTextLength = 0xFE, kTextAlign = 0x100;      // nw4r::lyt::TextBox
constexpr uint32_t kLeast = 6;    // refreshes between two lines, so that something that moves doesn't fill the file

struct Text {
    std::string words;
    std::string size;     // the menus draw what is selected at 1.1
    float x, y;           // about the middle of the words, 0 to 1 across the picture, from the top left
};
std::vector<Text> g_texts;    // drawn since the last frame
float g_width = 0, g_height = 0;

const char* Path() {
    static const char* const path = std::getenv("FS_TEST_STATE");
    return path;
}

void AddCharacter(std::string& out, uint32_t c) {
    if (c <= 0x20) {    // spaces, new lines and the marks around a colour
        if (!out.empty() && out.back() != ' ') out += ' ';
        return;
    }
    if (c == '"' || c == '\\') out += '\\';
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0xD800 || c > 0xDFFF) {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

std::string Format(const char* format, float value) {
    char out[32];
    std::snprintf(out, sizeof out, format, static_cast<double>(value));
    return out;
}

void NoteText(uint32_t box) {
    const uint32_t text = Memory::Read32(box + kText);
    const uint32_t length = Memory::Read16(box + kTextLength);
    if (text < 0x80000000u || length == 0 || g_width <= 0 || g_height <= 0 || Memory::Read8(box + kPaneAlpha) < 16) return;
    // The origin and the alignment count left, middle, right and then down a row, from 0 to 8. A letter is about half as
    // wide as the font.
    const int origin = Memory::Read8(box + kPaneOrigin), align = Memory::Read8(box + kTextAlign) % 3;
    const float room = Memory::ReadFloat32(box + kPaneWidth);
    const float wide = std::min(room, length * Memory::ReadFloat32(box + kFontWidth) / 2);
    const float right = (room * (align - origin % 3) + wide * (1 - align)) / 2 * Memory::ReadFloat32(box + kPaneScale);
    const float down = Memory::ReadFloat32(box + kPaneHeight) * (1 - origin / 3) / 2 * Memory::ReadFloat32(box + kPaneScaleY);
    const float x = 0.5f + (Memory::ReadFloat32(box + kPaneX) + right) / g_width;
    const float y = 0.5f - (Memory::ReadFloat32(box + kPaneY) - down) / g_height;
    if (!(x > 0 && x < 1 && y > 0 && y < 1)) return;
    std::string words;
    uint32_t before = 0;
    for (uint32_t i = 0; i < length; ++i) {
        const uint32_t c = Memory::Read16(text + i * 2);
        if (c == 0) break;
        // A picture, such as the coin after an amount, is a letter after the colour white.
        if (c != 0xFFFF && before != 0xFFFF) AddCharacter(words, c);
        before = c;
    }
    if (!words.empty() && words.back() == ' ') words.pop_back();
    if (words.empty()) return;
    // Outlines and shadows are the same words drawn again.
    if (!g_texts.empty() && g_texts.back().words == words) return;
    g_texts.push_back({std::move(words), Format("%.1f", Memory::ReadFloat32(box + kPaneScale)), x, y});
}

uint32_t Object(uint32_t pointer) {
    const uint32_t object = Memory::Read32(pointer);
    return object >= 0x80000000u ? object : 0;
}

std::string Number(uint32_t address) { return std::to_string(static_cast<int32_t>(Memory::Read32(address))); }

std::string Match(uint32_t progress) {
    using namespace FsGuest;
    std::string out = ",\"mode\":" + Number(progress + kMode) + ",\"turn\":" + Number(FsGuest::kBoard + kTurn) +
                      ",\"player\":" + std::to_string(static_cast<int32_t>(Memory::Read32(FsGuest::kCurrentPlayer)) + 1) +
                      ",\"roll\":" + Number(FsGuest::kBoard + kLastRoll) + ",\"target\":" + Number(FsGuest::kBoard + kTarget) + ",\"players\":[";
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t player = FsGuest::kPlayers + i * FsGuest::kPlayerSize;
        out += std::string(i ? "," : "") + "{\"cash\":" + Number(player + kCash) + ",\"worth\":" + Number(player + kNetWorth) +
               ",\"level\":" + std::to_string(static_cast<int32_t>(Memory::Read32(player + kLevel)) + 1) + ",\"square\":" + Number(player + kSquare) + ",\"turns\":" + Number(player + kTurns) + "}";
    }
    return out + "]";
}
} // namespace

void Note(const std::string& words, float x, float y) {
    if (Path() == nullptr || words.empty()) return;
    std::string out;
    for (const char c : words) {
        if (static_cast<unsigned char>(c) < 0x80) AddCharacter(out, static_cast<unsigned char>(c));
        else out += c;
    }
    g_texts.push_back({std::move(out), "1.0", x, y});
}

void EveryFrame() {
    if (Path() == nullptr) return;
    static std::ofstream out(Path(), std::ios::binary | std::ios::trunc);
    static std::string last;
    static uint32_t written = 0;
    const std::vector<Text> texts = std::exchange(g_texts, {});
    const uint32_t now = Memory::Read32(kRefreshes);
    if (!last.empty() && now - written < kLeast) return;

    const uint32_t scenes = Object(kSceneManager), progress = Object(kProgress);
    std::string state = ",\"screen\":" + (scenes ? Number(scenes + kScene) : "-1");
    if (progress != 0 && static_cast<int32_t>(Memory::Read32(FsGuest::kPlaceNum)) > 0) state += Match(progress);
    // The places are written as tools/input.py takes them: across the window, which also has the menu bar and black bars.
    float left = 0, top = 0, width = 1, height = 1;
    if (!aurora::window::get_picture_area(left, top, width, height)) left = top = 0, width = height = 1;
    std::string places;
    state += ",\"texts\":[";
    for (const Text& text : texts) {
        state += std::string(places.empty() ? "" : ",") + "[\"" + text.words + "\"," + text.size + "]";
        places += (places.empty() ? "[" : ",[") + Format("%.2f", left + text.x * width) + "," + Format("%.2f", top + text.y * height) + "]";
    }
    state += "]";
    // Something that moves is written again once it stands still.
    static std::string lastPlaces, before;
    const bool still = places == std::exchange(before, places);
    if (state == last && (places == lastPlaces || !still)) return;
    last = state;
    lastPlaces = places;
    written = now;
    out << "{\"time\":" << now << state << ",\"places\":[" << places << "]}\n" << std::flush;
}
} // namespace FsTestState

// nw4r::lyt::Layout::Draw(const DrawInfo&)
extern "C" void FS_LayoutDraw(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8036CA10u);
    if (FsTestState::Path() != nullptr) {
        FsTestState::g_width = Memory::ReadFloat32(ctx->gpr[3] + FsTestState::kLayoutWidth);
        FsTestState::g_height = Memory::ReadFloat32(ctx->gpr[3] + FsTestState::kLayoutHeight);
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF036CA10, FS_LayoutDraw, "FS_LayoutDraw");

// nw4r::lyt::TextBox::DrawSelf(const DrawInfo&), only for what is visible.
extern "C" void FS_TextBoxDraw(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8036D960u);
    if (FsTestState::Path() != nullptr) FsTestState::NoteText(ctx->gpr[3]);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF036D960, FS_TextBoxDraw, "FS_TextBoxDraw");
