#include "netplay/protocol.h"

#include <cstring>
#include <random>

#include "netplay/fair.h"

namespace netplay {

// No 0/O, 1/I/L or U, which are easy to misread or mishear.
const char kCodeAlphabet[] = "23456789ABCDEFGHJKMNPQRSTVWXYZ";

const char* describe(ErrorCode code) {
    switch (code) {
        case ErrorCode::None: return "No error.";
        case ErrorCode::BadMessage: return "The server received a message it didn't understand.";
        case ErrorCode::WrongVersion: return "This version of the game is too old or too new for the server.";
        case ErrorCode::NoSuchRoom: return "No room has that code.";
        case ErrorCode::RoomFull: return "The room is full.";
        case ErrorCode::RoomIsLocked: return "The match has already started.";
        case ErrorCode::DifferentGame: return "Your version of the game isn't the same as the host's.";
        case ErrorCode::ServerFull: return "The server is full.";
        case ErrorCode::TooManyTries: return "Too many wrong codes. Wait a minute and try again.";
        case ErrorCode::TooMuchData: return "Too much data was sent.";
        case ErrorCode::TimedOut: return "The connection timed out.";
        case ErrorCode::HostLeft: return "The host left.";
        case ErrorCode::HostAway: return "The host lost its connection.";
        case ErrorCode::NoWatchers: return "Nobody can watch in this room.";
        case ErrorCode::Removed: return "The host removed you from the room.";
        case ErrorCode::SeatGone: return "The match went on without you.";
        case ErrorCode::NotListed: return "That room isn't in the list any more.";
        case ErrorCode::CannotConnect: return "Couldn't reach the server.";
        case ErrorCode::ConnectionLost: return "The connection was lost.";
        case ErrorCode::NotSecure: return "The server's certificate couldn't be checked.";
    }
    return "Unknown error.";
}

bool isRoomKey(const std::string& key) {
    return key.size() == 32 && key.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::string newRoomKey() {
    std::random_device random;  // The system's own, which is made for secrets.
    std::string key;
    while (key.size() < 32) key += "0123456789abcdef"[random() & 15];
    return key;
}

std::string idOf(const std::string& key) {
    const Hash hash = sha256(reinterpret_cast<const uint8_t*>(key.data()), key.size());
    std::string id;
    for (const uint8_t b : hash) (id += "0123456789abcdef"[b >> 4]) += "0123456789abcdef"[b & 15];
    return id;
}

bool isRoomId(const std::string& id) { return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string::npos; }

std::string normalizeCode(const std::string& typed) {
    std::string out;
    for (char c : typed) {
        if (c == ' ' || c == '-') continue;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        out.push_back(c);
    }
    return out;
}

bool isCode(const std::string& text) {
    return text.size() == kCodeLength && text.find_first_not_of(kCodeAlphabet) == std::string::npos;
}

// Reads one character. Returns 0 for broken UTF-8, or for a zero.
static uint32_t nextCharacter(const std::string& text, size_t& at) {
    const uint8_t c = static_cast<uint8_t>(text[at]);
    size_t extra;
    uint32_t cp;
    if (c < 0x80) { extra = 0; cp = c; }
    else if ((c & 0xE0) == 0xC0) { extra = 1; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; cp = c & 0x07; }
    else return 0;
    if (at + extra >= text.size()) return 0;
    for (size_t k = 1; k <= extra; ++k) {
        const uint8_t d = static_cast<uint8_t>(text[at + k]);
        if ((d & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (d & 0x3F);
    }
    static const uint32_t kSmallest[] = {0, 0x80, 0x800, 0x10000};
    if (cp < kSmallest[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    at += extra + 1;
    return cp;
}

bool isValidName(const std::string& name, size_t most) {
    if (name.empty() || name.size() > most) return false;
    for (size_t i = 0; i < name.size();) {
        const uint32_t cp = nextCharacter(name, i);
        if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return false;
    }
    return true;
}

bool isValidText(const std::string& text) {
    for (size_t i = 0; i < text.size();) if (!nextCharacter(text, i)) return false;
    return true;
}

bool isValidListing(const Listing& l) {
    return isValidName(l.title, kMaxTitle) && (l.description.empty() || isValidName(l.description, kMaxDescription)) &&
           (l.board.empty() || isValidName(l.board, kMaxBoardName)) && l.boardKind <= BoardKind::Custom;
}

Writer::Writer(Msg type) : out_{static_cast<uint8_t>(type)} {}
Writer& Writer::u8(uint8_t v) { out_.push_back(v); return *this; }
Writer& Writer::u16(uint16_t v) { return u8(static_cast<uint8_t>(v >> 8)).u8(static_cast<uint8_t>(v)); }
Writer& Writer::u32(uint32_t v) { return u16(static_cast<uint16_t>(v >> 16)).u16(static_cast<uint16_t>(v)); }
Writer& Writer::str(const std::string& s) {
    const size_t n = s.size() < 255 ? s.size() : 255;
    u8(static_cast<uint8_t>(n));
    return raw(s.data(), n);
}
Writer& Writer::raw(const void* data, size_t size) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    if (size) out_.insert(out_.end(), p, p + size);
    return *this;
}
bool Reader::take(size_t size) {
    if (!ok_ || size > left_) { ok_ = false; return false; }
    left_ -= size;
    p_ += size;
    return true;
}
uint8_t Reader::u8() { return take(1) ? p_[-1] : uint8_t{0}; }
uint16_t Reader::u16() { const uint16_t hi = u8(); return static_cast<uint16_t>((hi << 8) | u8()); }
uint32_t Reader::u32() { const uint32_t hi = u16(); return (hi << 16) | u16(); }
std::string Reader::str() {
    const size_t n = u8();
    if (!take(n)) return {};
    return std::string(reinterpret_cast<const char*>(p_ - n), n);
}
void Reader::raw(void* out, size_t size) {
    if (take(size)) std::memcpy(out, p_ - size, size);
}
Bytes Reader::rest() {
    if (!ok_) return {};
    Bytes out(p_, p_ + left_);
    take(left_);
    return out;
}

}  // namespace netplay
