// What a link to a room says: suit-yourself://join/ABC234 from the page that an invitation leads to, or that page's own address,
// https://suit-yourself.synack.live/join#ABC234. Links come from strangers, so nothing of one is kept but a room's code or its
// ID in the public list. See recomp/docs/invitations.md.
#pragma once

#include <algorithm>
#include <string>
#include <string_view>

namespace FsInvitation {

constexpr std::string_view kScheme = "suit-yourself:", kPage = "https://suit-yourself.synack.live/join#";
constexpr std::size_t kLongest = 200;    // far more than any link of ours

struct Link {
    enum class Kind {
        None,       // not a link of ours, or one that says nothing: the game just comes to the front
        Room,       // `room` is where to
        Damaged,    // to a room, but without one that can exist
        Newer       // something that this version doesn't know
    } kind = Kind::None;
    std::string room;
    bool listed = false;    // `room` is an ID of the public list instead of a code
};

// The letters of a room's code, in capitals, or nothing if a code can't have them. People may have added spaces and dashes.
inline std::string ReadRoom(std::string_view text) {
    constexpr std::string_view kLetters = "23456789ABCDEFGHJKMNPQRSTVWXYZ";    // netplay::kCodeAlphabet
    std::string room;
    for (char c : text) {
        if (c == '-' || c == ' ') continue;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (kLetters.find(c) == std::string_view::npos) return {};
        room += c;
    }
    return room.size() == 6 || room.size() == 12 ? room : std::string();
}

inline Link Read(std::string_view text) {
    while (!text.empty() && static_cast<unsigned char>(text.back()) <= ' ') text.remove_suffix(1);
    if (text.size() > kLongest) return {};
    std::string_view word, rest;
    const auto lower = [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a) == b; };    // browsers may change the case
    const auto begins = [&](std::string_view with) { return text.size() >= with.size() && std::equal(with.begin(), with.end(), text.begin(), [&](char b, char a) { return lower(a, b); }); };
    if (begins(kPage)) {
        word = "join";
        rest = text.substr(kPage.size());
    } else if (begins(kScheme)) {
        text.remove_prefix(kScheme.size());
        while (!text.empty() && text.front() == '/') text.remove_prefix(1);
        if (text.empty()) return {};
        const std::size_t end = std::min(text.find('/'), text.size());
        word = text.substr(0, end);
        rest = text.substr(std::min(end + 1, text.size()));
        if (!rest.empty() && rest.back() == '/') rest.remove_suffix(1);
    } else {
        return {};
    }
    if (word.size() != 4 || !std::equal(word.begin(), word.end(), "join", lower)) return {Link::Kind::Newer, {}, false};
    std::string room = ReadRoom(rest);
    if (room.empty()) return {Link::Kind::Damaged, {}, false};
    const bool listed = room.size() == 12;
    return {Link::Kind::Room, std::move(room), listed};
}

// The link for a friend, from a room's code.
inline std::string For(const std::string& code) { return std::string(kPage) + code; }

} // namespace FsInvitation
