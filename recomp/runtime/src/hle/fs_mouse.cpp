// The mouse in Fortune Street's own screens.
//
// The game never uses the Wii Remote's pointer, so it has nothing that asks what is being pointed at. These
// hooks run where a screen reads its buttons. They find what is under the mouse from the game's own layouts
// and board, and select it with the functions the buttons use. That keeps sounds, checks and the online
// messages the same. The click itself is a normal press of A, made by fs_input.cpp.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

#include "abi_bridge.h"
#include "fs_board_browser.h"
#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_mouse.h"
#include "fs_page_arrows.h"
#include "fs_party.h"
#include "fs_results_page.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace FsMouse {
namespace {
using FsInput::Over;

constexpr uint32_t kUp = 0x0008, kDown = 0x0004, kLeft = 0x0001, kRight = 0x0002,
                   kOne = FsInput::kOne, kTwo = FsInput::kTwo;    // WPAD buttons

CpuContext* g_cpu = nullptr;    // while a hook runs

// Calls a game function with whole-number arguments. The hooked functions are ordinary calls, so the caller
// expects the volatile registers to change; the stack and link registers are kept.
template <uint32_t Address>
uint32_t Call(std::initializer_list<uint32_t> arguments) {
    static const auto function = ::GuestFunctions::NextTranslation(Address);
    const uint32_t lr = g_cpu->lr;
    const uint32_t sp = g_cpu->gpr[1];
    size_t i = 3;
    for (uint32_t argument : arguments) g_cpu->gpr[i++] = argument;
    (*function)(g_cpu);
    g_cpu->gpr[1] = sp;
    g_cpu->lr = lr;
    return g_cpu->gpr[3];
}

// Room on the game's stack for the length of a hook.
class Scratch {
public:
    Scratch() { g_cpu->gpr[1] -= kSize; }
    ~Scratch() { g_cpu->gpr[1] += kSize; }
    uint32_t Address() const { return g_cpu->gpr[1] + 0x10; }
private:
    static constexpr uint32_t kSize = 0x40;
};

int32_t ReadInt(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }

// ---- layouts ----

struct Box {
    float left, top, right, bottom;    // in layout units, y up
    bool Contains(float x, float y) const { return x >= left && x < right && y <= top && y > bottom; }
};

uint32_t RootPane(uint32_t layout) { return Memory::Read32(layout + 0x50); }

// Where a pane was last drawn, from its own size and its global matrix.
Box PaneBox(uint32_t pane) {
    const float width = Memory::ReadFloat32(pane + 0x4C);
    const float height = Memory::ReadFloat32(pane + 0x50);
    const int anchor = Memory::Read8(pane + 0xBA);
    const float x0 = -width * static_cast<float>(anchor % 3) / 2.0f;
    const float y0 = height * static_cast<float>(anchor / 3) / 2.0f;
    const auto place = [pane](float x, float y, uint32_t row) {
        return Memory::ReadFloat32(pane + row) * x + Memory::ReadFloat32(pane + row + 4) * y +
               Memory::ReadFloat32(pane + row + 12);
    };
    const float xa = place(x0, y0, 0x84), xb = place(x0 + width, y0 - height, 0x84);
    const float ya = place(x0, y0, 0x94), yb = place(x0 + width, y0 - height, 0x94);
    return {std::min(xa, xb), std::max(ya, yb), std::max(xa, xb), std::min(ya, yb)};
}

// The mouse in the units of a layout, which fills the picture and has its middle at 0, 0.
struct Point { float x, y; };
Point InLayout(const FsInput::Pointer& pointer, uint32_t layout) {
    return {pointer.x * Memory::ReadFloat32(layout + 0x28 + 0x18) / 2.0f,
            -pointer.y * Memory::ReadFloat32(layout + 0x28 + 0x1C) / 2.0f};
}

bool Hits(const FsInput::Pointer& pointer, uint32_t layout, uint32_t pane) {
    const Point point = InLayout(pointer, layout);
    return PaneBox(pane).Contains(point.x, point.y);
}

constexpr uint32_t kPaneName = 0xBC;    // up to 16 characters
constexpr uint32_t kPicture = 0x804A20D0, kWindow = 0x804A220C;    // vtables of nw4r::lyt::Picture, Window

// Goes through the visible panes inside a pane until one returns true.
template <class Action>
bool ForChildren(uint32_t pane, int depth, Action action) {
    if (depth == 12) return false;
    const uint32_t end = pane + 0x14;
    for (uint32_t node = Memory::Read32(end); node != end && node != 0; node = Memory::Read32(node)) {
        const uint32_t child = node - 4;
        if ((Memory::Read8(child + 0xBB) & 1) != 0 && action(child)) return true;
    }
    return false;
}

// Whether the mouse is over anything drawn in a pane or inside it. Text and empty panes don't count, and
// neither does something as big as the screen, such as a dark backdrop.
bool HitsDrawing(Point point, uint32_t pane, int depth = 0) {
    const uint32_t kind = Memory::Read32(pane);
    if (kind == kPicture || kind == kWindow) {
        const Box box = PaneBox(pane);
        if (box.right - box.left < 600.0f && box.Contains(point.x, point.y)) return true;
    }
    return ForChildren(pane, depth, [&](uint32_t child) { return HitsDrawing(point, child, depth + 1); });
}

// Makes a box big enough for everything drawn in a pane.
void GrowToDrawing(Box& box, uint32_t pane, int depth = 0) {
    if (Memory::Read32(pane) == kPicture || Memory::Read32(pane) == kWindow) {
        const Box own = PaneBox(pane);
        box = {std::min(box.left, own.left), std::max(box.top, own.top), std::max(box.right, own.right), std::min(box.bottom, own.bottom)};
    }
    ForChildren(pane, depth, [&](uint32_t child) {
        GrowToDrawing(box, child, depth + 1);
        return false;
    });
}

// The visible pane with this name inside a pane, or 0.
uint32_t FindPane(uint32_t pane, std::string_view name, bool hidden = false, int depth = 0) {
    if (depth == 12) return 0;
    const uint32_t end = pane + 0x14;
    for (uint32_t node = Memory::Read32(end); node != end && node != 0; node = Memory::Read32(node)) {
        const uint32_t child = node - 4;
        if (!hidden && (Memory::Read8(child + 0xBB) & 1) == 0) continue;
        bool same = true;
        for (size_t i = 0; i <= name.size() && same; ++i)
            same = i == 16 || Memory::Read8(child + kPaneName + i) == (i < name.size() ? static_cast<uint8_t>(name[i]) : 0);
        if (same) return child;
        if (const uint32_t found = FindPane(child, name, hidden, depth + 1); found != 0) return found;
    }
    return 0;
}

// A button or menu line made as its own layout (Game::BaseChildUI) and showing.
bool HitsChild(const FsInput::Pointer& pointer, uint32_t child) {
    if (child == 0 || Memory::Read8(child + 0x138) == 0) return false;
    const uint32_t layout = Memory::Read32(child + 0x28);
    return layout != 0 && HitsDrawing(InLayout(pointer, layout), RootPane(layout));
}

// ---- the board ----

constexpr float kHalfTile = 5.0f;    // squares next to each other are 10 apart

uint32_t Progress() { return Memory::Read32(Call<0x800CC634>({}) + 0x4A0); }    // GameManager::Get()

// The square under the mouse, out of those that `wanted` accepts.
template <class Wanted>
uint32_t TileUnder(const FsInput::Pointer& pointer, uint32_t map, Wanted wanted) {
    const Scratch scratch;
    const auto project = [&](uint32_t position) {
        Call<0x80040E68>({scratch.Address(), position});    // Scene::Camera::World2Screen
        return Point{Memory::ReadFloat32(scratch.Address()), Memory::ReadFloat32(scratch.Address() + 4)};
    };
    uint32_t best = 0;
    float bestDistance = 1.0f;
    const uint32_t count = Memory::Read32(map + 0x30);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t tile = Memory::Read32(Memory::Read32(map + 0x2C) + i * 4);
        if (tile == 0) continue;
        const uint32_t position = tile + 0x84;
        const Point middle = project(position);
        if (std::abs(middle.x) > 1.2f || std::abs(middle.y) > 1.2f) continue;
        // How far half a square is on the screen, to the side and away from the camera.
        const uint32_t edge = scratch.Address() + 0x10;
        const auto corner = [&](float dx, float dz) {
            Memory::WriteFloat32(edge, Memory::ReadFloat32(position) + dx);
            Memory::WriteFloat32(edge + 4, Memory::ReadFloat32(position + 4));
            Memory::WriteFloat32(edge + 8, Memory::ReadFloat32(position + 8) + dz);
            const Point p = project(edge);
            return Point{p.x - middle.x, p.y - middle.y};
        };
        const Point a = corner(kHalfTile, 0.0f), b = corner(0.0f, kHalfTile);
        const float determinant = a.x * b.y - a.y * b.x;
        if (std::abs(determinant) < 1e-9f) continue;
        const float x = pointer.x - middle.x, y = -pointer.y - middle.y;
        const float u = (x * b.y - y * b.x) / determinant, v = (a.x * y - a.y * x) / determinant;
        const float distance = std::max(std::abs(u), std::abs(v));
        if (distance < bestDistance && wanted(tile)) {
            best = tile;
            bestDistance = distance;
        }
    }
    return best;
}

