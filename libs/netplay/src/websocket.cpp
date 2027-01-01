#include "websocket.h"

#include <algorithm>
#include <cstring>
#include <random>

namespace netplay::ws {
namespace {

constexpr size_t kMaxHead = 8 * 1024;

std::array<uint8_t, 20> sha1(const std::string& text) {
    Bytes m(text.begin(), text.end());
    const uint64_t bits = uint64_t{m.size()} * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>(bits >> (8 * i)));
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    const auto turn = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[80];
        for (size_t i = 0; i < 16; ++i)
            w[i] = uint32_t{m[at + i * 4]} << 24 | uint32_t{m[at + i * 4 + 1]} << 16 | uint32_t{m[at + i * 4 + 2]} << 8 | m[at + i * 4 + 3];
        for (size_t i = 16; i < 80; ++i) w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (size_t i = 0; i < 80; ++i) {
            const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 || i >= 60 ? b ^ c ^ d : (b & c) | (b & d) | (c & d);
            const uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const uint32_t t = turn(a, 5) + f + e + k + w[i];
            e = d; d = c; c = turn(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::array<uint8_t, 20> out{};
    for (size_t i = 0; i < 20; ++i) out[i] = static_cast<uint8_t>(h[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}

std::string base64(const uint8_t* p, size_t n) {
    static const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = uint32_t{p[i]} << 16 | (i + 1 < n ? uint32_t{p[i + 1]} << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out += kLetters[v >> 18];
        out += kLetters[(v >> 12) & 63];
        out += i + 1 < n ? kLetters[(v >> 6) & 63] : '=';
        out += i + 2 < n ? kLetters[v & 63] : '=';
    }
    return out;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

std::string trimmed(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
    return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}

std::mt19937& dice() {
    thread_local std::mt19937 engine{std::random_device{}()};
    return engine;
}

}  // namespace

const std::string& Head::get(const std::string& name) const {
    static const std::string none;
    const auto it = headers.find(name);
    return it == headers.end() ? none : it->second;
}

Result takeHead(Bytes& in, Head& out) {
    static const char kEnd[] = "\r\n\r\n";
    const auto end = std::search(in.begin(), in.end(), kEnd, kEnd + 4);
    if (end == in.end()) return in.size() > kMaxHead ? Result::Broken : Result::NeedMore;
    const std::string text(in.begin(), end);
    in.erase(in.begin(), end + 4);
    if (text.size() > kMaxHead) return Result::Broken;
    out = {};
    size_t at = text.find("\r\n");
    out.first = text.substr(0, at);
    while (at != std::string::npos) {
        const size_t from = at + 2;
        at = text.find("\r\n", from);
        const std::string line = text.substr(from, at == std::string::npos ? at : at - from);
        const size_t colon = line.find(':');
        if (colon == std::string::npos) return Result::Broken;
        std::string name = line.substr(0, colon);
        std::transform(name.begin(), name.end(), name.begin(), lower);
        out.headers[name] = trimmed(line.substr(colon + 1));
    }
    return Result::Ready;
}

std::string newKey() {
    std::random_device random;
    uint8_t key[16];
    for (uint8_t& b : key) b = static_cast<uint8_t>(random());
    return base64(key, sizeof(key));
}

std::string answerTo(const std::string& key) {
    const auto hash = sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    return base64(hash.data(), hash.size());
}

bool contains(const std::string& list, const std::string& word) {
    for (size_t at = 0; at <= list.size();) {
        const size_t comma = std::min(list.find(',', at), list.size());
        const std::string item = trimmed(list.substr(at, comma - at));
        if (item.size() == word.size() && std::equal(item.begin(), item.end(), word.begin(), [](char a, char b) { return lower(a) == lower(b); }))
            return true;
        at = comma + 1;
    }
    return false;
}

std::string escape(const std::string& text) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : text) {
        const uint8_t b = static_cast<uint8_t>(c);
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) out += c;
        else (out += '%') += {kHex[b >> 4], kHex[b & 15]};
    }
    return out;
}

bool unescape(const std::string& text, std::string& out) {
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1; };
    out.clear();
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') { out += text[i]; continue; }
        if (i + 2 >= text.size()) return false;
        const int hi = digit(text[i + 1]), lo = digit(text[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return true;
}

void append(Bytes& out, Opcode opcode, const void* data, size_t size, bool mask) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    const uint8_t flag = mask ? 0x80 : 0;
    out.push_back(static_cast<uint8_t>(0x80 | opcode));
    if (size < 126) out.push_back(static_cast<uint8_t>(flag | size));
    else {
        const int bytes = size < 65536 ? 2 : 8;
        out.push_back(static_cast<uint8_t>(flag | (bytes == 2 ? 126 : 127)));
        for (int i = bytes - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>(uint64_t{size} >> (8 * i)));
    }
    if (!mask) {
        if (size) out.insert(out.end(), p, p + size);
        return;
    }
    const uint32_t key = dice()();
    uint8_t m[4];
    std::memcpy(m, &key, 4);
    out.insert(out.end(), m, m + 4);
    for (size_t i = 0; i < size; ++i) out.push_back(static_cast<uint8_t>(p[i] ^ m[i & 3]));
}

void appendClose(Bytes& out, uint16_t code, bool mask) {
    const uint8_t body[2] = {static_cast<uint8_t>(code >> 8), static_cast<uint8_t>(code)};
    append(out, Close, body, 2, mask);
}

Result Reassembler::next(Message& out) {
    for (;;) {
        const uint8_t* p = buf_.data() + start_;
        const size_t have = buf_.size() - start_;
        size_t head = 2, size = 0;
        bool enough = have >= 2;
        if (enough) {
            const uint8_t shortSize = p[1] & 0x7F;
            head += shortSize == 126 ? 2 : shortSize == 127 ? 8 : 0;
            if ((p[0] & 0x70) || ((p[1] & 0x80) != 0) != masked_) return Result::Broken;
            const uint8_t opcode = p[0] & 0x0F;
            const bool control = opcode >= 8, last = (p[0] & 0x80) != 0;
            if (opcode > Pong || (opcode > Binary && opcode < Close) || (control && (!last || shortSize > 125))) return Result::Broken;
            enough = have >= head;
            if (enough) {
                uint64_t n = shortSize;
                if (shortSize > 125) {
                    n = 0;
                    for (size_t i = 2; i < head; ++i) n = n << 8 | p[i];
                }
                if (n > kMaxMessage) return Result::Broken;
                size = static_cast<size_t>(n);
                if (masked_) head += 4;
                enough = have >= head + size;
            }
            if (enough) {
                if (!control && partial_ != (opcode == Continuation)) return Result::Broken;
                Message piece;
                piece.opcode = static_cast<Opcode>(opcode);
                piece.data.assign(p + head, p + head + size);
                if (masked_) for (size_t i = 0; i < size; ++i) piece.data[i] ^= p[head - 4 + (i & 3)];
                start_ += head + size;
                if (control || (last && !partial_)) { out = std::move(piece); return Result::Ready; }
                if (!partial_) whole_ = std::move(piece);
                else whole_.data.insert(whole_.data.end(), piece.data.begin(), piece.data.end());
                if (whole_.data.size() > kMaxMessage) return Result::Broken;
                partial_ = !last;
                if (last) { out = std::move(whole_); whole_ = {}; return Result::Ready; }
                continue;
            }
        }
        buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(start_));
        start_ = 0;
        return Result::NeedMore;
    }
}

}  // namespace netplay::ws
