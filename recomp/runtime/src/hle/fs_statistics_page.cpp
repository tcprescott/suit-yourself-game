// Like the board browser (fs_board_browser.cpp), this is one of our screens in the game's menus with a single empty button
// below the picture, so the title bar, the help line and Back are the game's. The table looks like the one of its records.
//
// Names of boards and players may come from strangers. They are only drawn, never put in the game's own texts.
#include "fs_statistics_page.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fs_game_menu_parts.h"
#include "fs_input.h"
#include "fs_match_log.h"
#include "fs_panel_art.h"
#include "fs_statistics_match.h"
#include "memory.h"

namespace FsStatisticsPage {
using namespace FsGameMenu;
using namespace FsGameMenu::parts;
using FsPanelArt::Box;
using FsStatistics::Match;
namespace StatisticsPage {    // named, because the runtime's files are compiled together

enum Tab { kOverview, kBoards, kOpponents, kDice, kMatches, kTabs };

struct Column { std::string title; float width; };
struct Cell {
    std::string text;
    bool gold = false;    // an amount, with the game's G after it
};
struct Table {
    std::vector<Column> columns;
    std::vector<std::vector<Cell>> rows;
    std::vector<std::string> notes;    // below the rows
    std::string help;
    int lit = -1;                      // the row of the player in a match
};

int g_screen = 0;             // frames in which it still counts as open: it doesn't run in every one
int g_tab = kOverview;
int g_row = 0, g_first = 0;   // the selected match, and the first line in view
int g_opened = -1;            // the match whose standings are shown
int g_pointed = -1;           // the tab under the mouse
std::vector<Match> g_matches; // the latest first
Table g_table;
constexpr int kRows = 7;

// ---- words and numbers ----

char Separator() { return Words("e", "f", "s")[0]; }    // the language, for what depends on it
std::string Amount(int number) {
    std::string text = std::to_string(number);
    const char* mark = Separator() == 'e' ? "," : Separator() == 'f' ? " " : ".";
    for (int at = static_cast<int>(text.size()) - 3; at > (number < 0 ? 1 : 0); at -= 3) text.insert(static_cast<size_t>(at), mark);
    return text;
}
std::string Decimal(double number, int digits = 1) {
    char text[32];
    std::snprintf(text, sizeof text, "%.*f", digits, number);
    std::string out = text;
    if (Separator() != 'e') std::ranges::replace(out, '.', ',');
    return out;
}
std::string Percent(double part, double all) { return all <= 0 ? "-" : Decimal(part * 100 / all) + (Separator() == 'e' ? "%" : " %"); }
std::string Hours(int seconds) {
    if (seconds < 0) return "-";
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d", seconds / 3600, seconds / 60 % 60);
    return text;
}
std::string Date(std::int64_t time) {
    const auto seconds = static_cast<std::time_t>(time);
    const std::tm* day = std::localtime(&seconds);
    if (day == nullptr) return "-";
    const std::string year = std::to_string(day->tm_year + 1900), month = std::to_string(day->tm_mon + 1), number = std::to_string(day->tm_mday);
    return Separator() == 'e' ? month + "/" + number + "/" + year : number + "/" + month + "/" + year;
}
std::string Place(int place) {
    static constexpr std::array<const char*, 4> kEnglish = {"1st", "2nd", "3rd", "4th"}, kFrench = {"1er", "2e", "3e", "4e"}, kSpanish = {"1.º", "2.º", "3.º", "4.º"};
    const auto at = static_cast<size_t>(std::clamp(place, 0, 3));
    return Words(kEnglish[at], kFrench[at], kSpanish[at]);
}
// One of the game's own boards has its name in the language that is used now.
std::string BoardName(const std::string& key, const std::string& name) {
    int map = 0;
    const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), map);
    const std::string now = error == std::errc{} && end == key.data() + key.size() ? MatchLog::NameOfBoard(map) : std::string();
    return now.empty() ? name : now;
}
std::string TabName(int tab) {
    switch (tab) {
    case kBoards: return Words("Boards", "Cartes", "Tableros");
    case kOpponents: return Words("Opponents", "Adversaires", "Rivales");
    case kDice: return Words("Dice", "Dés", "Dados");
    case kMatches: return Words("Matches", "Parties", "Partidas");
    default: return Words("Overview", "Aperçu", "Resumen");
    }
}
std::string NetWorth() { return Words("Net Worth", "Biens", "Bienes"); }