// Where a square is on the screen.
Point OnScreen(uint32_t tile) {
    const Scratch scratch;
    Call<0x80040E68>({scratch.Address(), tile + 0x84});    // Scene::Camera::World2Screen
    return {Memory::ReadFloat32(scratch.Address()), Memory::ReadFloat32(scratch.Address() + 4)};
}

int32_t TileNumber(uint32_t tile) { return ReadInt(tile + 0x70); }

// ---- screens in a match: Game::GameInputUI ----

constexpr uint32_t kHumanPlayer = 0x80453C18;    // vtable of Game::GameInputHuman

void Select(uint32_t ui, int32_t a, int32_t b) {
    Call<0x80096E88>({ui, static_cast<uint32_t>(a), static_cast<uint32_t>(b)});
}

// Game::MenuWindowUI: a list of up to ten lines.
int32_t LinePointedAt(uint32_t menu, const FsInput::Pointer& pointer) {
    const int32_t count = std::min(ReadInt(menu + 0x178), 10);
    const int32_t selected = ReadInt(menu + 0x168);
    if (count <= 0) return -1;
    FsInput::WheelPresses(kUp, kDown);
    if (!pointer.active) return -1;
    FsInput::SetOver(Over::Nothing);
    for (int32_t i = 0; i < count; ++i) {
        if (Memory::Read8(menu + 0x118 + i) == 0 || !HitsChild(pointer, Memory::Read32(menu + 0xF0 + i * 4))) continue;
        FsInput::SetOver(i == selected ? Over::Selected : Over::Selecting);
        return i == selected ? -1 : i;
    }
    return -1;
}
bool MenuWindow(uint32_t ui, const FsInput::Pointer& pointer) {
    const int32_t line = LinePointedAt(Memory::Read32(ui + 0x40), pointer);
    if (line >= 0) Select(ui, line, 0);
    return line >= 0;
}

// Game::UIGameNumber: an amount, digit by digit. It is changed by moving the cursor by a, then turning the
// digit there by b. The last digit is digit 0.
struct {
    uint32_t screen = 0;     // the UIGameNumber being run
    bool typing = false;
    std::array<int, 8> wanted{};
    int next = -1;           // the digits from here down still have to be set
    int idle = 0;
    int shown = -1;          // the amount after typing, as the game corrected it
    uint32_t frame = 0;
} g_number;

struct NumberChange { int a = 0, b = 0; };

NumberChange Number(const FsInput::Pointer& pointer) {
    const uint32_t screen = g_number.screen;
    const int count = std::clamp(ReadInt(screen + 0x5C), 0, 6);
    const int first = std::clamp(ReadInt(screen + 0x4C), 0, count);    // the digits before it can't be changed
    const int cursor = ReadInt(screen + 0x58);
    const auto digit = [screen](int i) { return static_cast<int8_t>(Memory::Read8(screen + 0x68 + i)); };
    FsInput::WheelPresses(kUp, kDown);

    // Typing works as on a calculator: the first number key starts a new amount, the rest join on the right.
    // The game may correct the amount a frame later. If it was too high, or it is changed in another way, the
    // next number key starts again. If it was too low, there are probably more digits to come.
    if (g_number.typing && g_number.next < 0) {
        ++g_number.idle;
        int shown = 0, wanted = 0;
        for (int i = count - 1; i >= first; --i) {
            shown = shown * 10 + digit(i);
            wanted = wanted * 10 + g_number.wanted[i];
        }
        if (g_number.idle == 3) g_number.shown = shown;
        if (g_number.idle > 90 || (g_number.idle >= 3 && (shown < wanted || shown != g_number.shown)))
            g_number.typing = false;
    }
    if (const int typed = g_number.next < 0 ? FsInput::TakeDigit() : -1; typed >= 0) {
        if (!g_number.typing) g_number.wanted.fill(0);
        for (int i = count - 1; i > 0; --i) g_number.wanted[i] = g_number.wanted[i - 1];
        g_number.wanted[0] = typed;
        g_number.typing = true;
        g_number.next = count - 1;
        g_number.idle = 0;
    }
    // One digit a frame, each tried once, because the game lowers an amount that is too high.
    while (g_number.next >= 0) {
        const int i = std::min(g_number.next--, count - 1);
        if (i < first || digit(i) == g_number.wanted[i]) continue;
        return {i - cursor, g_number.wanted[i] - digit(i)};
    }

    if (!pointer.active) return {};
    const uint32_t layout = Memory::Read32(screen + 0x34);
    for (int i = 0; i < count; ++i) {
        const uint32_t name = Memory::Read32(0x80475808 + i * 4);    // p_number01 to p_number06
        const uint32_t pane = Call<0x8006EB44>({layout, name});      // Scene::Layout::Obj::get_pane
        if (pane == 0) continue;
        // Reaches up and down to the arrows drawn there. A click on one of the halves turns the digit.
        Box box = PaneBox(pane);
        const Point point = InLayout(pointer, layout);
        const float height = box.top - box.bottom, middle = (box.top + box.bottom) / 2;
        box.top += height / 2;
        box.bottom -= height / 2;
        if (!box.Contains(point.x, point.y)) continue;
        if (i < first) {
            FsInput::SetOver(Over::Nothing);
            return {};
        }
        FsInput::SetOver(i == cursor ? Over::Selected : Over::Selecting);
        if (i != cursor) return {i - cursor, 0};
        if (!FsInput::TakeClick()) return {};
        return {0, point.y >= middle ? 1 : -1};
    }
    return {};
}

// Game::GPProcWalk: click a square next to the player to step onto it, or back to the last one.
bool Walk(uint32_t ui, const FsInput::Pointer& pointer) {
    if (!pointer.active) return false;
    FsInput::SetOver(Over::Nothing);
    const uint32_t progress = Progress();
    const uint32_t map = Memory::Read32(progress + 0x284);
    const uint32_t player = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
    const uint32_t here = Memory::Read32(player + 0x188);
    uint32_t last = Memory::Read32(player + 0x19C);
    if (last == 0) last = here;
    const uint32_t flag = Memory::Read32(progress + 0x41C) == 0 ? 1 : 0;
    std::array<uint32_t, 8> next{};
    for (uint32_t direction = 0; direction < next.size(); ++direction)
        next[direction] = Call<0x8007C328>({map, Memory::Read32(here + 0x70), Memory::Read32(last + 0x70), direction, flag});
    const uint32_t tile = TileUnder(pointer, map, [&](uint32_t t) { return std::ranges::find(next, t) != next.end(); });
    if (tile == 0) return false;
    if (!FsInput::TakeClick()) return false;
    if (tile == last) Call<0x80096F90>({ui, 0});                                    // SetProcCancelKey
    else Call<0x80096F10>({ui, static_cast<uint32_t>(TileNumber(tile))});           // SetProcOK
    return true;
}

