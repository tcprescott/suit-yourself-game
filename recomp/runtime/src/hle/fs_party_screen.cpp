// The way in for phones, on the big screen: the QR code beside the four places on the screen "With friends", and in a
// match, when somebody asks for it with a key. All in the look of the game's own panels, hints and letters.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <imgui.h>
#include <string>

#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_match_lines.h"
#include "fs_match_log.h"
#include "fs_party.h"
#include "fs_party_join.h"
#include "fs_picture_text.h"
#include "fs_player_list.h"
#include "fs_privacy.h"
#include "party/qr.h"

namespace FsParty {
namespace {

constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);

const party::Qr& Code(const std::string& address) {
    static std::string made;
    static party::Qr qr;
    if (address != made) qr = party::makeQr(made = address);
    return qr;
}

void DrawCode(ImDrawList& list, const party::Qr& qr, ImVec2 at, float side) {
    if (qr.size == 0) return;
    // Whole pixels, so that every square is equally large and sharp.
    const float one = std::max(1.0f, std::floor(side / static_cast<float>(qr.size + 8))), all = one * static_cast<float>(qr.size + 8);
    at = {std::round(at.x + (side - all) / 2 + 4 * one), std::round(at.y + (side - all) / 2 + 4 * one)};
    for (int y = 0; y < qr.size; ++y)
        for (int x = 0, from = 0; x <= qr.size; ++x) {
            if (x < qr.size && qr.at(x, y)) continue;
            if (from < x) list.AddRectFilled({at.x + one * static_cast<float>(from), at.y + one * static_cast<float>(y)}, {at.x + one * static_cast<float>(x), at.y + one * static_cast<float>(y + 1)}, IM_COL32_BLACK);
            from = x + 1;
        }
}

std::string Short(const std::string& address) { return address.substr(address.find("//") == std::string::npos ? 0 : address.find("//") + 2); }

std::string ShutText() { return FsGameMenu::Words("New phones can't join now.", "Aucun nouveau téléphone ne peut entrer.", "Ahora no pueden entrar más móviles."); }
std::string WhyNoCode(const Room& room) {
    using FsGameMenu::Words;
    return !FsPrivacy::Accepted() ? Words("Phones need the online agreement. You can accept it in the Phones window (F10, Game).", "Les téléphones ont besoin de l'accord en ligne. Vous pouvez l'accepter dans la fenêtre Phones (F10, Game).",
                                          "Los móviles necesitan el acuerdo en línea. Puedes aceptarlo en la ventana Phones (F10, Game).")
         : room.shut              ? ShutText()
         : room.problem.empty()   ? Words("Connecting", "Connexion", "Conectando")
                                  : room.problem;
}

// The code on its white square, whose middle is at `x`, with whole pixels for each of its squares. In 480ths.
void DrawQr(ImDrawList& list, const Room& room, const FsPictureText::Area& picture, float x, float top, float side) {
    const party::Qr& code = Code(room.address + "/#" + room.code);
    const float all = static_cast<float>(code.size + 8), one = std::max(1.0f, std::floor(side * picture.unit / all));
    const ImVec2 center = picture.at(x - picture.halfWidth, top + side / 2), from(std::round(center.x - all * one / 2), std::round(center.y - all * one / 2));
    list.AddRectFilled(from, {from.x + all * one, from.y + all * one}, kWhite, 3 * picture.unit);
    DrawCode(list, code, from, all * one);
}

// Beside the places on the screen "With friends", which are rows of the game's panel. Menus are 640 wide, in the middle of
// a wider picture.
void DrawJoin(ImDrawList& list, const Room& room, const FsPictureText::Area& picture) {
    using FsGameMenu::Words;
    const auto across = [&](float x) { return picture.halfWidth + x; };
    const float width = FsPartyJoin::kAside - 14, left = across(-262), middle = left + width / 2;
    if (!room.code.empty() && !room.shut) {
        DrawQr(list, room, picture, middle, 131, 146);
        FsMatchLines::DrawPanel(list, left, 281, width, 71, FsMatchLines::kMenuPanel);
        FsMatchLines::DrawText(list, room.code, middle, 283, width - 12, 28);
        FsMatchLines::DrawText(list, Words("Scan with your phone, or open", "Scannez, ou ouvrez sur le téléphone", "Escanea con el móvil, o abre"), middle, 313, width - 12, 15);
        FsMatchLines::DrawText(list, Short(room.address), middle, 330, width - 12, 15);
    } else {
        FsMatchLines::DrawPanel(list, left, 131, width, 221, FsMatchLines::kMenuPanel);
        FsMatchLines::DrawText(list, WhyNoCode(room), middle, 190, width - 24, 18, 6);
    }
    for (size_t i = 0; i < room.places.size(); ++i)
        if (room.places[i].taken) FsMatchLines::DrawPhone(list, across(62), 240 - FsGameMenu::RowHeight(i, room.places.size(), FsPartyJoin::HasFeet()) - 8.2f, 11);
}

bool g_shows = false;    // during a match

std::string KeyName() {
    const FsInput::Hint hint = FsInput::HintFor(FsInput::kPhoneCode);
    return !hint.pad.empty() ? hint.pad : hint.key;
}

// The code in the game's own kind of panel. Everything in 480ths.
void DrawCodePanel(ImDrawList& list, const Room& room, const FsPictureText::Area& picture, float left, float top, float width, float side) {
    const float middle = left + width / 2;
    FsMatchLines::DrawPanel(list, left, top, width, side + 31);
    if (room.code.empty() || room.shut) {
        FsMatchLines::DrawText(list, WhyNoCode(room), middle, top + 20, width - 20, 16, 7);
        return;
    }
    DrawQr(list, room, picture, middle, top + 7, side);
    FsMatchLines::DrawText(list, FsGameMenu::Words("Code ", "Code ", "Código ") + room.code, middle, top + side + 10, width - 8);
}

// A line that goes away by itself.
std::string g_lineWho, g_line;
int g_linePlayer = -1;
std::chrono::steady_clock::time_point g_lineEnds;

// During a match: how many phones play, with the key for the code, and the code itself when somebody wants it.
void DrawMatch(ImDrawList& list, const Room& room, const FsPictureText::Area& picture) {
    const float width = 2 * picture.halfWidth, edge = width * 0.067f;
    // A small phone behind the name of everyone who plays with one.
    bool usual = false;    // whether the players are at their usual place, lower right
    for (int player = 0; player < 4; ++player) {
        const auto name = FsPlayerList::NameOf(player, width);
        if (!name) continue;
        usual |= name->middle > 240;
        const int phones = PhonesOf(player);
        if (phones == 0) continue;
        const float wide = std::min(FsMatchLines::Width(MatchLog::PlayerName(player), name->size) * 1.03f, name->widest);
        FsMatchLines::DrawPhone(list, name->left + wide + 11, name->middle - 6.7f, 8.5f);
        if (phones > 1) FsMatchLines::DrawText(list, std::to_string(phones), name->left + wide + 26, name->middle - 7.5f, 12, 13);    // a team
    }
    if (!g_line.empty() && std::chrono::steady_clock::now() < g_lineEnds)
        FsMatchLines::Draw(list, {g_lineWho, g_line, g_linePlayer < 0 ? FsMatchLines::kNeutral : FsMatchLines::SeatColor(g_linePlayer)}, width / 2, 24, 0.5f, width - 60);
    // Tables of stocks and standings fill the picture instead, and need the small map's place too.
    if (!usual || !FsPartyJoin::WithFriends()) return;
    FsMatchLines::DrawPhones(list, -1, KeyName(), g_shows ? FsGameMenu::Words("Hide QR code", "Masquer le QR", "Ocultar el QR") : FsGameMenu::Words("QR code", "Code QR", "Código QR"), width - edge, 421);
    if (g_shows) DrawCodePanel(list, room, picture, edge, 270, 178, 116);    // over the board's small map
}

} // namespace

bool ShowsCode() { return g_shows; }
void ShowCode(bool shows) { g_shows = shows; }
void ShowLine(const std::string& who, const std::string& what, int player) {
    g_linePlayer = player;
    g_lineWho = who;
    g_line = what;
    g_lineEnds = std::chrono::steady_clock::now() + std::chrono::seconds(6);
}

void BetweenFrames() {
    if (On() || FsPartyJoin::IsOpen()) FsPictureText::NeedFont();
}

void Draw() {
    const bool joining = FsPartyJoin::IsOpen();
    if (!joining && !On()) return;
    const auto picture = FsPictureText::Picture();
    if (!picture) return;
    const Room room = Look();
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    if (joining) { if (!FsGameMenu::Speaks()) DrawJoin(list, room, *picture); }
    else if (room.match && !room.arcade) DrawMatch(list, room, *picture);
}

} // namespace FsParty