// ---- the five pages, and a match ----

Table OverviewTable() {
    const FsStatistics::Overview sum = FsStatistics::Sum({g_matches.rbegin(), g_matches.rend()});
    Table table;
    table.help = Words("Your finished matches since ", "Vos parties terminées depuis le ", "Tus partidas terminadas desde el ") + Date(g_matches.back().time) + ".";
    table.columns = {{Words("Record", "Record", "Récord"), 330}, {Words("Result", "Résultat", "Resultado"), 182}};
    const std::string rounds = sum.quickest == 0 ? "-" : Amount(sum.quickest) + (sum.quickest == 1 ? Words(" turn", " tour", " turno") : Words(" turns", " tours", " turnos"));
    table.rows = {{{Words("Matches Played", "Parties jouées", "Partidas jugadas")}, {Amount(sum.matches)}},
                  {{Words("Victories", "Victoires", "Victorias")}, {Amount(sum.victories) + "  (" + Percent(sum.victories, sum.matches) + ")"}},
                  {{Words("Longest Winning Streak", "Plus longue série de victoires", "Mayor racha de victorias")}, {Amount(sum.streak)}},
                  {{Words("Average Place", "Place moyenne", "Puesto medio")}, {Decimal(sum.place)}},
                  {{Words("Highest Net Worth", "Biens les plus élevés", "Mayores bienes")}, {Amount(sum.worth), true}},
                  {{Words("Quickest Victory", "Victoire la plus rapide", "Victoria más rápida")}, {rounds}},
                  {{Words("Average Match (hours)", "Durée moyenne (heures)", "Duración media (horas)")}, {Hours(sum.seconds)}}};
    return table;
}

Table BoardsTable() {
    Table table;
    table.help = Words("How you have done on each board.", "Vos résultats sur chaque carte.", "Tus resultados en cada tablero.");
    table.columns = {{Words("Board", "Carte", "Tablero"), 222}, {Words("Games", "Parties", "Partidas"), 80}, {Words("Victories", "Victoires", "Victorias"), 80},
                     {Words("Best Net Worth", "Meilleurs biens", "Mejores bienes"), 130}};
    for (const FsStatistics::Board& board : FsStatistics::Boards({g_matches.rbegin(), g_matches.rend()}))
        table.rows.push_back({{BoardName(board.key, board.name)}, {Amount(board.matches)}, {Amount(board.victories)}, {Amount(board.worth), true}});
    return table;
}

Table OpponentsTable() {
    Table table;
    table.help = Words("\"With friends\" and online matches aren't counted yet.", "« Avec des amis » et en ligne : pas encore comptés.", "\"Con amigos\" y en línea aún no se cuentan.");
    table.columns = {{Words("Opponent", "Adversaire", "Rival"), 222}, {Words("Games", "Parties", "Partidas"), 90}, {Words("You Ahead", "Vous devant", "Tú delante"), 100},
                     {Words("They Ahead", "Eux devant", "Rival delante"), 100}};
    for (const FsStatistics::Opponent& opponent : FsStatistics::Opponents({g_matches.rbegin(), g_matches.rend()}))
        table.rows.push_back({{opponent.name}, {Amount(opponent.matches)}, {Amount(opponent.behind)}, {Amount(opponent.ahead)}});
    return table;
}

