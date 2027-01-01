#include "fs_quick_chat.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <utility>

#include "fs_game_hold.h"
#include "fs_match_lines.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "runtime_log.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace QuickChat {
namespace {
using FsGameMenu::Button;
using FsGameMenu::Words;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kMostShown = 5;
constexpr float kSeconds = 8, kFading = 1;          // how long a line is over the game
constexpr double kBurst = 3, kRefill = 3;           // so many at once, and then one in so many seconds
constexpr SDL_Scancode kKey = SDL_SCANCODE_T;

struct Line {
    uint8_t player;
    std::string name, text;
    Clock::time_point at;
};
std::deque<Line> g_lines;

// Counted here for everybody, because a changed game doesn't count for itself.
struct Budget {
    double left = kBurst;
    Clock::time_point at = Clock::now();
    bool take() {
        const auto now = Clock::now();
        left = std::min(kBurst, left + std::chrono::duration<double>(now - std::exchange(at, now)).count() / kRefill);
        if (left < 1) return false;
        left -= 1;
        return true;
    }
};
std::array<Budget, netplay::kMaxPlayers> g_budgets;
std::array<bool, netplay::kMaxPlayers> g_muted{};
bool g_open = false, g_hasMouse = false, g_tooFast = false;

void Trace(const std::string& what) {
    static const bool on = std::getenv("FS_TEST_ONLINE_TRACE") != nullptr;
    if (on) RT_LOG(RT_TAG_RUNTIME) << "Online: quick chat: " << what << std::endl;
}

bool IsPlayer(uint8_t player) { return player < netplay::kMaxPlayers; }
bool IsOther(uint8_t player) { return IsPlayer(player) && player != OnlineRoom::Self() && !OnlineRoom::Players()[player].empty(); }

void Show(uint8_t player, std::size_t phrase) {
    g_lines.push_back({player, OnlineRoom::Players()[player], Phrases()[phrase], Clock::now()});
    if (g_lines.size() > kMostShown) g_lines.pop_front();
}

std::string TooFast() { return Words("Wait a moment before you say more.", "Attendez un peu avant de continuer.", "Espera un momento antes de decir más."); }
std::string MuteLabel(uint8_t player) {
    return (g_muted[player] ? Words("Unmute ", "Ne plus masquer ", "Dejar de silenciar a ") : Words("Mute ", "Masquer ", "Silenciar a ")) + OnlineRoom::Players()[player];
}

// ---- drawing ----

// The color of the player's seat in the match. In the lobby, one for each place in the room.
uint32_t ColorOf(uint8_t player) {
    using FsMatchLines::Color;
    for (int seat = 0; seat < 4 && OnlineMatch::Playing(); ++seat)
        if (OnlineMatch::PlayerOf(seat) == player) return OnlineMatch::InMatch() ? FsMatchLines::SeatColor(seat) : FsMatchLines::kNeutral;
    constexpr std::array<uint32_t, netplay::kMaxPlayers> kPlaces = {Color(230, 80, 70), Color(60, 125, 235), Color(50, 165, 90), Color(225, 180, 30)};
    return IsPlayer(player) ? kPlaces[player] : FsMatchLines::kNeutral;
}

struct Area {
    ImVec2 min, size;
};
Area Picture() {
    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    float left = 0, top = 0, width = 1, height = 1;
    if (!aurora::window::get_picture_area(left, top, width, height)) left = top = 0, width = height = 1;
    return {{viewport->Pos.x + left * viewport->Size.x, viewport->Pos.y + top * viewport->Size.y}, {width * viewport->Size.x, height * viewport->Size.y}};
}

void DrawLines() {
    const auto now = Clock::now();
    while (!g_lines.empty() && now - g_lines.front().at > std::chrono::duration<float>(kSeconds)) g_lines.pop_front();
    constexpr float kLeft = 20, kBottom = 292, kWidest = 300;    // above the small map of the board
    float y = kBottom;
    for (auto line = g_lines.rbegin(); line != g_lines.rend(); ++line) {
        const float left = kSeconds - std::chrono::duration<float>(now - line->at).count();
        const FsMatchLines::Line plate{line->name, line->text, ColorOf(line->player)};
        y -= FsMatchLines::Height(plate, kWidest);
        FsMatchLines::Draw(*ImGui::GetBackgroundDrawList(), plate, kLeft, y, 0, kWidest, std::clamp(left / kFading, 0.0f, 1.0f));
        y -= FsMatchLines::kGap;
    }
}

// ImGui reads "##" in a button's name as a mark of its own.
std::string Label(std::string text) {
    std::ranges::replace(text, '#', '+');
    return text;
}

void DrawList(const Area& picture) {
    ImGui::SetNextWindowPos({picture.min.x + picture.size.x * 0.03f, picture.min.y + picture.size.y * 0.9f}, ImGuiCond_Always, {0, 1});
    ImGui::SetNextWindowBgAlpha(0.92f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("Quick chat", nullptr, kFlags)) {
        g_hasMouse = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const std::vector<std::string> phrases = Phrases();
        for (std::size_t i = 0; i < phrases.size(); ++i) {
            if (ImGui::Selectable((std::to_string((i + 1) % 10) + "  " + phrases[i]).c_str()) && Say(i)) g_open = false;
        }
        if (g_tooFast) ImGui::TextUnformatted(TooFast().c_str());
        bool first = true;
        for (uint8_t player = 0; player < netplay::kMaxPlayers; ++player) {
            if (!IsOther(player)) continue;
            if (std::exchange(first, false)) ImGui::Separator();
            ImGui::PushID(player);
            if (ImGui::Selectable(Label(MuteLabel(player)).c_str())) g_muted[player] = !g_muted[player];
            ImGui::PopID();
        }
    }
    ImGui::End();
}
} // namespace

