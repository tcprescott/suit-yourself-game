// Quick saves of matches on boards with 88 squares or more. See fs_big_saves.cpp.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

struct CpuContext;

namespace BigSaves {

// Writes the match that is being played to `saved`, where a quick save has `room` bytes for it, if the game itself left
// it out because it takes more. False if there is no match to go on with in that place now.
bool Finish(CpuContext* ctx, uint32_t saved, uint32_t room);

// The match in a quick save as Gm::Board::SaveGame wrote it, or nothing if it is damaged. `saved` may hold more than
// the match.
std::optional<std::vector<uint8_t>> Unpack(const std::vector<uint8_t>& saved);

// Lets Gm::Board::LoadGame read the match at `saved`, packed or not, for as long as this lives.
class Readable {
public:
    Readable(CpuContext* ctx, uint32_t saved);
    ~Readable();
    Readable(const Readable&) = delete;
    Readable& operator=(const Readable&) = delete;
    uint32_t at() const { return own_ != 0 ? own_ : saved_; }

private:
    CpuContext* ctx_;
    uint32_t saved_, own_ = 0;
};

} // namespace BigSaves