// Game::GPProcViewMap: the cursor on the board follows the mouse. The camera then slides to the new square, so
// another one comes under the mouse. The square stays selected until the mouse itself has moved away from
// where it chose it, so a click takes the square that was pointed at. A hand is seldom quite still, so while the
// board slides only a big movement counts, one that would reach another square.
struct {
    uint32_t tile = 0;     // chosen by the mouse; 0 if there was none under it
    float x = 0, y = 0;    // where the mouse was then
    uint32_t frame = 0;    // when the screen last ran
    Point board{};         // where the first square of the board was on the screen then
    bool slid = false;     // the board was sliding in that frame
} g_map;

bool ViewMap(uint32_t ui, const FsInput::Pointer& pointer) {
    FsInput::WheelPresses(kTwo, kOne);
    const uint32_t progress = Progress(), map = Memory::Read32(progress + 0x284);
    const uint32_t cursor = Memory::Read32(progress + 0x2FC);
    const Point board = OnScreen(Memory::Read32(Memory::Read32(map + 0x2C)));
    if (FsInput::Frame() - g_map.frame > 30) g_map = {.board = board};    // opened anew
    const bool slides = std::abs(board.x - g_map.board.x) + std::abs(board.y - g_map.board.y) > 0.0005f;
    const bool slid = std::exchange(g_map.slid, slides);
    g_map.board = board;
    g_map.frame = FsInput::Frame();

    const bool chosen = g_map.tile != 0 && g_map.tile == Memory::Read32(cursor + 0x30);
    const float limit = slides || slid ? 0.1f : 0.02f;    // of half the picture
    const bool kept = std::abs(pointer.x - g_map.x) < limit && std::abs(pointer.y - g_map.y) < limit;
    if (chosen && kept && slid && !slides) {    // it has come to rest: from here on small movements count again
        g_map.x = pointer.x;
        g_map.y = pointer.y;
    }
    if (!pointer.active) return false;
    FsInput::SetOver(chosen && kept ? Over::Selected : Over::Nothing);
    if (kept && (chosen || (slides && g_map.tile == 0))) return false;
    // Any square can be looked at, also when the player is choosing one of only some of them. The place types
    // left out are the ones checkPlaceFlag always refuses: paths, which are not squares.
    const uint32_t tile = TileUnder(pointer, map, [&](uint32_t t) {
        const uint8_t type = Memory::Read8(Memory::Read32(t + 0x74) + 0x4D);
        return type < 0x1C || type > 0x22;
    });
    g_map.tile = tile;
    g_map.x = pointer.x;
    g_map.y = pointer.y;
    if (tile == 0) return false;
    if (tile == Memory::Read32(cursor + 0x30)) {
        FsInput::SetOver(Over::Selected);
        return false;
    }
    FsInput::SetOver(Over::Selecting);
    Call<0x80097014>({ui, 0x0D, static_cast<uint32_t>(TileNumber(tile)), 1});       // SetProcAct: go to this square
    Call<0x80099CE8>({cursor, tile, 1});                                            // TileCursorUI::SetTile
    return true;
}

// Goes through count items for the one under the mouse and tells fs_input.cpp about it. Returns it if it still
// has to be selected, or -1.
template <class Hit>
int Hovered(const FsInput::Pointer& pointer, int count, int selected, Hit hit) {
    if (!pointer.active) return -1;
    FsInput::SetOver(Over::Nothing);
    for (int i = 0; i < count; ++i) {
        if (!hit(i)) continue;
        FsInput::SetOver(i == selected ? Over::Selected : Over::Selecting);
        return i == selected ? -1 : i;
    }
    return -1;
}

// Whether the mouse is over something drawn in a named pane of a layout, if that is showing.
bool HitsNamed(const FsInput::Pointer& pointer, uint32_t layout, uint32_t name) {
    const uint32_t pane = Call<0x8006EB44>({layout, name});    // get_pane
    return pane != 0 && (Memory::Read8(pane + 0xBB) & 1) != 0 && HitsDrawing(InLayout(pointer, layout), pane);
}

// Game::ChanceCardSelector: the grid of venture cards.
bool VentureCards(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t grid = Memory::Read32(ui + 0x40);
    const int selected = ReadInt(grid + 0x160);
    if (selected < 0) return false;
    const Scratch scratch;
    const int hovered = Hovered(pointer, std::min(ReadInt(grid + 0x148) * ReadInt(grid + 0x14C), 64), selected, [&](int i) {
        const uint32_t card = Memory::Read32(grid + 0x2C + i * 4);
        if (card == 0) return false;
        Call<0x800D4810>({scratch.Address(), card});    // GetChipAABB: 640 by 480, the middle at 0, 0, y up
        const auto corner = [&](uint32_t offset) { return Memory::ReadFloat32(scratch.Address() + offset); };
        const Box box{corner(0), corner(16), corner(12), corner(4)};
        return box.Contains(pointer.x * 320.0f, -pointer.y * 240.0f);
    });
    if (hovered < 0) return false;
    Select(ui, hovered, 0);
    return true;
}

// Game::AreaUI: the districts, to buy or sell stock.
bool Districts(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t areas = Memory::Read32(ui + 0x40);
    FsInput::WheelPresses(kUp, kDown);
    const int count = ReadInt(areas + 0xAF4), rows = ReadInt(areas + 0xAE8), top = ReadInt(areas + 0xAEC);
    const int hovered = Hovered(pointer, std::clamp(std::min(count, rows), 0, 8), ReadInt(areas + 0xAF0) - top,
        [&](int i) {
            // The button with the name is a child, but the line goes on to the right of it, to 3.6 times its width.
            const uint32_t child = Memory::Read32(areas + 0x38 + i * 4);
            if (HitsChild(pointer, child)) return true;
            if (child == 0) return false;
            const uint32_t layout = Memory::Read32(child + 0x28);
            Box line{1e6f, -1e6f, -1e6f, 1e6f};
            GrowToDrawing(line, RootPane(layout));
            line.right = line.left + (line.right - line.left) * 3.6f;
            const Point point = InLayout(pointer, layout);
            return line.Contains(point.x, point.y);
        });
    if (hovered < 0) return false;
    Select(ui, top + hovered, 0);
    return true;
}

// Game::VacantListUI: what to build on a vacant plot. It is changed one line at a time.
bool VacantList(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t list = Memory::Read32(ui + 0x40);
    FsInput::WheelPresses(kUp, kDown);
    const int selected = ReadInt(list + 0x58);
    const uint32_t layout = Memory::Read32(list + 0x4C);
    const Point point = InLayout(pointer, layout);
    const int hovered = Hovered(pointer, 7, selected, [&](int i) {
        if (ReadInt(list + 0x70 + i * 4) != 1) return false;    // can't be built here
        // The line runs from its name, t_shop01 to 07, to the last of its three boxes.
        const uint32_t names = 0x80423EB4 + i * 0x24;
        const uint32_t name = Call<0x8006EB44>({layout, Memory::Read32(names)});    // get_pane
        const uint32_t last = Call<0x8006EB44>({layout, Memory::Read32(names + 0x20)});
        if (name == 0 || last == 0) return false;
        Box line = PaneBox(name);
        line.right = PaneBox(last).right;
        return line.Contains(point.x, point.y);
    });
    if (hovered < 0) return false;
    Select(ui, hovered > selected ? 1 : -1, 0);
    return true;
}

// Game::MemberListUI and MemberPositionUI: choose one of the other players.
bool Members(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t list = Memory::Read32(ui + 0x40);
    const int hovered = Hovered(pointer, 3, ReadInt(list + 0x48), [&](int i) {
        return ReadInt(list + 0x3C + i * 4) >= 0 &&
               HitsNamed(pointer, Memory::Read32(list + 0x34), Memory::Read32(0x804241D8 + i * 0x30));
    });
    if (hovered >= 0) Select(ui, hovered, 0);
    return hovered >= 0;
}

