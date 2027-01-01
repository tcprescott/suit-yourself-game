// Checks what a board's settings and its squares make of each other.
#include <algorithm>
#include <string>

#include "boardfile/settings.h"
#include "cards.h"

namespace boardfile {

std::vector<Issue> checkSettings(const BoardSettings& settings, const std::vector<Board>& layouts) {
    std::vector<Issue> issues;
    const auto warn = [&](IssueCode code, int layout, int square, std::string message) {
        issues.push_back({Severity::Warning, code, layout, square, std::move(message)});
    };
    const std::string target = std::to_string(settings.targetAmount);
    // No original board comes near. Our own idea of what is too long, not a limit of the game.
    constexpr int kLongMatch = 100000;
    if (settings.targetAmount <= settings.initialCash) {
        warn(IssueCode::LowTarget, -1, -1,
             "The target of " + target + " is not above the starting cash of " + std::to_string(settings.initialCash) +
                 ", so the first player back at the bank can win.");
    } else if (settings.targetAmount > kLongMatch) {
        warn(IssueCode::HighTarget, -1, -1, "The target of " + target + " is very high. A match may never end.");
    }

    if (settings.rules == RuleSet::Easy && settings.ventureCards) {
        std::string cards;
        for (int card = 1; card <= 128; ++card)
            if ((*settings.ventureCards)[static_cast<std::size_t>(card - 1)] && cardNeedsDistricts(card))
                cards += (cards.empty() ? "" : ", ") + std::to_string(card);
        if (!cards.empty())
            warn(IssueCode::CardNeedsDistricts, -1, -1,
                 "These venture cards need districts, which Easy Rules don't have: " + cards + ". Suit Yourself leaves them out.");
    }

    // A card looks for a square that isn't there.
    const auto lacking = [](const Board& layout, int card) -> const char* {
        for (const SquareType type : squaresForCard(card))
            if (std::none_of(layout.squares.begin(), layout.squares.end(), [&](const Square& s) { return s.type == type; }))
                return squareTypeName(type);
        return nullptr;
    };
    for (std::size_t l = 0; l < layouts.size(); ++l) {
        const std::string where = layouts.size() > 1 ? "layout " + std::to_string(l + 1) : "the board";
        std::vector<bool> said(129);
        const auto look = [&](int card, int square, const std::string& start) {
            const char* missing = card < 1 || card > 128 || said[static_cast<std::size_t>(card)] ? nullptr : lacking(layouts[l], card);
            if (missing == nullptr) return;
            said[static_cast<std::size_t>(card)] = true;
            warn(IssueCode::CardNeedsSquare, static_cast<int>(l), square,
                 start + "enture card " + std::to_string(card) + " can stop the game, because " + where + " has no square of the type \"" +
                     missing + "\".");
        };
        const auto& squares = layouts[l].squares;
        for (std::size_t i = 0; i < squares.size(); ++i)
            if (squares[i].type == SquareType::Event)
                look(squares[i].param, static_cast<int>(i), "Square " + std::to_string(i) + " is an event square: v");
        if (settings.ventureCards)
            for (int card = 1; card <= 128; ++card)
                if ((*settings.ventureCards)[static_cast<std::size_t>(card - 1)]) look(card, -1, "V");
    }

    // An original background without the lift or Magmalice. One of the board's own may have it.
    const bool mario = settings.theme == Theme::Mario;
    const std::string needed = mario ? "bg001" : "bg104";
    const bool original = settings.background.size() == 5 && settings.background.compare(0, 2, "bg") == 0;
    if (original && settings.background != needed) {
        for (std::size_t l = 0; l < layouts.size(); ++l) {
            const auto& squares = layouts[l].squares;
            const auto lift = std::find_if(squares.begin(), squares.end(),
                                           [](const Square& s) { return s.type == SquareType::LiftStart; });
            if (lift == squares.end()) continue;
            warn(IssueCode::LiftBackground, static_cast<int>(l), static_cast<int>(lift - squares.begin()),
                 mario ? "Lift squares need the background bg001 (Yoshi's Island). The game leaves the board out without it."
                       : "Magmalice squares need the background bg104 (Mt. Magmageddon). The game leaves the board out without it.");
            break;
        }
    }
    return issues;
}

} // namespace boardfile
