// The "Dice rolls" page of the results: one page further down than the prizes, in the game's own results screen.
//
// The game has three pages there: the graph, the assets, and the prizes. Ours is the assets page
// (Game::AssetDetailViewUI) with other words and numbers in it, because that is a table of rows for four players.
// It is never next to the assets page, so the two are never seen together. What we change in its layout is written
// down and put back before the game opens that page itself.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_error.h>

#include "abi_bridge.h"
#include "fs_dice.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_results_page.h"
#include "fs_statistics_match.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsResultsPage {
namespace {
using FsGuest::Call;
using FsGuest::Stack;

// Game::GameResultScene
constexpr uint32_t kState = 0x2CC, kAvatars = 0x1F0, kPrizes = 0x2F0, kAssets = 0x2F4, kArrows = 0x2F8, kButtons = 0x300,
                   kPageAsked = 0x338, kPageShown = 0x33C;
constexpr uint32_t kFirstFrame = 1009, kBrowsing = 1098, kClosing = 1104;    // steps of Base_Exec
constexpr uint32_t kNothing = 1000;    // not a step: Base_Exec then only does what it does in every frame
constexpr uint32_t kPrizePage = 0;
// Game::GameSceneBase::SEQ_INPUT
enum Input : uint32_t { kOk, kBack, kUp, kDown, kPlus = 6 };
enum Arrow : uint32_t { kArrowUp, kArrowDown };
// Game::ButtonHelpID::BtnType
constexpr uint32_t kPlusHelp = 2, kBackHelp = 5;

// Game::AssetDetailViewUI
constexpr uint32_t kSceneLayout = 0x38, kPlayerLayouts = 0x3C;
// nw4r::lyt::Pane, and what a TextBox and a Material have besides
constexpr uint32_t kMaterial = 0x28, kPlace = 0x2C, kScale = 0x44, kSize = 0x4C, kVisible = 0xBB, kFontSize = 0xE8, kTexMaps = 0x40;

constexpr int kRows = 9, kPlayers = 4;
constexpr float kRowHeight = 25.0f;

constexpr uint32_t kFirstText = 0x38000000u;
enum : uint32_t { kCopyText, kCopiedText, kFailedText, kTexts };

bool g_open = false;            // our page is the one shown
uint32_t g_scene = 0, g_frame = 0;
int g_answerFrames = 0;         // for as long as the prompt says "Copied"
uint32_t g_assets = 0;          // the page we changed
std::vector<std::pair<uint32_t, uint32_t>> g_before;    // what was at these addresses

std::string Words(const char* english, const char* french, const char* spanish) {
    const std::string language = FsGuest::Language();
    return language == "fr" ? french : language == "es" ? spanish : english;
}

// ---- changing the layout, and back ----

void Change(uint32_t address, uint32_t value) {
    g_before.emplace_back(address, Memory::Read32(address));
    Memory::Write32(address, value);
}
void Change(uint32_t address, float value) {
    g_before.emplace_back(address, Memory::Read32(address));
    Memory::WriteFloat32(address, value);
}
void ChangeBack() {
    for (auto change = g_before.rbegin(); change != g_before.rend(); ++change) Memory::Write32(change->first, change->second);
    g_before.clear();
}

uint32_t Pane(CpuContext* ctx, uint32_t layout, const std::string& name) {
    const Stack stack(ctx, 0x20);
    FsGuest::WriteText(stack.at(0), name);
    return Call(ctx, 0x8006EB44u, {layout, stack.at(0)});    // Scene::Layout::Obj::get_pane
}
void Show(uint32_t pane, bool shown) {
    if (pane == 0) return;
    const uint32_t word = Memory::Read32(pane + kVisible - 3);    // its last byte
    Change(pane + kVisible - 3, shown ? word | 1u : word & ~1u);
}
void Move(uint32_t pane, float y) { if (pane != 0) Change(pane + kPlace + 4, y); }
void Resize(uint32_t pane, float height) { if (pane != 0) Change(pane + kSize + 4, height); }

// Shows a text, narrower if it doesn't fit. This changes the size of the letters.
void SetText(CpuContext* ctx, uint32_t layout, const std::string& name, const std::string& text) {
    const Stack stack(ctx, 0x30);
    FsGuest::WriteText(stack.at(0), name);
    FsGuest::MakeString(ctx, stack.at(0x20), text);
    Call(ctx, 0x800DC574u, {layout, stack.at(0), stack.at(0x20)});    // Game::SetLayoutAdjustText
    if ((Memory::Read32(stack.at(0x20)) >> 31) != 0) FsGuest::Delete(ctx, Memory::Read32(stack.at(0x28)));
}

// ---- the bars ----

constexpr int kWidth = 128, kHeight = 256;                              // of a picture
constexpr uint32_t kPictureSize = kWidth * kHeight * 2, kRgb5A3 = 5;
constexpr float kBarsWidth = 94.0f, kBarsLeft = 4.0f, kLongest = 54.0f, kThickness = 13.0f;    // on the page

struct Colour { int r, g, b; };

// The colour a player chose, as on the frame around the numbers.
Colour PlayerColour(int player) {
    constexpr uint32_t kSettings = 0x8081727Cu, kPlayerInfo = 0x214u + 4u, kPlayerInfoSize = 0x84u, kColour = 0x6Cu;
    constexpr uint32_t kColours = 0x80417720u + 68u + 4u, kColourCount = 16;
    const uint32_t settings = Memory::Read32(kSettings);
    const uint32_t chosen = settings == 0 ? 0 : Memory::Read32(settings + kPlayerInfo + static_cast<uint32_t>(player) * kPlayerInfoSize + kColour);
    const uint32_t rgba = Memory::Read32(kColours + (chosen < kColourCount ? chosen : 0) * 4);
    return {static_cast<int>(rgba >> 24), static_cast<int>(rgba >> 16 & 0xFF), static_cast<int>(rgba >> 8 & 0xFF)};
}

// One bar for each row, `longest` being the longest of all players. The picture covers `rows` rows of the page.
void DrawBars(uint32_t picture, const std::vector<int>& counts, int longest, Colour colour) {
    const auto rows = static_cast<float>(counts.size());
    const float unitX = kBarsWidth / kWidth, unitY = rows * kRowHeight / kHeight;    // size of a pixel on the page
    for (int y = 0; y < kHeight; ++y) {
        const float pageY = (static_cast<float>(y) + 0.5f) * unitY;
        const auto row = std::min(static_cast<size_t>(pageY / kRowHeight), counts.size() - 1);
        const float fromMiddle = std::abs(pageY - (static_cast<float>(row) + 0.5f) * kRowHeight);
        const float right = kBarsLeft + kLongest * static_cast<float>(counts[row]) / static_cast<float>(std::max(longest, 1));
        for (int x = 0; x < kWidth; ++x) {
            const float pageX = (static_cast<float>(x) + 0.5f) * unitX;
            const float outX = std::max(kBarsLeft - pageX, pageX - right) / unitX, outY = (fromMiddle - kThickness / 2.0f) / unitY;
            const float cover = counts[row] == 0 ? 0.0f : std::clamp(0.5f - std::max(outX, outY), 0.0f, 1.0f);
            // Three bits of alpha and four of each colour, or opaque with five of each.
            const auto alpha = static_cast<int>(std::lround(cover * 7.0f));
            const int pixel = alpha == 7 ? 0x8000 | colour.r >> 3 << 10 | colour.g >> 3 << 5 | colour.b >> 3
                                         : alpha << 12 | colour.r >> 4 << 8 | colour.g >> 4 << 4 | colour.b >> 4;
            // In tiles of 4 by 4.
            const int at = (y / 4 * (kWidth / 4) + x / 4) * 16 + y % 4 * 4 + x % 4;
            Memory::Write16(picture + static_cast<uint32_t>(at) * 2, static_cast<uint16_t>(pixel));
        }
    }
}

// Shows the bars in one of the pictures of "1st" to "4th" that this player doesn't need.
void ShowBars(CpuContext* ctx, uint32_t layout, int player, const std::vector<int>& counts, int longest, float middle) {
    static uint32_t pictures = 0;    // kept, because the screen is drawn from it after we are done here
    constexpr uint32_t kObjectSize = 0x20, kStep = kPictureSize + kObjectSize;
    if (pictures == 0) pictures = Call(ctx, 0x8000D474u, {kStep * kPlayers});    // Memory::memalign32
    if (pictures == 0) return;
    uint32_t pane = 0;
    for (int i = 1; i <= 4 && pane == 0; ++i) {
        const uint32_t place = Pane(ctx, layout, "p_order_0" + std::to_string(i));
        if (place != 0 && (Memory::Read8(place + kVisible) & 1) == 0) pane = place;
    }
    if (pane == 0) return;
    const uint32_t picture = pictures + static_cast<uint32_t>(player) * kStep, object = picture + kPictureSize;
    DrawBars(picture, counts, longest, PlayerColour(player));
    Call(ctx, 0x802AECF0u, {object, picture, kWidth, kHeight, kRgb5A3, 0, 0, 0});    // GXInitTexObj
    const uint32_t map = Memory::Read32(Memory::Read32(pane + kMaterial) + kTexMaps);
    for (uint32_t at = 0; at < 0x1C; at += 4) Change(map + at, Memory::Read32(map + at));
    Call(ctx, 0x800DD638u, {pane, object});    // Game::SetLayoutPlayerPicture
    Change(pane + kPlace, 0.0f);
    Move(pane, middle);
    Change(pane + kScale, 1.0f);
    Change(pane + kScale + 4, 1.0f);
    Change(pane + kSize, kBarsWidth);
    Resize(pane, static_cast<float>(counts.size()) * kRowHeight);
    Show(pane, true);
}

// ---- the page ----

std::string OneDecimal(double number) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%.1f", number);
    std::string out = text.data();
    const std::string language = FsGuest::Language();
    if (language != "en") std::ranges::replace(out, '.', ',');
    return out;
}