bool MemberPositions(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t list = Memory::Read32(ui + 0x40);
    const int hovered = Hovered(pointer, std::clamp(ReadInt(list + 0x5C), 0, 3), ReadInt(list + 0x58), [&](int i) {
        return HitsNamed(pointer, Memory::Read32(list + 0x30), Memory::Read32(0x804791C0 + i * 0x14 + 0x10));
    });
    if (hovered >= 0) Select(ui, hovered, 0);
    return hovered >= 0;
}

// The minigames take their own two commands instead of SetProcSelect: 0x11 goes some steps to the side.
void Steps(uint32_t ui, int steps) { Call<0x80097014>({ui, 0x11, static_cast<uint32_t>(steps), 0}); }

// Whether the mouse is between two places of the 3D scene, which are opposite corners of something upright.
bool HitsBetween(const FsInput::Pointer& pointer, std::array<float, 3> from, std::array<float, 3> to) {
    const Scratch scratch;
    const auto project = [&](const std::array<float, 3>& place) {
        const uint32_t position = scratch.Address() + 0x10;
        for (uint32_t i = 0; i < 3; ++i) Memory::WriteFloat32(position + i * 4, place[i]);
        Call<0x80040E68>({scratch.Address(), position});    // Scene::Camera::World2Screen
        return Point{Memory::ReadFloat32(scratch.Address()), Memory::ReadFloat32(scratch.Address() + 4)};
    };
    const Point a = project(from), b = project(to);
    return Box{std::min(a.x, b.x), std::max(a.y, b.y), std::max(a.x, b.x), std::min(a.y, b.y)}.Contains(pointer.x, -pointer.y);
}

// CShuffleBlockScene, "Memory Block": the blocks to hit.
bool Blocks(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t scene = Memory::Read32(ui + 0x40), blocks = Memory::Read32(scene + 0x2C);
    const int count = std::clamp(ReadInt(blocks), 0, 6), selected = ReadInt(blocks + 0x34);
    const auto left = [&](int i) { return Memory::Read8(blocks + 0xC + i * 2) != 0xFF; };
    const int hovered = Hovered(pointer, count, selected, [&](int i) {
        if (!left(i)) return false;
        const float half = Memory::Read8(blocks + 0xD + i * 2) == 1 ? 5.669f : 3.1495f;
        const float x = Memory::ReadFloat32(scene + 0x5C + i * 4);
        return HitsBetween(pointer, {x - half, 22.0f, 0.0f}, {x + half, 22.0f + half * 2, 0.0f});
    });
    if (hovered < 0) return false;
    // It passes over the blocks that are gone.
    int steps = 0;
    for (int i = std::min(selected, hovered); i < std::max(selected, hovered); ++i) steps += left(i) ? 1 : 0;
    Steps(ui, hovered > selected ? steps : -steps);
    return true;
}

// Game::Race::System, "Slurpodrome": choose a slime. The stall it waits in and the odds below count too.
bool Slimes(uint32_t ui, const FsInput::Pointer& pointer) {
    const uint32_t race = Memory::Read32(ui + 0x40);
    const int selected = ReadInt(race + 0x5A8);
    const int hovered = Hovered(pointer, 5, selected, [&](int i) {
        const uint32_t slime = Memory::Read32(race + 0x2F4 + i * 4);
        if (slime == 0 || ReadInt(race + 0x58C + i * 4) >= 0) return false;    // someone has it
        const float x = Memory::ReadFloat32(slime + 0x60), y = Memory::ReadFloat32(slime + 0x64),
                    z = Memory::ReadFloat32(slime + 0x68);
        return HitsBetween(pointer, {x, y - 1.0f, z - 1.0f}, {x, y + 4.8f, z + 1.0f});    // they are 2 apart
    });
    if (hovered < 0) return false;
    Steps(ui, hovered > selected ? 1 : -1);    // it only takes one at a time
    return true;
}

// ---- screens outside a match: Game::OpenCloseBase and others ----

// Where a hovered item has to be selected with a function that makes no sound, this is the sound of moving.
void MoveSound(uint32_t screen) {
    g_cpu->fpr[1].d = -1.0;    // the default volume
    Call<0x8003CAD0>({screen, 0});    // SeManager::PlaySE
}

// Two buttons side by side or one above the other, where `other` and the opposite direction go to the other one.
void TwoButtons(const FsInput::Pointer& pointer, uint32_t buttons, uint32_t selected, uint32_t other = kRight) {
    const int hovered = Hovered(pointer, 2, ReadInt(selected),
        [&](int i) { return HitsChild(pointer, Memory::Read32(buttons + i * 4)); });
    if (hovered >= 0) FsInput::Tap(other, 1 - hovered);
}

// An arrow for more items (Game::BaseWindowUI, one pane of a layout). A click on it presses a button; true then.
bool ScrollArrow(const FsInput::Pointer& pointer, uint32_t window, uint32_t button, int selected) {
    if (!pointer.active || window == 0) return false;
    const uint32_t layout = Memory::Read32(window + 0x28);
    const uint32_t pane = Call<0x8006EB44>({layout, Memory::Read32(window + 0x2C)});    // get_pane
    if (pane == 0 || (Memory::Read8(pane + 0xBB) & 1) == 0 || !Hits(pointer, layout, pane)) return false;
    if (!FsInput::TakeClick()) return false;
    FsInput::Tap(button, selected);
    return true;
}

// The prompt on the title bar, such as "Edit data", belongs to what is selected. The way to it can lead over other
// items, so while it shows they are only selected once the mouse stops on one.
bool KeepsPrompt(const FsInput::Pointer& pointer) {
    const uint32_t bar = Memory::Read32(Memory::Read32(0x80817DC4) + 0x2D0);
    return !pointer.rested && bar != 0 && Memory::Read32(bar + 0x140) != 0xB;
}

void DataSelect(uint32_t screen, const FsInput::Pointer& pointer) {
    // "Edit data" opens two buttons, one above the other: change the Mii, or delete the data.
    if (Memory::Read32(screen + 0x30) == 0x3E4) {
        if (Memory::Read32(screen + 0xB0) != 0x2F5) return;    // where UpdateEdit waits for buttons
        FsInput::WheelPresses(kUp, kDown);
        return TwoButtons(pointer, screen + 0xC8, screen + 0xD8, kDown);
    }
    if (Memory::Read32(screen + 0x30) != 0x40D) return;    // where it waits for buttons
    FsInput::WheelPresses(kUp, kDown);
    const int top = ReadInt(screen + 0x9C);
    const int hovered = Hovered(pointer, 3, ReadInt(screen + 0xA0) - top,
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0x50 + i * 4)); });
    if (hovered >= 0 && !KeepsPrompt(pointer)) {
        Call<0x80169468>({screen, static_cast<uint32_t>(top + hovered)});    // Select
        MoveSound(screen);
    }
    ScrollArrow(pointer, Memory::Read32(screen + 0x68), kUp, ReadInt(screen + 0xA0));
    ScrollArrow(pointer, Memory::Read32(screen + 0x6C), kDown, ReadInt(screen + 0xA0));
}

// The main menu: two rows of two buttons and a row of five round ones, and one of ours.
void TopMenu(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0x1F8) return;
    FsInput::WheelPresses(kUp, kDown);
    const int column = ReadInt(screen + 0x7C), row = ReadInt(screen + 0x80);
    const int hovered = Hovered(pointer, 9, row < 2 ? column * 2 + row : 4 + column,
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0x50 + i * 4)); });
    if (hovered < 0) {
        if (!pointer.active || !HitsChild(pointer, FsGameMenu::RoundButtonWithoutPlace(screen))) return;
        FsInput::SetOver(Over::Selecting);
        FsGameMenu::SelectRoundButtonWithoutPlace(g_cpu, screen);
        MoveSound(screen);
        return;
    }
    const uint32_t i = static_cast<uint32_t>(hovered);
    Call<0x8018167C>({screen, i < 4 ? i / 2 : i - 4, i < 4 ? i % 2 : 2, 0});    // Select
    MoveSound(screen);
}

