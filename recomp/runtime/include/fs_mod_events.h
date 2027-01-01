// What the game asks mods. One list, for loading them and for the mod editor.
#pragma once

#include <array>

namespace FsMods {

struct ModEvent {
    const char* name;
    const char* arguments; // as in "player, amount". The last one is what the game decided
    const char* about;     // when it is asked, and what may be answered
};

inline constexpr std::array kModEvents{
    // The match
    ModEvent{"turn_begins", "player, turn", "Once as each turn begins, before the roll. Nothing to answer: a place to change memory."},
    ModEvent{"audience_chose", "question, choice, votes", "The time to vote on game.ask is over. The choice is a number from 1, or the player who was chosen. Nothing to answer."},
    // Rules
    ModEvent{"can_collect_salary", "player, allowed", "A player reaches the bank: do they get a salary? True or false."},
    ModEvent{"salary", "player, amount", "What a salary is worth: 0 to 999999. A text after the number names its line on the pay screen."},
    ModEvent{"land", "player, square, card", "A player stopped on a square and is done there. Answer a venture card to play, 1 to 128, or 0 for none."},
    ModEvent{"start_cash", "player, amount", "Cash at the start of a match: 0 to 99999."},
    ModEvent{"can_win", "player, enough", "Does the player win on reaching the bank? True or false."},
    ModEvent{"goes_bankrupt", "player, yes", "A player in debt has nothing left to sell. False lets the rest go, and they play on without cash."},
    ModEvent{"dice", "player, kind, number", "A roll: 1 to 8. Its kind is \"move\" or \"prize\" (some venture cards)."},
    ModEvent{"shop_price", "square, price", "The price at a shop with an owner: 1 to 99999."},
    ModEvent{"commission", "player, payment, amount", "What each player gets when someone pays at a shop: 0 to 999999."},
    ModEvent{"dividend", "player, district, payment, amount", "The same for each player with stock in the shop's district: 0 to 999999."},
    ModEvent{"stock_limit", "player, district, number", "How much stock can be bought at once: 0 to 999."},
    // Buildings and districts
    ModEvent{"plot_price", "square, price", "What visitors pay at a building on a vacant plot, but not a three-star shop: -999999 to 999999. Below 0 the owner gets it."},
    ModEvent{"building_setting", "name, number", "How buildings are set up: \"three_star_shop_value\" or \"three_star_shop_price\", 1 to 9999."},
    ModEvent{"district_bonus", "name, shops, owned, percent", "What owning so many of a district's shops does to their \"price\", or to the most \"investment\": 0 to 10000 percent."},
    // Venture cards and arcade games
    ModEvent{"venture_card", "player, card", "A player picked a panel. Answer the card to play instead, 1 to 128."},
    ModEvent{"venture_cash", "player, card, amount", "What a venture card did to the player's cash: -999999 to 999999."},
    ModEvent{"arcade_prize", "player, name, amount", "A prize of an arcade game. The name is \"cash\", \"stocks\", \"suit_yourself_cards\" or \"shop_value_percent\"."},
    ModEvent{"arcade_setting", "player, name, number", "How an arcade game is made up, as it opens, such as \"memory_block_bowsers\" or \"round_the_blocks_sevens_percent\"."},
    // Computer players
    ModEvent{"cpu_character", "player, name", "Before a computer player's turn: the character to play like, such as \"yoshi\", or \"mii\" for a Mii's own way."},
    ModEvent{"cpu_habit", "player, name, number", "A habit of a computer player, such as \"stock_bought_at_once\" or \"rebuild_chance\"."},
    ModEvent{"cpu_buy_shop", "player, square, yes", "Does a computer player buy the free shop they landed on? True or false."},
    ModEvent{"cpu_buy_out", "player, square, yes", "Does it buy another player's shop for five times its value? True or false."},
    ModEvent{"cpu_buy_stock", "player, district, number", "How much stock it buys: 0 to 999."},
    ModEvent{"cpu_invest", "player, square, amount", "How much it invests in a shop: 0 to 999."},
    // Looks
    ModEvent{"look", "name, number", "How something moves: \"dice_straight\", 0 or 1, or \"dice_spin\", 0 to 2000."},
    ModEvent{"color", "name, color", "One of the 16 colors of players, such as \"navy\", as \"#274C92\"."},
    ModEvent{"character_color", "character, place, name", "The four colors, 1 to 4, that a character can get in a match, by name."},
    // Text, boards and menus
    ModEvent{"text", "id, text", "Each message of the game, as it starts and when mods change. Answer the new text, and keep commands such as <n>."},
    ModEvent{"board_target", "board, rules, target", "The target that the menus suggest for a board, 1 to 18, with \"standard\" or \"easy\" rules: 1000 to 999999."},
    ModEvent{"board_opponent", "board, rules, seat, name", "The character in a seat, 1 to 3, on a board in Tour mode."},
    ModEvent{"open_screen", "from, to", "A menu goes to another screen. Answer the screen to open, such as \"free_play_board\"."},
};

// The events in which mods may change what they keep for the match: those that the rules themselves lead to, once on each
// PC of an online match. The others are asked by menus too, and by computer players, who think on one PC only.
inline constexpr std::array kModMemoryEvents{"turn_begins", "audience_chose", "land", "venture_cash"};

} // namespace FsMods