// Heights here are measured from the middle of the first row, upwards.
void Fill(CpuContext* ctx, uint32_t ui) {
    // Two rows below the numbers of the die, or one if there is no room for two.
    const int largest = std::clamp(static_cast<int>(Memory::Read32(FsGuest::kBoard + 0x5424u)), 1, 99);
    const int faces = std::min(largest, kRows - 1), below = std::min(kRows - faces, 2);
    std::array<std::vector<int>, kPlayers> counts;
    std::array<int, kPlayers> rolls{}, sums{};
    counts.fill(std::vector<int>(static_cast<size_t>(faces)));
    int longest = 0;
    for (const FsDice::Roll& roll : FsDice::Rolls()) {
        if (roll.kind != FsDice::Roll::Free || roll.value < 1) continue;
        const auto player = static_cast<size_t>(roll.player);
        longest = std::max(longest, ++counts[player][static_cast<size_t>(std::min(roll.value, faces)) - 1]);
        ++rolls[player];
        sums[player] += roll.value;
    }

    constexpr float kGap = 12.0f;    // between the last row of the die and the next, as between the game's groups
    const auto rowY = [&](int row) { return -kRowHeight * static_cast<float>(row) - (row >= faces ? kGap : 0.0f); };
    const float upper = kRowHeight * static_cast<float>(faces) + 6.0f, lower = kRowHeight * static_cast<float>(below) + 6.0f;

    const uint32_t scene = Memory::Read32(ui + kSceneLayout);
    const std::string rolled = Words("Rolled ", "Lancers de ", "Tiradas de ");
    for (int row = 0; row < kRows; ++row) {
        const std::string number = std::to_string(row);
        const uint32_t group = Pane(ctx, scene, "n_sub_0" + number), label = Pane(ctx, scene, "t_sub_0" + number);
        const bool shown = row < faces + below;
        Show(group, shown);
        if (!shown || group == 0 || label == 0) continue;
        Move(group, 100.0f + rowY(row));
        Change(label + kFontSize, Memory::Read32(label + kFontSize));    // SetText changes it
        std::string text;
        if (row < faces) text = rolled + std::to_string(row + 1) + (row + 1 == faces && faces < largest ? "+" : "");
        else if (row == faces + below - 1) text = Words("Average (fair: ", "Moyenne (normale : ", "Media (normal: ") + OneDecimal((largest + 1) / 2.0) + ")";
        else text = Words("Rolls", "Lancers", "Tiradas");
        SetText(ctx, scene, "t_sub_0" + number, text);
    }

    for (int player = 0; player < kPlayers; ++player) {
        const auto p = static_cast<size_t>(player);
        // The frames. The first also goes round the picture of the player, 45 above the first row.
        const std::string frame = "cw_player_0" + std::to_string(player + 1) + "_0";
        const uint32_t first = Pane(ctx, scene, frame + "0"), second = Pane(ctx, scene, frame + "1");
        // Which windows are the coloured edge and the dark inside, for each player.
        static constexpr std::array<std::array<const char*, 4>, kPlayers> kWindows = {{
            {"w_player_01_01", "w_player_01_00", "w_player_01_04", "w_player_01_02"},
            {"w_player_01_06", "w_player_01_07", "w_player_01_08", "w_player_01_09"},
            {"w_player_01_12", "w_player_01_13", "w_player_01_14", "w_player_01_15"},
            {"w_player_01_18", "w_player_01_19", "w_player_01_20", "w_player_01_21"}}};
        constexpr float kHead = 48.0f, kTop = 149.0f;    // the game's own first frame is 154 high around 72
        const float height = kHead + upper;
        Move(first, kTop - height / 2.0f);
        Resize(first, height);
        Resize(Pane(ctx, scene, kWindows[p][0]), height);
        Move(Pane(ctx, scene, kWindows[p][1]), -21.0f);
        Resize(Pane(ctx, scene, kWindows[p][1]), upper);
        Move(second, kTop - height - (lower + 6.0f) / 2.0f);
        Resize(second, lower + 6.0f);
        Resize(Pane(ctx, scene, kWindows[p][2]), lower + 6.0f);
        Resize(Pane(ctx, scene, kWindows[p][3]), lower);
        Show(Pane(ctx, scene, frame + "2"), false);

        if (Memory::Read32(g_scene + kAvatars + static_cast<uint32_t>(player) * 4) == 0) continue;    // nobody
        const uint32_t layout = Memory::Read32(ui + kPlayerLayouts + static_cast<uint32_t>(player) * 4);
        for (int row = 0; row < kRows; ++row) {
            const std::string name = "t_num_0" + std::to_string(row);
            const uint32_t text = Pane(ctx, layout, name);
            const bool shown = row < faces + below;
            Show(text, shown);
            if (!shown || text == 0) continue;
            Move(text, 77.0f + rowY(row));
            Change(text + kPlace, -2.0f);
            Change(text + kSize, 86.0f);
            Resize(text, 23.0f);
            Change(text + kFontSize, 18.0f);
            Change(text + kFontSize + 4, 23.0f);
            std::string value;
            if (row < faces) value = std::to_string(counts[p][static_cast<size_t>(row)]);
            else if (row < faces + below - 1) value = std::to_string(rolls[p]);
            else value = rolls[p] == 0 ? "-" : OneDecimal(static_cast<double>(sums[p]) / rolls[p]);
            SetText(ctx, layout, name, value);
        }
        // The rows are inside a pane at -90.
        ShowBars(ctx, layout, player, counts[p], longest, -90.0f + 77.0f - kRowHeight * static_cast<float>(faces - 1) / 2.0f);
    }
    const float height = 13.0f + upper + lower;
    Resize(Pane(ctx, scene, "w_00"), height);
}

