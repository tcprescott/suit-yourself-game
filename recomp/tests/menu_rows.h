// The rows of a panel, for tests without the game. In the game they are in fs_game_menu_panel.cpp.
#pragma once
#include "fs_game_menu.h"
#include "fs_game_menu_parts.h"

namespace FsGameMenu {
Field* parts::g_typing = nullptr;
Button Choice(std::string label, std::string help, std::vector<std::string> choices, int at, std::function<void(int)> pick) {
    return {std::move(label), std::move(help), {}, {}, {Row::Kind::Choices, std::move(choices), at, std::move(pick)}};
}
Button Link(std::string label, std::string help, std::string value, std::function<void()> chosen) {
    return {std::move(label), std::move(help), std::move(chosen), {}, {Row::Kind::Link, {std::move(value)}}};
}
Button Info(std::string label, std::string help, std::string value, std::function<void()> chosen) {
    return {std::move(label), std::move(help), std::move(chosen), {}, {Row::Kind::Text, {std::move(value)}}};
}
Button Typed(std::string label, std::string help, std::string value, Field& field) {
    return {std::move(label), std::move(help), [&field] { parts::g_typing = &field; }, {}, {Row::Kind::Text, {std::move(value)}, 0, {}, false, &field}};
}
} // namespace FsGameMenu