Table DiceTable() {
    const FsStatistics::Dice dice = FsStatistics::OwnDice(g_matches);
    Table table;
    table.help = Words("Rolls: ", "Lancers : ", "Tiradas: ") + Amount(dice.rolls);
    if (dice.rolls > 0) table.help += Words(". Average: ", ". Moyenne : ", ". Media: ") + Decimal(dice.average, 2) + Words(". A fair die: ", ". Un dé équitable : ", ". Un dado normal: ") + Decimal(dice.fairAverage, 2);
    table.columns = {{Words("Number", "Nombre", "Número"), 128}, {Words("Times", "Fois", "Veces"), 128}, {Words("Share", "Part", "Porcentaje"), 128}, {Words("Fair Share", "Part normale", "Normal"), 128}};
    for (size_t i = 0; i < dice.faces.size(); ++i)
        table.rows.push_back({{std::to_string(i + 1)}, {Amount(dice.faces[i].times)}, {Percent(dice.faces[i].times, dice.rolls)}, {Percent(dice.faces[i].fair, dice.rolls)}});
    return table;
}

Table MatchesTable() {
    Table table;
    table.help = Words("Choose a match to see its standings and dice.", "Choisissez une partie pour voir son classement et ses dés.", "Elige una partida para ver su clasificación y sus dados.");
    table.columns = {{Words("Date", "Date", "Fecha"), 104}, {Words("Board", "Carte", "Tablero"), 194}, {Words("Place", "Place", "Puesto"), 82}, {NetWorth(), 132}};
    for (const Match& match : g_matches)
        table.rows.push_back({{Date(match.time)}, {BoardName(match.board, match.boardName)}, {Place(match.own)}, {Amount(match.players[static_cast<size_t>(match.own)].worth), true}});
    return table;
}

Table MatchTable(const Match& match) {
    constexpr int kMostFaces = 8;    // the last column has the larger numbers too
    const int faces = std::min(match.die, kMostFaces);
    constexpr float kPlace = 50, kName = 120, kWorth = 92, kAverage = 66, kAll = 512;
    Table table;
    table.help = Date(match.time) + Words(": the standings and everyone's dice.", " : le classement et les dés de chacun.", ": la clasificación y los dados de todos.");
    table.columns = {{Words("Place", "Place", "Puesto"), kPlace}, {Words("Player", "Joueur", "Jugador"), kName}, {NetWorth(), kWorth}};
    for (int face = 1; face <= faces; ++face)
        table.columns.push_back({std::to_string(face) + (face == faces && faces < match.die ? "+" : ""), (kAll - kPlace - kName - kWorth - kAverage) / static_cast<float>(faces)});
    table.columns.push_back({Words("Average", "Moyenne", "Media"), kAverage});
    for (size_t i = 0; i < match.players.size(); ++i) {
        const FsStatistics::Player& player = match.players[i];
        std::vector<Cell> row = {{Place(static_cast<int>(i))}, {player.name}, {Amount(player.worth), true}};
        std::vector<int> counts(static_cast<size_t>(faces));
        for (size_t face = 0; face < player.rolls.size(); ++face) counts[std::min(face, counts.size() - 1)] += player.rolls[face];
        for (const int count : counts) row.push_back({std::to_string(count)});
        row.push_back({FsStatistics::Rolls(player) == 0 ? "-" : Decimal(FsStatistics::Average(player))});
        table.rows.push_back(std::move(row));
    }
    table.lit = match.own;
    std::string facts = BoardName(match.board, match.boardName) + ", " + (match.easy ? Words("Easy Rules", "Règles faciles", "Reglas fáciles") : Words("Standard Rules", "Règles standard", "Reglas normales")) +
                        Words(", target ", ", objectif ", ", objetivo ") + Amount(match.target) + " G";
    table.notes.push_back(std::move(facts));
    std::string length = Words("Turns: ", "Tours : ", "Turnos: ") + Amount(match.rounds);
    if (match.seconds >= 0) length += Words(". Time (hours): ", ". Durée (heures) : ", ". Duración (horas): ") + Hours(match.seconds);
    table.notes.push_back(std::move(length));
    if (!match.allRolls) table.notes.push_back(Words("The first dice rolls of this match are missing.", "Les premiers lancers de cette partie manquent.", "Faltan las primeras tiradas de esta partida."));
    return table;
}

// ---- what is shown ----

int Lines() { return static_cast<int>(g_table.rows.size()); }
void ScrollTo(int first) { g_first = std::clamp(first, 0, std::max(0, Lines() - kRows)); }

