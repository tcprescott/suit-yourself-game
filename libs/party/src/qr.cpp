#include "party/qr.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace party {
namespace {

// Error correction level M, versions 1 to 10.
struct Version {
    int check;                       // bytes of error correction in each block
    int blocks, bytes;               // the first blocks and how many bytes of data they have
    int longer;                      // blocks after them, with one byte more
    std::array<int, 3> marks;        // the middles of the small squares, beside the one at 6
};
constexpr std::array<Version, 10> kVersions{{{10, 1, 16, 0, {}}, {16, 1, 28, 0, {18}}, {26, 1, 44, 0, {22}}, {18, 2, 32, 0, {26}},
    {24, 2, 43, 0, {30}}, {16, 4, 27, 0, {34}}, {18, 4, 31, 0, {22, 38}}, {22, 2, 38, 2, {24, 42}}, {22, 3, 36, 2, {26, 46}}, {26, 4, 43, 1, {28, 50}}}};

uint8_t times(uint8_t a, uint8_t b) {    // in the field of 256 numbers that the codes use
    int product = 0;
    for (int i = 7; i >= 0; --i) product = (product << 1) ^ ((product >> 7) * 0x11D) ^ ((b >> i & 1) * a);
    return static_cast<uint8_t>(product);
}

std::vector<uint8_t> checkBytes(const std::vector<uint8_t>& data, int count) {
    std::vector<uint8_t> divisor(static_cast<size_t>(count)), rest(static_cast<size_t>(count));
    divisor.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < count; ++i, root = times(root, 2))
        for (size_t j = 0; j < divisor.size(); ++j) divisor[j] = static_cast<uint8_t>(times(divisor[j], root) ^ (j + 1 < divisor.size() ? divisor[j + 1] : 0));
    for (const uint8_t byte : data) {
        const uint8_t factor = byte ^ rest.front();
        rest.erase(rest.begin());
        rest.push_back(0);
        for (size_t j = 0; j < rest.size(); ++j) rest[j] ^= times(divisor[j], factor);
    }
    return rest;
}

class Drawing {
public:
    explicit Drawing(int version) {
        qr.size = version * 4 + 17;
        qr.dark.resize(static_cast<size_t>(qr.size) * static_cast<size_t>(qr.size));
        fixed_ = qr.dark;
        for (int i = 0; i < qr.size; ++i) set(6, i, i % 2 == 0), set(i, 6, i % 2 == 0);
        corner(3, 3), corner(qr.size - 4, 3), corner(3, qr.size - 4);
        std::vector<int> marks{6};
        for (const int mark : kVersions[static_cast<size_t>(version - 1)].marks) if (mark != 0) marks.push_back(mark);
        for (const int x : marks)
            for (const int y : marks)
                if (!(x == 6 && (y == 6 || y == marks.back())) && !(y == 6 && x == marks.back()))
                    for (int dy = -2; dy <= 2; ++dy)
                        for (int dx = -2; dx <= 2; ++dx) set(x + dx, y + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
        format(0);    // keeps the place free
        if (version < 7) return;
        int rest = version;
        for (int i = 0; i < 12; ++i) rest = (rest << 1) ^ ((rest >> 11) * 0x1F25);
        const int bits = version << 12 | rest;
        for (int i = 0; i < 18; ++i) set(qr.size - 11 + i % 3, i / 3, bits >> i & 1), set(i / 3, qr.size - 11 + i % 3, bits >> i & 1);
    }

    // Two columns at a time, up and down from the bottom right.
    void fill(const std::vector<uint8_t>& bytes) {
        size_t bit = 0;
        for (int right = qr.size - 1; right >= 1; right -= 2) {
            if (right == 6) right = 5;
            for (int step = 0; step < qr.size; ++step)
                for (int x = right; x > right - 2; --x) {
                    const int y = ((right + 1) & 2) == 0 ? qr.size - 1 - step : step;
                    if (fixed_[index(x, y)] || bit >= bytes.size() * 8) continue;
                    qr.dark[index(x, y)] = bytes[bit / 8] >> (7 - bit % 8) & 1;
                    ++bit;
                }
        }
    }

    void mask(int kind) {
        for (int y = 0; y < qr.size; ++y)
            for (int x = 0; x < qr.size; ++x) {
                const std::array<int, 8> zero{(x + y) % 2, y % 2, x % 3, (x + y) % 3, (x / 3 + y / 2) % 2, x * y % 2 + x * y % 3,
                                              (x * y % 2 + x * y % 3) % 2, ((x + y) % 2 + x * y % 3) % 2};
                if (!fixed_[index(x, y)] && zero[static_cast<size_t>(kind)] == 0) qr.dark[index(x, y)].flip();
            }
        format(kind);
    }

    // How hard the pattern is to read, by the standard's four rules.
    int penalty() const {
        int total = 0, darks = 0;
        for (const bool turned : {false, true})
            for (int y = 0; y < qr.size; ++y) {
                int run = 0;
                unsigned last = 0;
                for (int x = 0; x < qr.size; ++x) {
                    const auto here = [&](int i) { return turned ? qr.at(y, i) : qr.at(i, y); };
                    run = x > 0 && here(x) == here(x - 1) ? run + 1 : 1;
                    total += run == 5 ? 3 : run > 5 ? 1 : 0;
                    last = (last << 1 | static_cast<unsigned>(here(x))) & 0x7FF;
                    if (x >= 10 && (last == 0x5D0 || last == 0x05D)) total += 40;
                }
            }
        for (int y = 0; y < qr.size; ++y)
            for (int x = 0; x < qr.size; ++x) {
                darks += qr.at(x, y);
                if (x > 0 && y > 0 && qr.at(x, y) == qr.at(x - 1, y) && qr.at(x, y) == qr.at(x, y - 1) && qr.at(x, y) == qr.at(x - 1, y - 1)) total += 3;
            }
        const int all = qr.size * qr.size;
        return total + std::abs(darks * 20 - all * 10) / all * 10;
    }

    Qr qr;

private:
    size_t index(int x, int y) const { return static_cast<size_t>(y) * static_cast<size_t>(qr.size) + static_cast<size_t>(x); }
    void set(int x, int y, bool dark) {
        qr.dark[index(x, y)] = dark;
        fixed_[index(x, y)] = true;
    }
    void corner(int x, int y) {
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int ring = std::max(std::abs(dx), std::abs(dy));
                if (x + dx >= 0 && x + dx < qr.size && y + dy >= 0 && y + dy < qr.size) set(x + dx, y + dy, ring != 2 && ring != 4);
            }
    }
    void format(int kind) {    // level M is 0
        int rest = kind;
        for (int i = 0; i < 10; ++i) rest = (rest << 1) ^ ((rest >> 9) * 0x537);
        const int bits = (kind << 10 | rest) ^ 0x5412;
        const auto bit = [bits](int i) { return (bits >> i & 1) != 0; };
        for (int i = 0; i < 6; ++i) set(8, i, bit(i));
        set(8, 7, bit(6)), set(8, 8, bit(7)), set(7, 8, bit(8));
        for (int i = 9; i < 15; ++i) set(14 - i, 8, bit(i));
        for (int i = 0; i < 8; ++i) set(qr.size - 1 - i, 8, bit(i));
        for (int i = 8; i < 15; ++i) set(8, qr.size - 15 + i, bit(i));
        set(8, qr.size - 8, true);
    }

