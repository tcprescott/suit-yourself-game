// Links to a room, which anybody can write.
#include "fs_invitation_link.h"

#include <cstdio>

using FsInvitation::Link;
using Kind = Link::Kind;
namespace {
int g_failed = 0;
void Is(const std::string& text, Kind kind, const std::string& room = {}, bool listed = false) {
    const Link got = FsInvitation::Read(text);
    if (got.kind == kind && got.room == room && got.listed == listed) return;
    std::printf("\"%s\" gave %d \"%s\" %d\n", text.c_str(), static_cast<int>(got.kind), got.room.c_str(), got.listed);
    ++g_failed;
}
} // namespace

int main() {
    Is("suit-yourself://join/ABC234", Kind::Room, "ABC234");
    Is("suit-yourself:join/abc-234/\r\n", Kind::Room, "ABC234");
    Is("Suit-Yourself://JOIN/ABC234", Kind::Room, "ABC234");
    Is("suit-yourself://join/ABC234DEF567", Kind::Room, "ABC234DEF567", true);
    Is(FsInvitation::For("ABC234"), Kind::Room, "ABC234");
    // Says nothing.
    for (const char* text : {"", " ", "suit-yourself:", "suit-yourself://", "suit-yourself:///", "suit-yoursel", "https://suit-yourself.synack.live/", "https://example.org/join#ABC234", "ABC234", "--disc"}) Is(text, Kind::None);
    Is("suit-yourself://join/" + std::string(300, 'A'), Kind::None);
    // Too short, too long, letters that no code has, and things that are no code at all.
    for (const char* text : {"suit-yourself://join", "suit-yourself://join/", "suit-yourself://join/ABC23", "suit-yourself://join/ABC2345", "suit-yourself://join/ABCIO1", "suit-yourself://join/ABC234/x",
                             "suit-yourself://join/ABC234?server=evil.example", "suit-yourself://join/%41BC234", "suit-yourself://join/<color>", "suit-yourself://join/../../", "suit-yourself://join/\xC3\xA9\xC3\xA9\xC3\xA9"}) Is(text, Kind::Damaged);
    Is(std::string("suit-yourself://join/ABC\0" "34", 27), Kind::Damaged);
    // For later versions.
    Is("suit-yourself://make/ABC234", Kind::Newer);
    Is("suit-yourself://joined/ABC234", Kind::Newer);
    return g_failed == 0 ? 0 : 1;
}
