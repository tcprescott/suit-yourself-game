#include "boardfile/media.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string_view>

namespace boardfile {
namespace {

// Reads that answer 0 past the end.
struct Reader {
    const std::uint8_t* data;
    std::size_t size;
    std::uint32_t u8(std::size_t at) const { return at < size ? data[at] : 0; }
    std::uint32_t u16(std::size_t at) const { return u8(at) << 8 | u8(at + 1); }
    std::uint32_t u32(std::size_t at) const { return u16(at) << 16 | u16(at + 2); }
    bool has(std::size_t at, std::string_view text) const {
        return at <= size && text.size() <= size - at && std::memcmp(data + at, text.data(), text.size()) == 0;
    }
};

// The names in one of the folders of a BRRES file, such as its models. False if the file has no such folder.
bool folderNames(const Reader& file, std::string_view folder, std::set<std::string>& names) {
    const auto textAt = [&](std::size_t at) {
        std::string text;
        while (text.size() < 256 && file.u8(at) != 0) text += static_cast<char>(file.u8(at++));
        return text;
    };
    // A folder is a list: its size, the number of entries, a root entry, then 16 bytes for each entry, which end
    // with where its name and its data are, counted from the start of the list.
    const std::size_t root = std::size_t{file.u16(12)} + 8;
    const std::uint32_t folders = std::min<std::uint32_t>(file.u32(root + 4), 64);
    for (std::uint32_t i = 1; i <= folders; ++i) {
        const std::size_t entry = root + 8 + i * std::size_t{16};
        if (textAt(root + file.u32(entry + 8)) != folder) continue;
        const std::size_t list = root + file.u32(entry + 12);
        const std::uint32_t count = std::min<std::uint32_t>(file.u32(list + 4), 4096);
        for (std::uint32_t j = 1; j <= count; ++j)
            names.insert(textAt(list + file.u32(list + 8 + j * std::size_t{16} + 8)));
        return true;
    }
    return false;
}

} // namespace

std::string checkMusic(const std::vector<std::uint8_t>& start, std::uint64_t fileSize) {
    const Reader file{start.data(), start.size()};
    if (!file.has(0, "RSTM") || file.u16(4) != 0xFEFF) return "It is not a BRSTM file.";
    const std::size_t head = file.u32(0x10);
    if (!file.has(head, "HEAD") || head + std::size_t{file.u32(head + 4)} > file.size) return "Its header is damaged.";
    const std::size_t info = head + 8 + file.u32(head + 12);
    const std::uint32_t codec = file.u8(info), channels = file.u8(info + 2), rate = file.u16(info + 4);
    const std::uint32_t loopStart = file.u32(info + 8), samples = file.u32(info + 12), first = file.u32(info + 16);
    const std::uint32_t blocks = file.u32(info + 20), blockSize = file.u32(info + 24);
    const std::uint32_t lastBlock = file.u32(info + 40);    // with its padding
    if (codec > 2) return "It uses a sound format that the game does not know.";
    if (channels == 0 || channels > 16 || rate == 0 || samples == 0 || blocks == 0) return "Its header is damaged.";
    if (file.u8(info + 1) != 0 && loopStart >= samples) return "It loops from past its end.";
    if (blockSize == 0 || blockSize > 0x2000 || lastBlock > blockSize)
        return "Its blocks are larger than the game can read.";
    const std::uint64_t sound = (std::uint64_t{blocks - 1} * blockSize + lastBlock) * channels;
    if (first < head || first + sound > fileSize) return "It is cut off.";
    return {};
}

std::vector<std::uint8_t> unpack(const std::vector<std::uint8_t>& data, std::size_t limit) {
    const Reader in{data.data(), data.size()};
    const std::uint32_t type = in.u8(0);
    if (type != 0x10 && type != 0x11) return data;
    std::size_t size = in.u8(1) | in.u8(2) << 8 | in.u8(3) << 16, at = 4;
    if (size == 0) {
        size = in.u8(4) | in.u8(5) << 8 | in.u8(6) << 16 | static_cast<std::size_t>(in.u8(7)) << 24;
        at = 8;
    }
    if (size > limit) return {};
    std::vector<std::uint8_t> out;
    out.reserve(size);
    while (out.size() < size) {
        const std::uint32_t flags = in.u8(at++);
        for (std::uint32_t bit = 0x80; bit != 0 && out.size() < size; bit >>= 1) {
            if (at >= in.size) return {};
            const std::uint32_t a = in.u8(at), b = in.u8(at + 1), c = in.u8(at + 2), d = in.u8(at + 3);
            if ((flags & bit) == 0) {
                out.push_back(static_cast<std::uint8_t>(a));
                ++at;
                continue;
            }
            std::size_t count, distance;
            if (type == 0x10) {
                count = (a >> 4) + 3, distance = (a & 15) << 8 | b, at += 2;
            } else if (a >> 4 == 0) {
                count = ((a & 15) << 4 | b >> 4) + 0x11, distance = (b & 15) << 8 | c, at += 3;
            } else if (a >> 4 == 1) {
                count = ((a & 15) << 12 | b << 4 | c >> 4) + 0x111, distance = (c & 15) << 8 | d, at += 4;
            } else {
                count = (a >> 4) + 1, distance = (a & 15) << 8 | b, at += 2;
            }
            if (++distance > out.size()) return {};
            for (; count != 0 && out.size() < size; --count) out.push_back(out[out.size() - distance]);
        }
    }
    return out;
}

std::string checkBackground(const std::vector<std::uint8_t>& cmpres, const std::string& scene) {
    const std::vector<std::uint8_t> bytes = unpack(cmpres, 0x2000000);
    const Reader file{bytes.data(), bytes.size()};
    std::set<std::string> models;
    if (!file.has(0, "bres") || !folderNames(file, "3DModels(NW4R)", models)) return "Its .cmpres file is damaged.";
    constexpr std::string_view kKey = "Filename: ", kModel = ".rmdl";
    bool any = false;
    for (std::size_t at = scene.find(kKey); at != std::string::npos; at = scene.find(kKey, at)) {
        at += kKey.size();
        std::string name = scene.substr(at, scene.find_first_of("\r\n", at) - at);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.size() <= kModel.size() || name.substr(name.size() - kModel.size()) != kModel) continue;
        name.resize(name.size() - kModel.size());
        any = true;
        if (!models.count(name)) return "Its .cmpres file does not have the model " + name + ".";
    }
    return any ? std::string() : "Its .scene file names no models.";
}

bool hasModel(const std::vector<std::uint8_t>& cmpres, const std::string& model) {
    const std::vector<std::uint8_t> bytes = unpack(cmpres, 0x2000000);
    const Reader file{bytes.data(), bytes.size()};
    std::set<std::string> models;
    return file.has(0, "bres") && folderNames(file, "3DModels(NW4R)", models) && models.count(model) != 0;
}

} // namespace boardfile