    std::vector<bool> fixed_;    // not data
};

}    // namespace

Qr makeQr(std::string_view text) {
    for (int version = 1; version <= static_cast<int>(kVersions.size()); ++version) {
        const Version& shape = kVersions[static_cast<size_t>(version - 1)];
        const size_t room = static_cast<size_t>(shape.blocks * shape.bytes + shape.longer * (shape.bytes + 1));
        const int lengthBits = version < 10 ? 8 : 16;
        if (4 + static_cast<size_t>(lengthBits) + text.size() * 8 > room * 8) continue;

        std::vector<uint8_t> data;
        size_t used = 0;
        const auto add = [&](unsigned value, int count) {
            for (int i = count - 1; i >= 0; --i, ++used) {
                if (used % 8 == 0) data.push_back(0);
                data.back() = static_cast<uint8_t>(data.back() | (value >> i & 1) << (7 - used % 8));
            }
        };
        add(4, 4);    // plain bytes
        add(static_cast<unsigned>(text.size()), lengthBits);
        for (const char c : text) add(static_cast<uint8_t>(c), 8);
        if (data.size() < room && used % 8 > 4) data.push_back(0);    // the end takes four bits
        if (used % 8 == 0 && data.size() < room) data.push_back(0);
        for (uint8_t fill = 0xEC; data.size() < room; fill ^= 0xEC ^ 0x11) data.push_back(fill);

        std::vector<std::vector<uint8_t>> blocks, checks;
        for (size_t block = 0, at = 0; block < static_cast<size_t>(shape.blocks + shape.longer); ++block) {
            const size_t count = static_cast<size_t>(shape.bytes) + (block >= static_cast<size_t>(shape.blocks) ? 1 : 0);
            blocks.emplace_back(data.begin() + static_cast<std::ptrdiff_t>(at), data.begin() + static_cast<std::ptrdiff_t>(at + count));
            checks.push_back(checkBytes(blocks.back(), shape.check));
            at += count;
        }
        std::vector<uint8_t> mixed;
        for (const auto* part : {&blocks, &checks})
            for (size_t i = 0; i <= static_cast<size_t>(shape.bytes) || i < static_cast<size_t>(shape.check); ++i)
                for (const auto& block : *part) if (i < block.size()) mixed.push_back(block[i]);

        Drawing plain(version);
        plain.fill(mixed);
        Qr best;
        int least = 0;
        for (int kind = 0; kind < 8; ++kind) {
            Drawing drawing = plain;
            drawing.mask(kind);
            if (const int penalty = drawing.penalty(); best.size == 0 || penalty < least) least = penalty, best = std::move(drawing.qr);
        }
        return best;
    }
    return {};
}

}    // namespace party