void Make() {
    if (g_matches.empty()) {
        g_table = {};
        g_table.help = Words("There are no finished matches yet.", "Aucune partie terminée pour l'instant.", "Aún no hay partidas terminadas.");
    } else if (g_opened >= 0) {
        g_table = MatchTable(g_matches[static_cast<size_t>(g_opened)]);
    } else {
        switch (g_tab) {
        case kBoards: g_table = BoardsTable(); break;
        case kOpponents: g_table = OpponentsTable(); break;
        case kDice: g_table = DiceTable(); break;
        case kMatches: g_table = MatchesTable(); break;
        default: g_table = OverviewTable(); break;
        }
    }
    Refresh();    // the help line
}

void Select(int row) {
    g_row = std::clamp(row, 0, std::max(0, static_cast<int>(g_matches.size()) - 1));
    ScrollTo(std::clamp(g_first, g_row - kRows + 1, g_row));
}
void Show(int tab) {
    g_tab = (tab + kTabs) % kTabs;
    g_opened = -1;
    g_row = g_first = 0;
    Make();
}
void OpenMatch(int match) {
    if (match < 0 || match >= static_cast<int>(g_matches.size())) return;
    g_row = g_opened = match;
    g_first = 0;
    Make();
}
void CloseMatch() {
    g_opened = -1;
    Make();
    g_first = g_row;    // as far down as the list goes
    Select(g_row);
}
bool Picks() { return g_tab == kMatches && g_opened < 0 && !g_matches.empty(); }

// ---- where everything is, in the units of fs_panel_art.h. "Next tab" begins at 384, so the panel ends before it ----

constexpr Box kPanel{-267, 148, 267, 377}, kHead{-256, 156, 256, 181}, kBody{-256, 185, 256, 368}, kBar{258, 186, 263.5f, 367};
constexpr float kRowNext = 26;
Box TabBox(int tab) {
    constexpr float kWidth = 99, kNext = 106, kLeft = -261.5f;
    const float left = kLeft + kNext * static_cast<float>(tab);
    return {left, 118, left + kWidth, 143};
}
Box RowBox(int line) {
    const float top = kBody.top + 0.5f + kRowNext * static_cast<float>(line);
    return {kBody.left, top, kBody.right, top + kRowNext};
}

// ---- what the player does ----

void Press(uint32_t pressed) {
    const bool up = (pressed & kUp) != 0, down = (pressed & kDown) != 0;
    if ((pressed & kNext) != 0) return Show(g_tab + 1);
    if ((pressed & kPrevious) != 0) return Show(g_tab - 1);
    if (g_opened >= 0) {    // the match before or after
        if (up) OpenMatch(g_opened - 1);
        else if (down) OpenMatch(g_opened + 1);
        return;
    }
    if ((pressed & kRight) != 0) return Show(g_tab + 1);
    if ((pressed & kLeft) != 0) return Show(g_tab - 1);
    if (!Picks()) return ScrollTo(g_first + (down ? 1 : up ? -1 : 0));
    if (up) Select(g_row - 1);
    else if (down) Select(g_row + 1);
    else if ((pressed & kOk) != 0) OpenMatch(g_row);
}

void Point(float x, float y, bool click) {
    for (int tab = 0; tab < kTabs; ++tab)
        if (TabBox(tab).has(x, y)) {
            g_pointed = tab;
            if (click) Show(tab);
            return;
        }
    if (click && g_opened < 0 && Lines() > kRows && x >= kBar.left - 3 && x < kBar.right + 3 && y >= kBar.top && y < kBar.bottom) {
        ScrollTo(static_cast<int>((y - kBar.top) / kBar.height() * static_cast<float>(Lines())) - kRows / 2);
        if (Picks()) g_row = std::clamp(g_row, g_first, g_first + kRows - 1);
        return;
    }
    if (!Picks()) return;
    for (int line = 0; line < kRows && g_first + line < Lines(); ++line)
        if (RowBox(line).has(x, y)) {
            g_row = g_first + line;
            if (click) OpenMatch(g_row);
            return;
        }
}

// ---- the picture ----