// Most other menus made of buttons.
void SelectMenu(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x5B4) != 0) return;
    FsInput::WheelPresses(kUp, kDown);
    const int selected = ReadInt(screen + 0x570);
    const auto along = [&](const FsGameMenu::Part& part) {    // from the pane as it is drawn: a wide picture squeezes it
        if (part.bar == 0) return 0.0f;
        const Box box = PaneBox(part.bar);
        return (InLayout(pointer, Memory::Read32(part.button + 0x28)).x - box.left) / std::max(1.0f, box.right - box.left);
    };
    if (FsGameMenu::TakeBar(screen)) return FsInput::SetOver(Over::Nothing);
    static int dragged = -1;    // the row of the slider that follows the mouse
    if (!FsInput::ClickStillDown()) dragged = -1;
    for (const FsGameMenu::Part& part : FsGameMenu::PanelParts(screen)) {
        if (dragged < 0 || part.row != dragged || part.bar == 0) continue;
        FsInput::SetOver(Over::Nothing);
        FsGameMenu::ClickPart(part, along(part));
        return;
    }
    const std::vector<FsGameMenu::Part> parts = FsGameMenu::PanelParts(screen);    // tabs, and the choices beside a setting
    const bool mouse = pointer.inside && FsInput::LastDevice() == FsInput::Device::Mouse;
    const auto over = mouse ? std::ranges::find_if(parts, [&](const FsGameMenu::Part& part) { return HitsChild(pointer, part.button); }) : parts.end();
    FsGameMenu::PointAtTab(g_cpu, screen, over != parts.end() && over->row < 0 ? over->number : -1);
    if (pointer.active && over != parts.end()) {
        const FsGameMenu::Part& part = *over;
        FsInput::SetOver(Over::Nothing);    // a click on a choice picks it and is no A
        if (part.row >= 0 && part.row != selected) Call<0x801FBA2C>({screen, static_cast<uint32_t>(part.row), 1});
        if (FsInput::TakeClick()) {
            dragged = part.bar != 0 ? part.row : -1;
            FsGameMenu::ClickPart(part, along(part));
        }
        return;
    }
    const int hovered = Hovered(pointer, 40, selected,
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0x58 + i * 4)); });
    if (hovered >= 0) Call<0x801FBA2C>({screen, static_cast<uint32_t>(hovered), 1});    // Select, with its sound
}

void MapSelect(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0x4FD || Memory::Read32(screen + 0xA0) != 0x491 || FsBoardBrowser::CoversGameList()) return;
    FsInput::WheelPresses(kLeft, kRight);
    // The six boards on the screen, which can go past the end of the list and on from its start.
    const int count = ReadInt(screen + 0xBC), top = ReadInt(screen + 0xC4);
    if (count <= 0) return;
    const int hovered = Hovered(pointer, std::min(count, 6), (ReadInt(screen + 0xC8) - top + count) % count,
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0x54 + i * 4)); });
    if (hovered >= 0) {
        Call<0x80187E6C>({screen, static_cast<uint32_t>((top + hovered) % count)});    // Select
        MoveSound(screen);
    }
    ScrollArrow(pointer, Memory::Read32(screen + 0x8C), kRight, ReadInt(screen + 0xC8));
    ScrollArrow(pointer, Memory::Read32(screen + 0x90), kLeft, ReadInt(screen + 0xC8));
}

// Ten columns of up to three characters, with one wide button in the middle of the last row. While choosing
// what a character's copy looks like, there is one row of six instead.
void CharacterSelect(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0xA61) return;
    FsInput::WheelPresses(kUp, kDown);
    const int column = ReadInt(screen + 0x130), row = ReadInt(screen + 0x134);
    const bool all = ReadInt(screen + 0x16C) < 0;
    constexpr int kWide = 30;
    int selected = all ? column * 3 + row : (row == 0 ? column : -1);
    if (all && row == 2 && column >= 3 && column <= 6) selected = kWide;
    const int hovered = Hovered(pointer, all ? kWide + 1 : 6, selected, [&](int i) {
        const uint32_t icon = Memory::Read32(screen + (i == kWide ? 0xE4 : (all ? 0x54 : 0xCC) + i * 4));
        return HitsChild(pointer, icon) && (all || ReadInt(icon + 0x188) != -1);
    });
    if (hovered < 0 || KeepsPrompt(pointer)) return;
    const uint32_t i = static_cast<uint32_t>(hovered);
    if (i == kWide) Call<0x80227918>({screen, 3, 2, 0});    // Select
    else if (all) Call<0x80227918>({screen, i / 3, i % 3, 0});
    else Call<0x80227918>({screen, i, 0, 0});
    MoveSound(screen);
}

// Six columns of two Miis, with arrows to turn the page. Where guests can play, the tab above them is a third row.
void MiiSelect(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0xCC1) return;
    FsInput::WheelPresses(kLeft, kRight);
    constexpr int kTab = 12;
    const uint32_t tab = Memory::Read8(screen + 0xB4) != 0 ? Memory::Read32(screen + 0x88) : 0;
    const int column = ReadInt(screen + 0xA0), row = ReadInt(screen + 0xA4);
    const int hovered = Hovered(pointer, kTab + 1, row < 2 ? column * 2 + row : kTab, [&](int i) {
        if (i == kTab) return HitsChild(pointer, tab);
        const uint32_t icon = Memory::Read32(screen + 0x54 + i * 4);
        return HitsChild(pointer, icon) && ReadInt(icon + 0x188) != -1;    // -1: no Mii there
    });
    if (hovered >= 0) {
        const uint32_t i = static_cast<uint32_t>(hovered);
        if (i == kTab) Call<0x8022CC9C>({screen, static_cast<uint32_t>(column), 2});    // Select
        else Call<0x8022CC9C>({screen, i / 2, i % 2});
        MoveSound(screen);
        return;
    }
    // There are two tabs, so a click anywhere on it goes to the other one.
    if (row == 2 && pointer.active && HitsChild(pointer, tab) && FsInput::TakeClick()) FsInput::Tap(kRight, ReadInt(screen + 0xB0));
    // The page turns when the selection leaves it at the side.
    const int page = ReadInt(screen + 0xB8);
    const auto turn = [&](uint32_t arrow, uint32_t button, uint32_t edge) {
        if (!ScrollArrow(pointer, Memory::Read32(screen + arrow), button, page)) return;
        Memory::Write32(screen + 0xA0, edge);
        if (row == 2) Memory::Write32(screen + 0xA4, 0);
    };
    turn(0x8C, kRight, 5);
    turn(0x90, kLeft, 0);
}

// Lights the selected one of some Game::GeneralButtonUI and puts out the others.
void Light(uint32_t button, bool selected) {
    if (selected) Call<0x8016CC24>({button});    // Activate
    else Call<0x8016CCB0>({button});             // Deactivate
}

// Game::ZoneSelectUI, the kinds of tour. Those that aren't open yet look different and can't be selected.
void ZoneSelect(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0x300) return;
    FsInput::WheelPresses(kUp, kDown);
    const auto button = [&](int i) { return Memory::Read32(screen + 0x54 + i * 4); };
    const auto open = [&](int i) { return Memory::Read8(button(i) + 0x1B4) != 0; };
    const int hovered = Hovered(pointer, 3, ReadInt(screen + 0x64), [&](int i) { return open(i) && HitsChild(pointer, button(i)); });
    if (hovered < 0) return;
    Memory::Write32(screen + 0x64, static_cast<uint32_t>(hovered));
    for (int i = 0; i < 3; ++i)
        if (open(i)) Light(button(i), i == hovered);
    MoveSound(screen);
}