// The number of a phrase is its place here, and the key that says it. All players of a room have the same version.
std::vector<std::string> Phrases() {
    return {
        Words("Hello!", "Bonjour !", "¡Hola!"),
        Words("Good luck!", "Bonne chance !", "¡Suerte!"),
        Words("Nice move!", "Bien joué !", "¡Buena jugada!"),
        Words("Nice roll!", "Beau lancer !", "¡Buena tirada!"),
        Words("Ouch!", "Aïe !", "¡Ay!"),
        Words("Thanks!", "Merci !", "¡Gracias!"),
        Words("Sorry!", "Désolé !", "¡Lo siento!"),
        Words("One moment, please.", "Un instant, s'il vous plaît.", "Un momento, por favor."),
        Words("Good game!", "Belle partie !", "¡Buena partida!"),
        Words("Play again?", "On en refait une ?", "¿Otra partida?"),
    };
}

bool Ready() { return OnlineRoom::Where() == OnlineRoom::State::Open && IsPlayer(OnlineRoom::Self()); }

void Toggle() {
    g_open = !g_open && Ready();
    g_tooFast = false;
    Trace(g_open ? "open" : "closed");
}

bool Say(std::size_t phrase) {
    if (!Ready() || phrase >= Phrases().size()) return false;
    const uint8_t self = OnlineRoom::Self();
    g_tooFast = !g_budgets[self].take();
    if (g_tooFast) {
        Trace("too fast");
        return false;
    }
    Trace("said " + std::to_string(phrase));
    OnlineRoom::SayPhrase(static_cast<uint8_t>(phrase));
    Show(self, phrase);
    return true;
}

bool Received(uint8_t player, uint8_t phrase) {
    if (!IsPlayer(player) || phrase >= Phrases().size()) return false;
    // A slow connection can bring several at once, so too many are only left out.
    if (!g_budgets[player].take() || g_muted[player] || !IsOther(player)) return true;
    Trace("phrase " + std::to_string(phrase) + " from " + std::to_string(player));
    Show(player, phrase);
    return true;
}

void PlayerLeft(uint8_t player) {
    if (!IsPlayer(player)) return;
    g_muted[player] = false;
    g_budgets[player] = {};
}

void Forget() {
    g_open = g_hasMouse = g_tooFast = false;
    g_lines.clear();
    g_muted.fill(false);
    g_budgets.fill({});
}

bool HandleEvent(const SDL_Event& event, bool letters) {
    if (event.type != SDL_EVENT_KEY_DOWN) return false;    // a key that was held before must still be let go
    const SDL_KeyboardEvent& key = event.key;
    if ((key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0) return false;
    if (key.scancode == kKey && !letters && Ready()) {
        if (!key.repeat) Toggle();
        return true;
    }
    if (!g_open) return false;
    if (key.scancode == SDL_SCANCODE_ESCAPE) {
        g_open = false;
        return true;
    }
    std::size_t phrase = Phrases().size();
    if (key.scancode >= SDL_SCANCODE_1 && key.scancode <= SDL_SCANCODE_0) phrase = key.scancode - SDL_SCANCODE_1;    // 0 comes after 9
    if (key.scancode >= SDL_SCANCODE_KP_1 && key.scancode <= SDL_SCANCODE_KP_0) phrase = key.scancode - SDL_SCANCODE_KP_1;
    if (phrase >= Phrases().size()) return false;
    if (!key.repeat && Say(phrase)) g_open = false;
    return true;
}

bool HasMouse() { return g_open && g_hasMouse; }

void Draw() {
    g_hasMouse = false;
    if (GameHold::Covered()) return;
    if (!Ready()) g_open = false;
    if (g_open) DrawList(Picture());
    else DrawLines();
}

std::string ScreenTitle() { return Words("Quick chat", "Chat rapide", "Chat rápido"); }

std::vector<Button> ScreenButtons() {
    std::vector<Button> all;
    if (!Ready()) {
        all.push_back({Words("The room is closed", "La salle est fermée", "La sala está cerrada"), "", {}});
        return all;
    }
    const std::vector<std::string> phrases = Phrases();
    for (std::size_t i = 0; i < phrases.size(); ++i) {
        all.push_back({phrases[i], Words("Everybody in the room sees it.", "Toute la salle le voit.", "Lo ve toda la sala."),
                       [i] { if (!Say(i)) FsGameMenu::Say(TooFast()); }});
    }
    for (uint8_t player = 0; player < netplay::kMaxPlayers; ++player) {
        if (!IsOther(player)) continue;
        all.push_back({MuteLabel(player), Words("Hides what they say, only for you.", "Masque ses phrases, pour vous seul.", "Oculta lo que dice, solo para ti."),
                       [player] { g_muted[player] = !g_muted[player]; FsGameMenu::Refresh(); }});
    }
    return all;
}

} // namespace QuickChat