// White with a dark edge, as in the game's titles.
void WriteTitle(ImDrawList& list, const FsPictureText::Area& p, float x, float y, float size, const std::string& text, float most) {
    const float u = p.unit, edge = 1.3f * u;
    const ImVec2 at = p.at(x, y);
    for (const auto [dx, dy] : {std::pair{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}, {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}})
        FsPictureText::Write(list, {at.x + dx * edge, at.y + dy * edge}, size * u, IM_COL32(12, 16, 32, 255), text, most * u, FsPictureText::Side::Middle, 0.3f * u);
    FsPictureText::Write(list, at, size * u, FsPanelArt::kWhite, text, most * u, FsPictureText::Side::Middle, 0.3f * u);
}

// Cut off where it would become too small to read.
std::string Shorter(const std::string& text, float size, float most) {
    constexpr float kSmallest = 0.72f;
    std::string out = text;
    for (size_t length = text.size(); length > 0 && FsPictureText::Width(size * kSmallest, out) > most;) {
        do --length; while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80);
        out = text.substr(0, length) + "...";
    }
    return out;
}

void DrawCell(ImDrawList& list, const FsPictureText::Area& p, const Cell& cell, float left, float width, float top, ImU32 colour, bool selected) {
    using FsPictureText::Side;
    constexpr float kSize = 16, kCoin = 13, kGap = 4, kEdge = 5;
    const float u = p.unit, middle = left + width / 2, y = top + kRowNext / 2 - kSize * 0.56f;
    if (!cell.gold) {
        FsPictureText::Write(list, p.at(middle, y), kSize * u, colour, Shorter(cell.text, kSize * u, (width - 2 * kEdge) * u), (width - 2 * kEdge) * u, Side::Middle, 0.2f * u);
        return;
    }
    const float coin = FsPictureText::Width(kCoin * u, "G") / u, most = width - 2 * kEdge - coin - kGap;
    const float number = std::min(most, FsPictureText::Width(kSize * u, cell.text) / u), from = middle - (number + kGap + coin) / 2;
    FsPictureText::Write(list, p.at(from, y), kSize * u, colour, cell.text, most * u, Side::Left, 0.2f * u);
    FsPictureText::Write(list, p.at(from + number + kGap, top + kRowNext / 2 - kCoin * 0.52f), kCoin * u, selected ? FsPanelArt::kWhite : IM_COL32(255, 200, 60, 255), "G", 40 * u, Side::Left, 0.8f * u);
}