// Game::CustomizeShopUI: the buttons of The Changing Room and the Costume Shop.
void CustomizeShop(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read8(screen + 0xAC) != 0 || Memory::Read8(screen + 0x144) == 0 || Memory::Read32(screen + 0x12C) != 0x5C1) return;
    FsInput::WheelPresses(kUp, kDown);
    const int hovered = Hovered(pointer, std::clamp(ReadInt(screen + 0x11C), 0, 5), ReadInt(screen + 0x120),
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0xD8 + i * 4)); });
    if (hovered < 0) return;
    Memory::Write32(screen + 0x120, static_cast<uint32_t>(hovered));
    Call<0x80203B94>({screen});    // UpdateButtonSel
    MoveSound(screen);
}

// Game::ItemListWindow: the clothes and other things behind those buttons, and their colors. Seven of them show.
void ItemList(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x30) != 0x3CC) return;
    FsInput::WheelPresses(kUp, kDown);
    const int count = ReadInt(screen + 0x84), top = ReadInt(screen + 0x8C), selected = ReadInt(screen + 0x90);
    const int hovered = Hovered(pointer, std::clamp(count - top, 0, 7), selected - top,
        [&](int i) { return HitsChild(pointer, Memory::Read32(screen + 0x5C + i * 4)); });
    if (hovered >= 0) {
        Memory::Write32(screen + 0x90, static_cast<uint32_t>(top + hovered));
        Call<0x80201238>({screen});    // UpdateListSel
        MoveSound(screen);
        return;
    }
    // The game scrolls when the selection leaves the list, so a click on an arrow starts from its end.
    const auto scroll = [&](uint32_t arrow, uint32_t button, int edge) {
        if (ScrollArrow(pointer, Memory::Read32(screen + arrow), button, selected)) Memory::Write32(screen + 0x90, static_cast<uint32_t>(edge));
    };
    scroll(0x78, kUp, top);
    scroll(0x7C, kDown, std::min(top + 7, count) - 1);
}
// Its question whether to buy, which it asks while it is closed. False when it doesn't.
bool ItemQuestion(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read8(screen + 0xC8) == 0) return false;
    const uint32_t step = Memory::Read32(screen + 0xA4);
    if (step != 0x3F2 && step != 0x417) return false;
    TwoButtons(pointer, screen + 0xBC, screen + 0xC4, kDown);
    return true;
}

// Game::CharacterListUI: three buttons, or a table of characters or Miis whose size depends on what it is for.
void CharacterList(uint32_t screen, const FsInput::Pointer& pointer) {
    const uint32_t step = Memory::Read32(screen + 0x180), mode = Memory::Read32(screen + 0x1A4);
    if (mode == 0 && step == 0x3E0) {
        FsInput::WheelPresses(kUp, kDown);
        const auto button = [&](int i) { return Memory::Read32(screen + 0x128 + i * 4); };
        const auto usable = [&](int i) { return button(i) != 0 && Memory::Read32(screen + 0x164 + i * 4) != 0; };
        const int hovered = Hovered(pointer, 3, ReadInt(screen + 0x160), [&](int i) { return usable(i) && HitsChild(pointer, button(i)); });
        if (hovered < 0) return;
        Memory::Write32(screen + 0x160, static_cast<uint32_t>(hovered));
        for (int i = 0; i < 3; ++i)
            if (usable(i)) Light(button(i), i == hovered);
        MoveSound(screen);
    } else if (mode == 1 && step == 0x60F && ReadInt(screen + 0x19C) > 0) {
        FsInput::WheelPresses(kLeft, kRight);    // past the side it turns the page
        struct Table { uint32_t icons; int columns, rows; };
        const uint32_t kind = Memory::Read32(screen + 0x198);
        const Table table = kind == 6 ? Table{0x90, 7, 4} : kind == 7 ? Table{0x104, 5, 1} : Table{0x68, 5, 2};
        const int hovered = Hovered(pointer, table.columns * table.rows, ReadInt(screen + 0x174) * table.rows + ReadInt(screen + 0x178), [&](int i) {
            const uint32_t icon = Memory::Read32(screen + table.icons + i * 4);
            return icon != 0 && (Memory::Read32(icon + 0x18C) == 4 || ReadInt(icon + 0x190) >= 0) && HitsChild(pointer, icon);
        });
        if (hovered < 0) return;
        Call<0x801F2EE8>({screen, static_cast<uint32_t>(hovered / table.rows), static_cast<uint32_t>(hovered % table.rows)});    // Sel_Chara
        MoveSound(screen);
    }
}

// Game::FlipperHolderUI: the name of a page between two arrows, above the lists of records. See fs_page_arrows.cpp.
void Flipper(uint32_t screen, const FsInput::Pointer& pointer) {
    const bool open = Memory::Read32(screen + 0x28) == 2;
    int clicked = 0;
    bool turns = false;    // without other pages it has no arrows
    if (const uint32_t flipper = Memory::Read32(screen + 0x54); open && flipper != 0 && Memory::Read8(flipper + 0x138) != 0) {
        const uint32_t layout = Memory::Read32(flipper + 0x28);
        for (const int way : {-1, 1}) {
            const uint32_t arrow = layout == 0 ? 0 : FindPane(RootPane(layout), way < 0 ? "n_select_left" : "n_select_right");
            turns |= arrow != 0;
            if (arrow == 0 || !pointer.active || !HitsDrawing(InLayout(pointer, layout), arrow)) continue;
            FsInput::SetOver(Over::Nothing);
            if (FsInput::TakeClick()) clicked = way;
        }
    }
    if (turns) FsPageArrows::EachFrame(g_cpu, clicked);
}

// Game::MessageWindowUI::waitAction: a message, sometimes with yes and no.
void MessageWindow(uint32_t window, const FsInput::Pointer& pointer) {
    if (Memory::Read32(window + 0x2B4) == 3) TwoButtons(pointer, window + 0x2B8, window + 0x2C0);
}

// Every screen made from Game::OpenCloseBase, told apart by its Exec_Active.
void OpenClose(uint32_t screen, const FsInput::Pointer& pointer) {
    const uint32_t kind = Memory::Read32(Memory::Read32(screen) + 0x24);
    if (kind == 0x8023CCB8) return Flipper(screen, pointer);
    if (kind == 0x80201624 && ItemQuestion(screen, pointer)) return;
    if (Memory::Read32(screen + 0x28) != 2) return;    // open and ready
    FsPageArrows::NoteList(screen);
    switch (kind) {
    case 0x8016A038: DataSelect(screen, pointer); break;
    case 0x80181934: TopMenu(screen, pointer); break;
    case 0x801FBE10:
    case 0x801FDD7C:    // SelectMapUI
    case 0x80239360:    // CharacterAnalizeUI
    case 0x802578D8:    // GivenMiiUI
        SelectMenu(screen, pointer);
        break;
    case 0x801734EC:    // TitleScreenUI: play alone or with friends
        if (Memory::Read32(screen + 0x30) == 0x185) TwoButtons(pointer, screen + 0x5C, screen + 0x64);
        break;
    case 0x801888FC: MapSelect(screen, pointer); break;
    case 0x80228984: CharacterSelect(screen, pointer); break;
    case 0x8022CF98: MiiSelect(screen, pointer); break;
    case 0x8021AB50:    // GameRuleSelectUI: easy or standard rules
        if (Memory::Read32(screen + 0x30) == 0x102) TwoButtons(pointer, screen + 0x54, screen + 0x60);
        break;
    case 0x8021F3F8: ZoneSelect(screen, pointer); break;
    case 0x80202910: CustomizeShop(screen, pointer); break;
    case 0x80201624: ItemList(screen, pointer); break;
    case 0x801F5084: CharacterList(screen, pointer); break;
    case 0x801D6594:    // ResultContinueUI: play again or not
        if (Memory::Read32(screen + 0x30) == 0x55F) TwoButtons(pointer, screen + 0x54, screen + 0x60);
        break;
    case 0x801FA4DC:    // MemberNumUI
        TwoButtons(pointer, screen + 0x54, screen + 0x68);
        break;
    case 0x801F1178: {    // GameDialogUI: a DialogUI in a match, where a computer player may have the turn
        const uint32_t input = Memory::Read32(screen + 0x94);
        if (input == 0 || Memory::Read32(input) != kHumanPlayer) break;
        [[fallthrough]];
    }
    case 0x801F07B0:    // DialogUI
        if (Memory::Read32(screen + 0x50) == 3) TwoButtons(pointer, screen + 0x54, screen + 0x5C);    // yes or no
        break;
    default: break;
    }
}