bool Pressed(CpuContext* ctx, uint32_t scene, Input input) { return Call(ctx, 0x801666ACu, {scene, input, 0, 0}) != 0; }    // RemoconPress
void Sound(CpuContext* ctx, uint32_t scene, uint32_t sound) {
    ctx->fpr[1].d = -1.0;
    Call(ctx, 0x8003CAD0u, {scene, sound});    // Game::SeManager::PlaySE
}
void ShowArrow(CpuContext* ctx, uint32_t scene, Arrow arrow, bool shown) {
    Call(ctx, 0x801E5210u, {Memory::Read32(scene + kArrows), arrow, shown, 0});
}
void OpenPage(CpuContext* ctx, uint32_t scene, bool prizes, uint32_t direction) {
    Call(ctx, prizes ? 0x801D87B0u : 0x801DA528u, {Memory::Read32(scene + (prizes ? kPrizes : kAssets)), scene + kAvatars, direction});
}
void ClosePage(CpuContext* ctx, uint32_t scene, bool prizes, uint32_t direction) {
    Call(ctx, prizes ? 0x801D9F50u : 0x801DC044u, {Memory::Read32(scene + (prizes ? kPrizes : kAssets)), direction});
}

void SetHelp(CpuContext* ctx, uint32_t scene, uint32_t text) {
    Call(ctx, 0x8017FDC8u, {Memory::Read32(scene + kButtons), kPlusHelp, kFirstText + text});    // ButtonHelpUI::RequestBtn
}

