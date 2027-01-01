#include "boardfile/io.h"

#include <filesystem>
#include <fstream>

#include "paths.h"

namespace boardfile {
namespace {

constexpr std::uint32_t kMagicInfo = 0x49344454;   // "I4DT"
constexpr std::uint32_t kMagicPlaces = 0x4934504C; // "I4PL"
constexpr std::size_t kSquaresOffset = 0x40;
constexpr std::size_t kSquareSize = 0x20;
constexpr std::uint32_t kNewestEditorVersion = 3;

// Reads big-endian values. The caller checks that enough bytes are left.
class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
    std::size_t left() const { return size_ - pos_; }
    std::uint8_t u8() { return data_[pos_++]; }
    std::uint16_t u16() { return static_cast<std::uint16_t>(take(2)); }
    std::uint32_t u32() { return static_cast<std::uint32_t>(take(4)); }
    std::uint64_t u64() { return take(8); }
    std::vector<std::uint8_t> rest() {
        std::vector<std::uint8_t> out(data_ + pos_, data_ + size_);
        pos_ = size_;
        return out;
    }

private:
    std::uint64_t take(int bytes) {
        std::uint64_t v = 0;
        while (bytes-- > 0) v = v << 8 | u8();
        return v;
    }
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_ = 0;
};

class Writer {
public:
    explicit Writer(std::vector<std::uint8_t>& out) : out_(out) {}
    void u8(std::uint8_t v) { out_.push_back(v); }
    void u16(std::uint16_t v) { put(v, 2); }
    void u32(std::uint32_t v) { put(v, 4); }
    void u64(std::uint64_t v) { put(v, 8); }

private:
    void put(std::uint64_t v, int bytes) {
        while (bytes-- > 0) u8(static_cast<std::uint8_t>(v >> (8 * bytes)));
    }
    std::vector<std::uint8_t>& out_;
};

ReadResult fail(std::string message) {
    ReadResult r;
    r.error = std::move(message);
    return r;
}

Square readSquare(Reader& in) {
    Square s;
    s.type = static_cast<SquareType>(in.u16());
    s.x = static_cast<std::int16_t>(in.u16());
    s.y = static_cast<std::int16_t>(in.u16());
    s.reserved06 = in.u16();
    for (Waypoint& w : s.waypoints) {
        w.entry = in.u8();
        for (std::uint8_t& d : w.destinations) d = in.u8();
    }
    s.param = in.u8();
    s.liftMode = in.u8();
    s.value = in.u16();
    s.price = in.u16();
    s.reserved1E = in.u8();
    s.shopModel = in.u8();
    return s;
}

void writeSquare(Writer& out, const Square& s) {
    out.u16(static_cast<std::uint16_t>(s.type));
    out.u16(static_cast<std::uint16_t>(s.x));
    out.u16(static_cast<std::uint16_t>(s.y));
    out.u16(s.reserved06);
    for (const Waypoint& w : s.waypoints) {
        out.u8(w.entry);
        for (std::uint8_t d : w.destinations) out.u8(d);
    }
    out.u8(s.param);
    out.u8(s.liftMode);
    out.u16(s.value);
    out.u16(s.price);
    out.u8(s.reserved1E);
    out.u8(s.shopModel);
}

} // namespace

ReadResult readBoard(const std::uint8_t* data, std::size_t size) {
    if (size < kSquaresOffset) return fail("The file is too short to be a board.");

    ReadResult result;
    Board b;
    Reader in(data, size);

    if (in.u32() != kMagicInfo) return fail("This is not a Fortune Street board file.");
    const std::uint32_t fileSize = in.u32();
    b.reserved08 = in.u64();

    if (in.u32() != kMagicInfo) return fail("The board settings section is missing.");
    const std::uint32_t infoSize = in.u32();
    b.reserved18 = in.u64();
    b.initialCash = in.u16();
    b.targetAmount = in.u16();
    b.baseSalary = in.u16();
    b.salaryIncrement = in.u16();
    b.maxDiceRoll = in.u16();
    b.loopMode = static_cast<LoopMode>(in.u16());
    b.editor.version = in.u32();

    if (in.u32() != kMagicPlaces) return fail("The squares section is missing.");
    const std::uint32_t placesSize = in.u32();
    b.reserved38 = in.u32();
    const std::size_t count = in.u16();
    b.reserved3E = in.u16();

    if (in.left() < count * kSquareSize) {
        return fail("The file is cut off: it should hold " + std::to_string(count) +
                    " squares but has room for " + std::to_string(in.left() / kSquareSize) + ".");
    }
    if (fileSize != gameDataSize(count) || infoSize != 0x20 ||
        placesSize != 0x10 + count * kSquareSize) {
        result.notes.push_back("A size field did not match the contents. Saving will correct it.");
    }

    b.squares.reserve(count);
    for (std::size_t i = 0; i < count; ++i) b.squares.push_back(readSquare(in));

    if (b.editor.version > kNewestEditorVersion) {
        result.notes.push_back("The editor data is from a newer version (" +
                               std::to_string(b.editor.version) + ") and was kept unread.");
    } else {
        const std::uint32_t version = b.editor.version;
        bool complete = true;
        if (version >= 1) {
            if (in.left() >= count * 8) {
                for (Square& s : b.squares) s.autopathTurns = in.u64();
            } else {
                complete = false;
            }
        }
        if (complete && version >= 2) {
            if (in.left() >= 4) {
                b.editor.autopathRange = in.u16();
                b.editor.straightLineTolerance = in.u16();
            } else {
                complete = false;
            }
        }
        if (complete && version >= 3) {
            if (in.left() >= 1) {
                b.editor.advancedAutopath = in.u8();
            } else {
                complete = false;
            }
        }
        if (!complete) {
            result.notes.push_back(
                "The editor data is cut off. Defaults were used for the missing part.");
            in.rest();
        }
    }
    b.trailing = in.rest();

    result.board = std::move(b);
    return result;
}