// Game::OptionMenuUIBase: rows with a name and its choices, and a button at the bottom.
// Pointing at a row goes there. A click on a choice presses left or right until it is the one selected.
struct {
    uint32_t screen = 0;
    int row = 0, value = 0, frames = 0;
} g_choice;

void OptionMenu(uint32_t screen, const FsInput::Pointer& pointer) {
    if (Memory::Read32(screen + 0x48) != 1 || Memory::Read8(screen + 0x50) != 0) return;
    FsInput::WheelPresses(kUp, kDown);
    if (g_choice.screen == screen) {
        const int row = ReadInt(screen + 0x30), value = ReadInt(screen + 0x38);
        if (++g_choice.frames > 60 || (row == g_choice.row && value == g_choice.value)) g_choice = {};
        else if (row != g_choice.row) FsInput::Tap(g_choice.row > row ? kDown : kUp, row);
        else FsInput::Tap(g_choice.value > value ? kRight : kLeft, 100 + value);
        return;
    }
    if (!pointer.active) return;
    FsInput::SetOver(Over::Nothing);
    const int selected = ReadInt(screen + 0x30), last = ReadInt(screen + 0x34) - 1;
    const auto go = [&](int row, Over there) {
        if (row != selected) FsInput::Tap(row > selected ? kDown : kUp, selected);
        FsInput::SetOver(row == selected ? there : Over::Selecting);
    };
    if (HitsChild(pointer, Memory::Read32(screen + 0xA4))) return go(last, Over::Selected);
    uint32_t captions = 0;
    switch (Memory::Read32(Memory::Read32(screen) + 0x34)) {    // GetMenu, which returns where the rows start
    case 0x801E26A4: captions = 0xEC; break;    // RuleSelectUI
    case 0x801E1304: captions = 0xC8; break;    // OutOptionMenuUI, from the main menu
    case 0x801E4384: captions = 0xCC; break;    // GameOptionMenuUI, in a match
    default: return;
    }
    for (int row = 0; row < std::min(last, 12); ++row) {
        const uint32_t caption = screen + captions + row * 0x48;    // COptionMenuCaption
        if (Memory::Read8(caption + 1) != 0) continue;              // can't be changed
        if (HitsChild(pointer, Memory::Read32(caption + 8))) return go(row, Over::Nothing);
        for (int i = 0; i < 10; ++i) {
            const uint32_t choice = Memory::Read32(caption + 0x20 + i * 4);
            // "Custom" target amount: once chosen, A opens it for typing. The box with the amount belongs to it.
            const bool custom = captions == 0xEC && row == 1 && i == 1;
            if (Memory::Read8(caption + 0x14 + i) == 0 ||
                !(HitsChild(pointer, choice) || (custom && HitsChild(pointer, Memory::Read32(screen + 0xCC))))) continue;
            if (custom && row == selected && ReadInt(screen + 0x38) == i)
                return FsInput::SetOver(Over::Selected);
            if (FsInput::TakeClick()) g_choice = {screen, row, i, 0};
            return go(row, Over::Nothing);
        }
    }
}

// ---- the button prompts at the bottom ----

// The button of a prompt that shows one of six pictures.
uint32_t PictureButton(uint32_t pane) {
    constexpr std::array<std::pair<std::string_view, uint32_t>, 6> kPictures = {{
        {"p_botan01", kOne}, {"p_botan02", kTwo}, {"p_botan03", FsInput::kPlus},
        {"p_botan04", FsInput::kMinus}, {"p_botan05", FsInput::kA}, {"p_botan06", FsInput::kB}}};
    for (const auto& [name, button] : kPictures)
        if (FindPane(pane, name) != 0) return button;
    return 0;
}

void AddFloat(uint32_t address, float change) { Memory::WriteFloat32(address, Memory::ReadFloat32(address) + change); }

// Game::BackTitleButton shows two buttons and a plus sign. For the keyboard and mouse one is enough: the second
// picture and the sign go, and the text and the end of the box move into their place.
void OneButton(uint32_t widget, bool one) {
    const uint32_t root = RootPane(Memory::Read32(widget + 0x28));
    const uint32_t second = FindPane(root, "p_1_01", true), sign = FindPane(root, "t_01", true);
    if (second == 0 || sign == 0) return;
    const uint8_t flags = Memory::Read8(second + 0xBB);
    if (((flags & 1) == 0) == one) return;
    Memory::Write8(second + 0xBB, flags ^ 1);
    Memory::Write8(sign + 0xBB, Memory::Read8(sign + 0xBB) ^ 1);
    const float width = Memory::ReadFloat32(widget + 0x18C) - Memory::ReadFloat32(widget + 0x180);    // between the two
    const float change = one ? -width : width;
    if (const uint32_t text = FindPane(root, "t_00", true); text != 0) AddFloat(text + 0x2C, change);
    for (std::string_view name : {"w_00", "w_flash_00"}) {
        const uint32_t box = FindPane(root, name, true);
        if (box == 0) continue;
        AddFloat(box + 0x4C, change / Memory::ReadFloat32(box + 0x44));    // it is drawn at a scale of its own
        AddFloat(box + 0x2C, change * static_cast<float>(Memory::Read8(box + 0xBA) % 3) / 2.0f);    // from its left end
    }
}

// Every Game::ButtonHelpUI there is, and when it last ran. The match has one and so has each arcade game.
struct Help { uint32_t ui = 0, frame = 0; };
std::array<Help, 4> g_helps;

// Outside a match: Game::GameSequenceManager has two prompts, the one on the title bar and "With friends".
// Returns the buttons of the one under the mouse.
uint32_t MenuPrompts(const FsInput::Pointer& pointer) {
    const uint32_t manager = Memory::Read32(0x80817DC4);
    bool friendsShown = false;
    uint32_t over = 0;
    if (manager != 0) {
        for (uint32_t i = 0; i < 2; ++i) {
            const uint32_t prompt = Memory::Read32(manager + 0x2D8 + i * 4);
            if (prompt == 0 || Memory::Read8(prompt + 0x179) == 0) continue;    // IsOpen
            if (HitsChild(pointer, prompt)) over = PictureButton(RootPane(Memory::Read32(prompt + 0x28)));
        }
        if (const uint32_t bar = Memory::Read32(manager + 0x2D0); bar != 0 && Memory::Read32(bar + 0x140) != 0xB) {
            const uint32_t layout = Memory::Read32(bar + 0x28);
            const uint32_t guide = FindPane(RootPane(layout), "n_guide_00");
            if (guide != 0 && HitsDrawing(InLayout(pointer, layout), guide)) over = PictureButton(guide);
        }
        if (const uint32_t friends = Memory::Read32(manager + 0x2E8); friends != 0) {
            OneButton(friends, FsInput::LastDevice() != FsInput::Device::Remote);
            // Base_Exec takes the buttons on these conditions.
            friendsShown = Memory::Read8(manager + 0x391) != 0 && Memory::Read8(manager + 0x390) != 0 && Memory::Read32(manager + 0x2E0) == 1;
            if (friendsShown && HitsChild(pointer, friends)) over = kOne | FsInput::kB;
        }
    }
    FsInput::SetFriendsShown(friendsShown);
    return over;
}