void HideHelp(CpuContext* ctx, uint32_t scene) { Call(ctx, 0x8017FDD8u, {Memory::Read32(scene + kButtons), kPlusHelp}); }    // UnRequestBtn

void Copy(CpuContext* ctx, uint32_t scene) {
    const bool copied = SDL_SetClipboardText(FsDice::Report().c_str());
    if (!copied) RT_LOG(RT_TAG_RUNTIME) << "the results could not be copied: " << SDL_GetError() << std::endl;
    Sound(ctx, scene, 0);
    SetHelp(ctx, scene, copied ? kCopiedText : kFailedText);
    g_answerFrames = 90;
}

// While the player looks through the pages. Returns true if the game should not look at the buttons in this frame.
bool Browse(CpuContext* ctx, uint32_t scene) {
    FsInput::WheelPresses(0x0008u, 0x0004u);
    if (!g_open) {
        if (Memory::Read32(scene + kPageShown) != kPrizePage || Pressed(ctx, scene, kBack) || Pressed(ctx, scene, kUp)) return false;
        if (!Pressed(ctx, scene, kDown) && !Pressed(ctx, scene, kOk)) return false;
        Sound(ctx, scene, 0);
        Call(ctx, 0x801E5290u, {Memory::Read32(scene + kArrows), kArrowDown});    // ResultArrowUI::Flash
        ClosePage(ctx, scene, true, 0);
        OpenPage(ctx, scene, false, 0);
        g_assets = Memory::Read32(scene + kAssets);
        Fill(ctx, g_assets);
        // Only here: on the other pages a second prompt would lie under the arrow at the bottom.
        SetHelp(ctx, scene, kCopyText);
        g_answerFrames = 0;
        g_open = true;
        return true;
    }
    if (g_answerFrames > 0 && --g_answerFrames == 0) SetHelp(ctx, scene, kCopyText);
    if (Pressed(ctx, scene, kUp)) {
        Sound(ctx, scene, 0);
        Call(ctx, 0x801E5290u, {Memory::Read32(scene + kArrows), kArrowUp});
        ClosePage(ctx, scene, false, 1);
        OpenPage(ctx, scene, true, 1);
        HideHelp(ctx, scene);
        g_open = false;
    } else if (Pressed(ctx, scene, kPlus)) {
        Copy(ctx, scene);
    }
    return true;
}