void DrawPage(ImDrawList& list, const FsPictureText::Area& p) {
    const float u = p.unit;
    for (int tab = 0; tab < kTabs; ++tab) {
        const Box box = TabBox(tab);
        FsPanelArt::Go(list, p, box, TabName(tab), "", tab == g_tab);
        if (tab == g_pointed && tab != g_tab) list.AddRect(p.at(box.left - 2, box.top - 2), p.at(box.right + 2, box.bottom + 2), IM_COL32(255, 255, 255, 235), 2 * u, 0, 1.8f * u);
    }
    // The frame, the head and the dark table, as in the game's records.
    const ImVec2 from = p.at(kPanel.left, kPanel.top), to = p.at(kPanel.right, kPanel.bottom);
    list.AddRectFilled({from.x + u, from.y + 4 * u}, {to.x + u, to.y + 4 * u}, IM_COL32(10, 16, 40, 100), 4 * u);
    list.AddRectFilled(from, to, IM_COL32(58, 160, 172, 255), 4 * u);
    list.AddRectFilled(from, {to.x, to.y - 5 * u}, IM_COL32(136, 224, 216, 255), 4 * u);
    list.AddRectFilled({from.x + 5 * u, from.y + 5 * u}, {to.x - 5 * u, to.y - 5 * u}, IM_COL32(94, 200, 196, 255), 2 * u);
    list.AddRectFilled(p.at(kBody.left, kBody.top), p.at(kBody.right, kBody.bottom), IM_COL32(14, 14, 40, 255), 3 * u);
    if (g_matches.empty()) {
        FsPictureText::WriteLines(list, p.at(0, (kBody.top + kBody.bottom) / 2), 17 * u, FsPanelArt::kWhite,
                                  Words("Finish a match, and it shows up here. \"With friends\" and online matches aren't counted yet. Matches from before this page existed can't be added.",
                                        "Terminez une partie et elle apparaîtra ici. Les parties « Avec des amis » et en ligne ne sont pas encore comptées. Les parties jouées avant l'arrivée de cette page ne peuvent pas être ajoutées.",
                                        "Termina una partida y aparecerá aquí. Las partidas \"Con amigos\" y en línea aún no se cuentan. Las partidas de antes de que existiera esta página no se pueden añadir."),
                                  420 * u, 0.2f * u);
        return;
    }
    list.AddRectFilledMultiColor(p.at(kHead.left, kHead.top), p.at(kHead.right, kHead.bottom), IM_COL32(96, 146, 166, 255), IM_COL32(96, 146, 166, 255), IM_COL32(132, 180, 192, 255), IM_COL32(132, 180, 192, 255));
    list.AddRect(p.at(kHead.left, kHead.top), p.at(kHead.right, kHead.bottom), IM_COL32(236, 250, 250, 255), 2 * u, 0, 1.6f * u);

    const int shown = std::min(kRows, Lines() - g_first);
    if (Picks()) {
        const Box box = RowBox(g_row - g_first);    // it is always in view
        list.AddRectFilledMultiColor(p.at(box.left, box.top), p.at(box.right, box.bottom), IM_COL32(255, 176, 84, 255), IM_COL32(255, 176, 84, 255), IM_COL32(231, 112, 52, 255), IM_COL32(231, 112, 52, 255));
    }
    const float bottom = g_opened >= 0 ? RowBox(shown).top : kBody.bottom;
    float left = kHead.left;
    for (size_t column = 0; column < g_table.columns.size(); ++column) {
        const auto& [title, width] = g_table.columns[column];
        WriteTitle(list, p, left + width / 2, (kHead.top + kHead.bottom) / 2 - 8.4f, 15, title, width - 8);
        for (int line = 0; line < shown; ++line) {
            const auto row = static_cast<size_t>(g_first + line);
            DrawCell(list, p, g_table.rows[row][column], left, width, RowBox(line).top, static_cast<int>(row) == g_table.lit ? IM_COL32(255, 226, 120, 255) : FsPanelArt::kWhite,
                     Picks() && static_cast<int>(row) == g_row);
        }
        left += width;
        if (column + 1 < g_table.columns.size()) {
            list.AddLine(p.at(left, kHead.top + 1), p.at(left, kHead.bottom - 1), IM_COL32(70, 140, 150, 255), 1.3f * u);
            list.AddLine(p.at(left, kBody.top + 1), p.at(left, bottom), IM_COL32(62, 142, 150, 255), 1.3f * u);
        }
    }
    if (!g_table.notes.empty()) {
        list.AddLine(p.at(kBody.left + 1, bottom), p.at(kBody.right - 1, bottom), IM_COL32(62, 142, 150, 255), 1.3f * u);
        for (size_t i = 0; i < g_table.notes.size(); ++i)
            FsPictureText::Write(list, p.at(kBody.left + 12, bottom + 8 + 21 * static_cast<float>(i)), 14 * u, FsPanelArt::kWhite, g_table.notes[i], (kBody.width() - 24) * u, FsPictureText::Side::Left, 0.15f * u);
    }
    FsPanelArt::ScrollBar(list, p, kBar, static_cast<size_t>(g_first), kRows, g_table.rows.size());
}

const FsGameMenu::Screen& Pages() {
    static const FsGameMenu::Screen screen{
        .title = [] { return Words("More records", "Plus de records", "Más récords"); },
        .buttons = [] { return std::vector<Button>{{"", g_table.help, {}}}; },
        .parent = &Records(),
        .each = [] { g_screen = 4; },
        .lower = 1000,
        .tabs = [] { return std::vector<const FsGameMenu::Screen*>{}; },    // we have the tabs, and the game's line at the bottom names their key
        .heading = [] { return Words("More records", "Plus de records", "Más récords"); }};
    return screen;
}