// In a match: Game::ButtonHelpUI, each with six Game::ButtonHelpUnitUI.
uint32_t MatchPrompts(const FsInput::Pointer& pointer) {
    for (const Help& help : g_helps) {
        if (help.ui == 0 || FsInput::Frame() - help.frame > 2) continue;
        if (Memory::Read32(Memory::Read32(help.ui + 0x34) + 0x54) == 0) continue;    // not in the layout manager
        for (uint32_t i = 0; i < 6; ++i) {
            const uint32_t layout = Memory::Read32(help.ui + 0x38 + i * 0x50 + 0x4C);
            if (layout != 0 && HitsDrawing(InLayout(pointer, layout), RootPane(layout))) return PictureButton(RootPane(layout));
        }
    }
    return 0;
}

// The arrows above and below the results, which stand for Up and Down.
uint32_t ResultArrows(const FsInput::Pointer& pointer) {
    const uint32_t arrows = FsResultsPage::Arrows();    // Game::ResultArrowUI
    if (arrows == 0) return 0;
    constexpr std::array<uint32_t, 2> kButtons = {0x0008u, 0x0004u};
    for (uint32_t i = 0; i < kButtons.size(); ++i) {
        const uint32_t layout = Memory::Read32(arrows + 0x7C + i * 0x48);
        const uint32_t arrow = layout == 0 ? 0 : FindPane(RootPane(layout), i == 0 ? "n_arrow01" : "n_arrow02");
        if (arrow != 0 && HitsDrawing(InLayout(pointer, layout), arrow)) return kButtons[i];
    }
    return 0;
}
} // namespace

int32_t PointedLine(CpuContext* ctx, uint32_t menu) {
    g_cpu = ctx;
    return LinePointedAt(menu, FsInput::GetPointer());
}

bool FindLines(CpuContext* ctx, uint32_t menu, Edges& edges) {
    g_cpu = ctx;
    const int32_t count = std::min(ReadInt(menu + 0x178), 10);
    Box box{1e6f, -1e6f, -1e6f, 1e6f};
    uint32_t layout = 0;
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t line = Memory::Read32(menu + 0xF0 + i * 4);
        if (line == 0 || Memory::Read32(line + 0x28) == 0) continue;
        layout = Memory::Read32(line + 0x28);
        GrowToDrawing(box, RootPane(layout));
    }
    if (layout == 0 || box.right <= box.left) return false;
    const float halfWidth = Memory::ReadFloat32(layout + 0x28 + 0x18) / 2.0f, halfHeight = Memory::ReadFloat32(layout + 0x28 + 0x1C) / 2.0f;
    edges = {box.right / halfWidth, -box.top / halfHeight, -box.bottom / halfHeight};
    return true;
}

uint32_t TakePrompt() {
    const FsInput::Pointer pointer = FsInput::GetPointer();
    uint32_t over = MenuPrompts(pointer);
    if (!pointer.active) return 0;
    if (over == 0) over = MatchPrompts(pointer);
    if (over == 0) over = ResultArrows(pointer);
    return over != 0 && FsInput::TakeClick() ? over : 0;
}

// Game::ButtonHelpUI::exec
extern "C" void FS_ButtonHelpExec(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80180208u);
    const uint32_t ui = ctx->gpr[3];
    auto help = std::ranges::find(g_helps, ui, &Help::ui);
    if (help == g_helps.end()) help = std::ranges::min_element(g_helps, {}, &Help::frame);
    *help = {ui, FsInput::Frame()};
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0180208, FS_ButtonHelpExec, "FS_ButtonHelpExec");

// A GameInputUI holds what was pressed (+0xC) and what that does (+0x24). When it goes away, ~GameInputUI gives a finished
// choice to the game's log only if something was pressed too. Without that, choices made on a phone or by pointing alone
// reach neither the match log nor the other players.
static void CountAsPress(uint32_t ui) {
    constexpr uint32_t kPress = 0xC, kDoes = 0x24, kSize = 0x18, kKind = 4, kDone = 0x3C;
    constexpr uint8_t kNothing = 0x2D;
    if (Memory::Read8(ui + kDone) == 0 || Memory::Read8(ui + kDoes + kKind) == kNothing || Memory::Read8(ui + kPress + kKind) != kNothing) return;
    for (uint32_t i = 0; i < kSize; ++i) Memory::Write8(ui + kPress + i, Memory::Read8(ui + kDoes + i));
}

// GameInputUI::procNoneVirtualKey, shared by all 31 screens of a match. The game calls it when the player
// whose turn it is has pressed nothing, and takes 1 to mean "I dealt with this frame".
extern "C" void FS_NoVirtualKey(CpuContext* ctx) {
    g_cpu = ctx;
    const uint32_t ui = ctx->gpr[3];
    const uint32_t input = Memory::Read32(ui + 4);
    bool done = FsParty::Answer(ctx, ui);
    if (!done && input != 0 && Memory::Read32(input) == kHumanPlayer) {
        const FsInput::Pointer pointer = FsInput::GetPointer();
        switch (Memory::Read32(Memory::Read32(ui) + 0x10)) {    // which procVirtualKey this screen has
        case 0x801EBC6C: done = MenuWindow(ui, pointer); break;
        case 0x80104C10:
            if (const NumberChange change = Number(pointer); change.a != 0 || change.b != 0) {
                Select(ui, change.a, change.b);
                done = true;
            }
            break;
        case 0x8018F280: done = Walk(ui, pointer); break;
        case 0x800E88BC: done = ViewMap(ui, pointer); break;
        case 0x800D4D80: done = VentureCards(ui, pointer); break;
        case 0x80111ADC: done = Districts(ui, pointer); break;
        case 0x8015C55C: done = VacantList(ui, pointer); break;
        case 0x8015E554: done = Members(ui, pointer); break;
        case 0x80160090: done = MemberPositions(ui, pointer); break;
        case 0x800F3DFC: done = Blocks(ui, pointer); break;
        case 0x80152370: done = Slimes(ui, pointer); break;
        default: break;
        }
    }
    if (done) CountAsPress(ui);
    ctx->gpr[3] = done ? 1 : 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF009729C, FS_NoVirtualKey, "FS_NoVirtualKey");

// UIGameNumber::ExecNum. In a match it makes its input screen on the stack, without a way back to itself.
// The target amount before a match has no such screen: there the changes are the last two arguments.
extern "C" void FS_NumberExec(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80104C68u);
    const auto arguments = std::to_array({ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9]});
    const uint32_t screen = arguments[0];
    if (g_number.screen != screen) g_number = {.screen = screen};
    const bool ready = Memory::Read32(screen + 0x30) == 2;
    if (arguments[1] == 0 && ready && arguments[5] == 0 && arguments[6] == 0 && g_number.frame != FsInput::Frame()) {
        g_number.frame = FsInput::Frame();    // the game runs this 32 times in a row to skip an animation
        g_cpu = ctx;
        const auto speed = ctx->fpr[1];
        const NumberChange change = Number(FsInput::GetPointer());
        ctx->fpr[1] = speed;
        for (size_t i = 0; i < arguments.size(); ++i) ctx->gpr[3 + i] = arguments[i];
        ctx->gpr[8] = static_cast<uint32_t>(change.a);
        ctx->gpr[9] = static_cast<uint32_t>(change.b);
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0104C68, FS_NumberExec, "FS_NumberExec");

// These run before the screen's own code, which then reads the buttons as always.
template <uint32_t Address, void (*Screen)(uint32_t, const FsInput::Pointer&)>
void Before(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(Address);
    g_cpu = ctx;
    const uint32_t screen = ctx->gpr[3];
    Screen(screen, FsInput::GetPointer());
    ctx->gpr[3] = screen;
    (*next)(ctx);
}
extern "C" void FS_OpenCloseExec(CpuContext* ctx) { Before<0x8016C710u, OpenClose>(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0xF016C710, FS_OpenCloseExec, "FS_OpenCloseExec");
extern "C" void FS_OptionMenuExec(CpuContext* ctx) { Before<0x801DFAFCu, OptionMenu>(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0xF01DFAFC, FS_OptionMenuExec, "FS_OptionMenuExec");
extern "C" void FS_MessageWait(CpuContext* ctx) { Before<0x8018D0A0u, MessageWindow>(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0xF018D0A0, FS_MessageWait, "FS_MessageWait");

} // namespace FsMouse
