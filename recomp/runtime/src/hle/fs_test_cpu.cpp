// Lets the game's own computer player play the people's seats of this copy, so that a test needs no script for a match.
//
// To the game these seats are a person's who is "Out for lunch". So in an online match each copy decides for its own
// seat, and sends that as it would a person's decision; the seats of the others are left alone.
#include "fs_test_cpu.h"

#include <cstdlib>
#include <string_view>

#include "fs_seats.h"

namespace FsTestCpu {

bool On() {
    static const char* const setting = std::getenv("FS_TEST_CPU");
    static const bool on = setting != nullptr && std::string_view(setting) == "1";
    return on;
}

void BeforeFrame() {
    if (!On()) return;
    // Asked again whenever a person has the seat, because going back to the start of a turn gives it back.
    for (int seat = 0; seat < 4; ++seat)
        if (FsSeats::Who(seat) == FsSeats::Plays::Person) FsSeats::HandOver(seat);
}

} // namespace FsTestCpu