// What Base_Exec does for Back, for our page.
void Close(CpuContext* ctx, uint32_t scene) {
    Sound(ctx, scene, 1);
    ClosePage(ctx, scene, false, 0);
    Call(ctx, 0x801E512Cu, {Memory::Read32(scene + kArrows)});                  // ResultArrowUI::Close
    Call(ctx, 0x8017FDD8u, {Memory::Read32(scene + kButtons), kBackHelp});     // ButtonHelpUI::UnRequestBtn
    HideHelp(ctx, scene);
    Memory::Write32(scene + kState, kClosing);
    g_open = false;
}

void Forget() {
    g_before.clear();
    g_assets = 0;
    g_open = false;
}
} // namespace

const std::string* FindText(uint32_t message) {
    if (message < kFirstText || message >= kFirstText + kTexts) return nullptr;
    static std::string text;
    switch (message - kFirstText) {
    case kCopyText: text = Words("Copy results", "Copier les résultats", "Copiar resultados"); break;
    case kCopiedText: text = Words("Copied", "Copié", "Copiado"); break;
    default: text = Words("Could not copy", "Échec de la copie", "No se pudo copiar"); break;
    }
    return &text;
}

uint32_t Arrows() { return g_scene != 0 && FsInput::Frame() - g_frame <= 2 ? Memory::Read32(g_scene + kArrows) : 0; }

// Game::GameResultScene::Base_Exec
extern "C" void FS_ResultsExec(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801762D8u);
    const uint32_t scene = ctx->gpr[3], state = Memory::Read32(scene + kState);
    const bool browsing = state == kFirstFrame || state == kBrowsing;
    if (!browsing) {
        // The pages are gone after this, or not there yet.
        if (state != kClosing) Forget();
        (*next)(ctx);
        if (Memory::Read32(scene + kState) == kFirstFrame) {
            FsStatistics::Finished(scene);
            FsDice::Finished();
        }
        return;
    }
    g_scene = scene;
    g_frame = FsInput::Frame();
    bool ours = false, closes = false;
    {
        const Stack stack(ctx);
        closes = Pressed(ctx, scene, kBack);
        if (closes && g_open) Close(ctx, scene);
        else if (!closes) ours = Browse(ctx, scene);
    }
    ctx->gpr[3] = scene;
    if (ours) {
        Memory::Write32(scene + kState, kNothing);
        (*next)(ctx);
        Memory::Write32(scene + kState, kBrowsing);
    } else {
        (*next)(ctx);
    }
    if (Memory::Read32(scene + kState) != kBrowsing) return;
    const Stack stack(ctx);
    // On the last of the game's pages there is one more below now.
    if (Memory::Read32(scene + kPageShown) == kPrizePage) {
        ShowArrow(ctx, scene, kArrowUp, true);
        ShowArrow(ctx, scene, kArrowDown, !g_open);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF01762D8, FS_ResultsExec, "FS_ResultsExec");

// Game::AssetDetailViewUI::Open(avatars, direction)
extern "C" void FS_AssetsOpen(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801DA528u);
    // Matches have a page like this too, perhaps in the same place in memory after the results are gone.
    if (ctx->gpr[3] == g_assets && FsInput::Frame() - g_frame <= 2) ChangeBack();
    g_before.clear();
    g_assets = 0;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01DA528, FS_AssetsOpen, "FS_AssetsOpen");

} // namespace FsResultsPage