ReadResult readBoard(const std::vector<std::uint8_t>& data) {
    return readBoard(data.data(), data.size());
}

WriteResult writeBoard(const Board& b) {
    WriteResult result;
    if (b.squares.size() > 0xFFFF) {
        result.error = "The board has more squares than the file format can hold.";
        return result;
    }
    const std::size_t count = b.squares.size();
    result.bytes.reserve(gameDataSize(count) + count * 8 + 5 + b.trailing.size());
    Writer out(result.bytes);

    out.u32(kMagicInfo);
    out.u32(static_cast<std::uint32_t>(gameDataSize(count)));
    out.u64(b.reserved08);

    out.u32(kMagicInfo);
    out.u32(0x20);
    out.u64(b.reserved18);
    out.u16(b.initialCash);
    out.u16(b.targetAmount);
    out.u16(b.baseSalary);
    out.u16(b.salaryIncrement);
    out.u16(b.maxDiceRoll);
    out.u16(static_cast<std::uint16_t>(b.loopMode));
    out.u32(b.editor.version);

    out.u32(kMagicPlaces);
    out.u32(static_cast<std::uint32_t>(0x10 + count * kSquareSize));
    out.u32(b.reserved38);
    out.u16(static_cast<std::uint16_t>(count));
    out.u16(b.reserved3E);

    for (const Square& s : b.squares) writeSquare(out, s);

    if (b.editor.version <= kNewestEditorVersion) {
        if (b.editor.version >= 1) {
            for (const Square& s : b.squares) out.u64(s.autopathTurns);
        }
        if (b.editor.version >= 2) {
            out.u16(b.editor.autopathRange);
            out.u16(b.editor.straightLineTolerance);
        }
        if (b.editor.version >= 3) out.u8(b.editor.advancedAutopath);
    }
    // Editor data from an unknown version is in here too, exactly as it was read.
    result.bytes.insert(result.bytes.end(), b.trailing.begin(), b.trailing.end());
    return result;
}

ReadResult readBoardFile(const std::string& path) {
    // A real board is a few kilobytes. The cap stops a wrong file from filling memory.
    constexpr std::uintmax_t kMaxFileSize = 16u << 20;
    const std::filesystem::path p = toPath(path);
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(p, ec);
    if (ec) return fail("Could not open " + path + ": " + ec.message());
    if (size > kMaxFileSize) return fail("The file is too large to be a board.");
    std::ifstream file(p, std::ios::binary);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (!file || (size > 0 && !file.read(reinterpret_cast<char*>(data.data()),
                                         static_cast<std::streamsize>(size)))) {
        return fail("Could not read " + path + ".");
    }
    return readBoard(data);
}

std::string writeFile(const char* data, std::size_t size, const std::filesystem::path& target) {
    std::filesystem::path temp = target;
    temp += ".tmp";
    std::error_code ec;
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(data, static_cast<std::streamsize>(size));
        file.close();
        if (!file) {
            std::filesystem::remove(temp, ec);
            return "Could not write " + toUtf8(target) + ".";
        }
    }
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        const std::string message = "Could not save " + toUtf8(target) + ": " + ec.message();
        std::filesystem::remove(temp, ec);
        return message;
    }
    return {};
}

std::string writeBoardFile(const Board& board, const std::string& path) {
    const WriteResult result = writeBoard(board);
    if (!result.ok()) return result.error;
    return writeFile(reinterpret_cast<const char*>(result.bytes.data()), result.bytes.size(),
                     toPath(path));
}

} // namespace boardfile
