// Small helpers for natives that work with Fortune Street's own objects and call its functions.
#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>

#include "abi_bridge.h"
#include "memory.h"

namespace FsGuest {
// Gm::g_board, its squares and its players.
constexpr uint32_t kBoard = 0x8054CE18;
constexpr uint32_t kPlaces = kBoard, kPlaceSize = 0x54, kPlaceCount = 0x80;
constexpr uint32_t kPlaceParam = 0x18, kPlaceType = 0x4D;
constexpr uint32_t kPlayers = kBoard + 0x2FA0, kPlayerSize = 0x4DC;
constexpr uint32_t kEasyRule = kBoard + 0x53F4, kSwitchState = kBoard + 0x53F8, kPlaceNum = kBoard + 0x5414,
                   kCurrentPlayer = kBoard + 0x5448;

inline bool IsShop(uint32_t type) { return type == 0 || type == 0x37; }    // a shop, or a three-star shop

// Calls a function of the game with up to 8 numbers.
inline uint32_t Call(CpuContext* ctx, uint32_t function, std::initializer_list<uint32_t> arguments) {
    uint32_t reg = 3;
    for (const uint32_t argument : arguments) ctx->gpr[reg++] = argument;
    InvokeIndirectCpu(function, ctx);
    return ctx->gpr[3];
}

// Memory on the game's stack, for as long as this lives. A native that uses Call needs one, of any size: it also
// keeps the way back to the native's caller.
class Stack {
public:
    explicit Stack(CpuContext* ctx, uint32_t size = 0) : ctx_(ctx), old_(ctx->gpr[1]), lr_(ctx->lr) {
        ctx->gpr[1] = (old_ - size - 16) & ~15u;
        Memory::Write32(ctx->gpr[1], old_);
        start_ = ctx->gpr[1] + 8;
    }
    ~Stack() {
        ctx_->gpr[1] = old_;
        ctx_->lr = lr_;
    }
    Stack(const Stack&) = delete;
    Stack& operator=(const Stack&) = delete;
    uint32_t at(uint32_t offset) const { return start_ + offset; }

private:
    CpuContext* ctx_;
    uint32_t old_, start_;
    decltype(CpuContext::lr) lr_;
};

inline void WriteText(uint32_t at, const std::string& text) {
    for (size_t i = 0; i <= text.size(); ++i)
        Memory::Write8(at + static_cast<uint32_t>(i), static_cast<uint8_t>(text.c_str()[i]));
}

// The game's operator new and operator delete.
inline uint32_t New(CpuContext* ctx, uint32_t size) {
    const Stack stack(ctx);
    return Call(ctx, 0x800084D8, {size});
}
inline void Delete(CpuContext* ctx, uint32_t memory) {
    const Stack stack(ctx);
    Call(ctx, 0x80008520, {memory});
}

// Makes a std::string of the game's at `out`, where a function that returns one was told to put it.
inline void MakeString(CpuContext* ctx, uint32_t out, const std::string& text) {
    const auto size = static_cast<uint32_t>(text.size());
    const Stack stack(ctx, size + 16);
    WriteText(stack.at(8), text);
    for (uint32_t i = 0; i < 12; i += 4) Memory::Write32(out + i, 0);
    Call(ctx, 0x8000B3F8, {out, size});                                                  // reserve
    Call(ctx, 0x8000B64C, {out, 0, 0, stack.at(8), stack.at(8 + size), stack.at(0)});    // do_replace
    ctx->gpr[3] = out;
}

// Frees what a std::string of the game's at `text` holds, once it is no longer needed.
inline void DropString(CpuContext* ctx, uint32_t text) {
    if (Memory::Read32(text) >> 31 != 0) Delete(ctx, Memory::Read32(text + 8));
}

// The language in use: "jp", "en", "de", "fr", "es" or "it", as community boards name them.
inline const char* Language() {
    static constexpr const char* names[] = {"jp", "en", "de", "fr", "es", "it"};
    const uint32_t language = Memory::Read32(0x80817604);    // what Language::GetSoftLanguage answers
    return names[language < 6 ? language : 1];
}
} // namespace FsGuest