// What the game's own two buttons do: the next screen shows the records by these rules.
void OpenRules(uint32_t rules) {
    constexpr uint32_t kRecordRules = 0x8081CA80u - 0x6780u, kRecords = 0x13;    // of Game::GameSequenceDataAdapter
    Memory::Write32(kRecordRules, rules);
    Leave(kRecords, true);
}
} // namespace StatisticsPage
using namespace StatisticsPage;

const FsGameMenu::Screen& Records() {
    static const FsGameMenu::Screen screen{
        .title = [] { return Words("Statistics", "Statistiques", "Estadísticas"); },
        .buttons = [] {
            constexpr uint32_t kPlayerDetails = 0x16;
            return std::vector<Button>{
                {Words("Easy rules", "Règles faciles", "Reglas fáciles"), "", [] { OpenRules(0); }},
                {Words("Standard rules", "Règles standard", "Reglas normales"), "", [] { OpenRules(1); }},
                {Words("Player details", "Détails du joueur", "Detalles de jugador"), "", [] { Leave(kPlayerDetails, true); }},
                {Words("More records", "Plus de records", "Más récords"), "", [] {
                     g_matches = FsStatistics::OfThisSave();
                     std::ranges::reverse(g_matches);
                     Show(kOverview);
                     Open(Pages());
                 }}};
        },
        .back = [] { Leave(kCollection, false); }};
    return screen;
}

void TakeButtons(uint32_t& hold, uint32_t& other) {
    static uint32_t before = 0, swallowed = 0;
    static int frames = 0;
    const uint32_t now = hold | other;
    swallowed &= now;
    if (g_screen > 0) --g_screen;
    if (g_screen == 0) {
        // What was pressed for these pages isn't for the game below, also when they have closed meanwhile.
        hold &= ~swallowed;
        other &= ~swallowed;
        before = now;
        return;
    }
    constexpr int kFirst = 18, kThen = 5;    // frames until a button that is held counts again, as in the other screens
    frames = now != 0 && now == before ? frames + 1 : 0;
    const bool again = frames >= kFirst && (frames - kFirst) % kThen == 0;
    const uint32_t pressed = ((now & ~before) | (again ? now & (kUp | kDown) : 0)) & ~swallowed;
    if ((pressed & kCancel) != 0 && g_opened >= 0) {
        swallowed |= kCancel;
        CloseMatch();
    } else if (pressed != 0 && (pressed & kCancel) == 0) {
        Press(pressed);
    }

    if (const int wheel = FsInput::TakeWheel(); wheel != 0 && g_opened < 0) {
        ScrollTo(g_first - wheel);
        if (Picks()) g_row = std::clamp(g_row, g_first, g_first + kRows - 1);
    }
    g_pointed = -1;
    const FsInput::Pointer pointer = FsInput::GetPointer();
    if (const auto picture = FsPictureText::Picture(); picture && pointer.inside) {
        static float lastX = 0, lastY = 0;
        const float x = pointer.x * picture->halfWidth, y = (pointer.y + 1) * 240;
        const bool on = y >= TabBox(0).top && y < kPanel.bottom && x >= kPanel.left && x < kPanel.right, moved = x != lastX || y != lastY;
        lastX = x;
        lastY = y;
        FsInput::SetOver(FsInput::Over::Nothing);    // a click beside everything isn't an OK either
        if (on) {
            const bool click = FsInput::TakeClick();
            // A mouse that only lies there doesn't take the selection from the keys.
            if (click || moved) Point(x, y, click);
            else for (int tab = 0; tab < kTabs; ++tab) if (TabBox(tab).has(x, y)) g_pointed = tab;
        }
    }
    hold &= kCancel & ~swallowed;
    other &= kCancel & ~swallowed;
    swallowed |= now & ~kCancel;
    before = now;
}

void BetweenFrames() {
    if (g_screen > 0) FsPictureText::NeedFont();
}

void Draw() {
    if (g_screen == 0) return;
    if (const auto picture = FsPictureText::Picture()) DrawPage(*ImGui::GetBackgroundDrawList(), *picture);
}

} // namespace FsStatisticsPage
