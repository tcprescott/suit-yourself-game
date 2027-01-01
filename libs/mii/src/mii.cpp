#include "mii/mii.h"

#include <algorithm>

namespace mii {
namespace {

// The bits of a Mii are packed into big-endian 16-bit words: a word's offset, and the lowest bit and width in it.
struct Bits {
    std::size_t word;
    int shift, width;
};

unsigned load(const std::uint8_t* b, Bits at) {
    const unsigned word = b[at.word] << 8 | b[at.word + 1];
    return word >> at.shift & ((1u << at.width) - 1);
}

void store(std::uint8_t* b, Bits at, unsigned value) {
    const unsigned mask = ((1u << at.width) - 1) << at.shift;
    const unsigned word = ((b[at.word] << 8 | b[at.word + 1]) & ~mask) | (value << at.shift & mask);
    b[at.word] = static_cast<std::uint8_t>(word >> 8);
    b[at.word + 1] = static_cast<std::uint8_t>(word);
}

struct Part {
    std::uint8_t Mii::*field;
    Bits at;
};
struct Flag {
    bool Mii::*field;
    Bits at;
};

constexpr Flag kFlags[] = {
    {&Mii::female, {0x00, 14, 1}},   {&Mii::favorite, {0x00, 0, 1}}, {&Mii::noMingle, {0x20, 2, 1}},
    {&Mii::hairFlipped, {0x22, 5, 1}}, {&Mii::mole, {0x34, 15, 1}},
};

constexpr Part kParts[] = {
    {&Mii::birthMonth, {0x00, 10, 4}},  {&Mii::birthDay, {0x00, 5, 5}},      {&Mii::favoriteColor, {0x00, 1, 4}},
    {&Mii::height, {0x16, 8, 8}},       {&Mii::build, {0x16, 0, 8}},
    {&Mii::faceShape, {0x20, 13, 3}},   {&Mii::skinColor, {0x20, 10, 3}},    {&Mii::faceFeature, {0x20, 6, 4}},
    {&Mii::hairType, {0x22, 9, 7}},     {&Mii::hairColor, {0x22, 6, 3}},
    {&Mii::browType, {0x24, 11, 5}},    {&Mii::browRotation, {0x24, 6, 5}},
    {&Mii::browColor, {0x26, 13, 3}},   {&Mii::browSize, {0x26, 9, 4}},      {&Mii::browY, {0x26, 4, 5}},
    {&Mii::browX, {0x26, 0, 4}},
    {&Mii::eyeType, {0x28, 10, 6}},     {&Mii::eyeRotation, {0x28, 5, 5}},   {&Mii::eyeY, {0x28, 0, 5}},
    {&Mii::eyeColor, {0x2A, 13, 3}},    {&Mii::eyeSize, {0x2A, 9, 4}},       {&Mii::eyeX, {0x2A, 5, 4}},
    {&Mii::noseType, {0x2C, 12, 4}},    {&Mii::noseSize, {0x2C, 8, 4}},      {&Mii::noseY, {0x2C, 3, 5}},
    {&Mii::mouthType, {0x2E, 11, 5}},   {&Mii::mouthColor, {0x2E, 9, 2}},    {&Mii::mouthSize, {0x2E, 5, 4}},
    {&Mii::mouthY, {0x2E, 0, 5}},
    {&Mii::glassesType, {0x30, 12, 4}}, {&Mii::glassesColor, {0x30, 9, 3}},  {&Mii::glassesSize, {0x30, 5, 4}},
    {&Mii::glassesY, {0x30, 0, 5}},
    {&Mii::mustacheType, {0x32, 14, 2}}, {&Mii::beardType, {0x32, 12, 2}},   {&Mii::facialHairColor, {0x32, 9, 3}},
    {&Mii::mustacheSize, {0x32, 5, 4}}, {&Mii::mustacheY, {0x32, 0, 5}},
    {&Mii::moleSize, {0x34, 11, 4}},    {&Mii::moleY, {0x34, 6, 5}},         {&Mii::moleX, {0x34, 1, 5}},
};

constexpr std::size_t kName = 0x02, kId = 0x18, kCreator = 0x36;

std::u16string loadText(const std::uint8_t* b) {
    std::u16string text;
    for (std::size_t i = 0; i < kNameLength; ++i) {
        const auto unit = static_cast<char16_t>(b[2 * i] << 8 | b[2 * i + 1]);
        if (unit == 0) break;
        text += unit;
    }
    return text;
}

void storeText(std::uint8_t* b, const std::u16string& text) {
    for (std::size_t i = 0; i < kNameLength; ++i) {
        const char16_t unit = i < text.size() ? text[i] : u'\0';
        b[2 * i] = static_cast<std::uint8_t>(unit >> 8);
        b[2 * i + 1] = static_cast<std::uint8_t>(unit);
    }
}

bool birthdayExists(int month, int day) {
    if (month == 0 && day == 0) return true;
    static constexpr int days[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month >= 1 && month <= 12 && day >= 1 && day <= days[month - 1];
}

bool temporary(const MiiId& id) { return id[0] & 0x20; }
// The Miis with gold trousers that Nintendo gave out.
bool special(const MiiId& id) { return !(id[0] & 0x80); }
bool empty(const MiiId& id) {
    return std::all_of(id.begin(), id.end(), [](std::uint8_t b) { return b == 0; });
}

std::string describe(const Mii& mii) { return mii.name.empty() ? "A Mii without a name" : toUtf8(mii.name); }

} // namespace

const std::vector<Limit>& limits() {
    static const std::vector<Limit> all = {
        {"favorite color", &Mii::favoriteColor, 0, 11},
        // The game shows a height or build of 128 as 127, and accepts it.
        {"height", &Mii::height, 0, 128},
        {"build", &Mii::build, 0, 128},
        {"face shape", &Mii::faceShape, 0, 7},
        {"skin color", &Mii::skinColor, 0, 5},
        {"face feature", &Mii::faceFeature, 0, 11},
        {"hair", &Mii::hairType, 0, 71},
        {"hair color", &Mii::hairColor, 0, 7},
        {"eyebrows", &Mii::browType, 0, 23},
        {"eyebrow rotation", &Mii::browRotation, 0, 11},
        {"eyebrow color", &Mii::browColor, 0, 7},
        {"eyebrow size", &Mii::browSize, 0, 8},
        {"eyebrow height", &Mii::browY, 3, 18},
        {"eyebrow spacing", &Mii::browX, 0, 12},
        {"eyes", &Mii::eyeType, 0, 47},
        {"eye rotation", &Mii::eyeRotation, 0, 7},
        {"eye height", &Mii::eyeY, 0, 18},
        {"eye color", &Mii::eyeColor, 0, 5},
        {"eye size", &Mii::eyeSize, 0, 7},
        {"eye spacing", &Mii::eyeX, 0, 12},
        {"nose", &Mii::noseType, 0, 11},
        {"nose size", &Mii::noseSize, 0, 8},
        {"nose height", &Mii::noseY, 0, 18},
        {"mouth", &Mii::mouthType, 0, 23},
        {"mouth color", &Mii::mouthColor, 0, 2},
        {"mouth size", &Mii::mouthSize, 0, 8},
        {"mouth height", &Mii::mouthY, 0, 18},
        {"glasses", &Mii::glassesType, 0, 8},
        {"glasses color", &Mii::glassesColor, 0, 5},
        {"glasses size", &Mii::glassesSize, 0, 7},
        {"glasses height", &Mii::glassesY, 0, 20},
        {"mustache", &Mii::mustacheType, 0, 3},
        {"beard", &Mii::beardType, 0, 3},
        {"facial hair color", &Mii::facialHairColor, 0, 7},
        {"mustache size", &Mii::mustacheSize, 0, 8},
        {"mustache height", &Mii::mustacheY, 0, 16},
        {"mole size", &Mii::moleSize, 0, 8},
        {"mole height", &Mii::moleY, 0, 30},
        {"mole position", &Mii::moleX, 0, 16},
    };
    return all;
}

Mii decode(const std::uint8_t* b) {
    Mii mii;
    for (const Flag& flag : kFlags) mii.*flag.field = load(b, flag.at) != 0;
    for (const Part& part : kParts) mii.*part.field = static_cast<std::uint8_t>(load(b, part.at));
    mii.name = loadText(b + kName);
    mii.creator = loadText(b + kCreator);
    std::copy_n(b + kId, mii.id.size(), mii.id.begin());
    return mii;
}

std::array<std::uint8_t, kMiiSize> encode(const Mii& mii) {
    std::array<std::uint8_t, kMiiSize> bytes{};
    std::uint8_t* const b = bytes.data();
    for (const Flag& flag : kFlags) store(b, flag.at, mii.*flag.field);
    for (const Part& part : kParts) store(b, part.at, mii.*part.field);
    storeText(b + kName, mii.name);
    storeText(b + kCreator, mii.creator);
    std::copy(mii.id.begin(), mii.id.end(), b + kId);
    return bytes;
}

std::string problem(const Mii& mii) {
    if (empty(mii.id)) return "it has no ID";
    if (temporary(mii.id)) return "its ID is a temporary one";
    if (mii.name.empty()) return "it has no name";
    for (const Limit& limit : limits())
        if (mii.*limit.field < limit.min || mii.*limit.field > limit.max)
            return std::string("its ") + limit.name + " is not one the Wii has";
    if (!birthdayExists(mii.birthMonth, mii.birthDay)) return "its birthday is not a real date";
    if (special(mii.id) && !mii.noMingle) return "it is a special Mii that is allowed to mingle";
    return {};
}

MiiId newId(std::uint64_t unixSeconds, std::uint32_t console) {
    constexpr std::uint64_t start = 1136073600;  // 2006-01-01, in steps of 4 seconds
    const std::uint64_t steps = unixSeconds > start ? (unixSeconds - start) / 4 : 0;
    const std::uint32_t words[] = {0x80000000u | static_cast<std::uint32_t>(steps & 0x0FFFFFFF), console};
    MiiId id{};
    for (std::size_t i = 0; i < id.size(); ++i) id[i] = static_cast<std::uint8_t>(words[i / 4] >> (24 - 8 * (i % 4)));
    return id;
}

bool usableId(const MiiId& id) { return !empty(id) && !temporary(id); }

std::uint16_t checksum(const std::uint8_t* data, std::size_t size) {
    // CRC-16 with polynomial 0x1021 that starts at 0.
    unsigned crc = 0;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i] << 8;
        for (int bit = 0; bit < 8; ++bit) crc = (crc << 1 ^ (crc & 0x8000 ? 0x1021 : 0)) & 0xFFFF;
    }
    return static_cast<std::uint16_t>(crc);
}

std::string toUtf8(const std::u16string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        std::uint32_t c = text[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00u);
        else if (c >= 0xD800 && c < 0xE000)
            c = 0xFFFD;
        if (c < 0x80) {
            out += static_cast<char>(c);
            continue;
        }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        out += static_cast<char>((0xFF00 >> (more + 1) & 0xFF) | c >> (6 * more));
        for (int k = more - 1; k >= 0; --k) out += static_cast<char>(0x80 | (c >> (6 * k) & 0x3F));
    }
    return out;
}

std::u16string fromUtf8(const std::string& text) {
    std::u16string out;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<std::uint8_t>(text[i++]);
        const int more = lead < 0x80 ? 0 : lead >= 0xC2 && lead < 0xE0 ? 1 : lead >= 0xE0 && lead < 0xF0 ? 2
                         : lead >= 0xF0 && lead < 0xF5 ? 3 : -1;
        std::uint32_t c = more <= 0 ? lead : lead & (0x3Fu >> more);
        bool good = more >= 0;
        for (int k = 0; good && k < more; ++k) {
            good = i < text.size() && (static_cast<std::uint8_t>(text[i]) & 0xC0) == 0x80;
            if (good) c = c << 6 | (static_cast<std::uint8_t>(text[i++]) & 0x3F);
        }
        static constexpr std::uint32_t least[] = {0, 0x80, 0x800, 0x10000};
        if (!good || c < least[more] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
        if (c >= 0x10000) {
            out += static_cast<char16_t>(0xD800 + ((c - 0x10000) >> 10));
            out += static_cast<char16_t>(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            out += static_cast<char16_t>(c);
        }
    }
    return out;
}

ReadResult read(const Bytes& data) {
    ReadResult result;
    const auto take = [&result](const std::uint8_t* bytes) {
        Mii mii = decode(bytes);
        Mii check = mii;
        if (!usableId(check.id)) check.id = newId(0, 1);
        const std::string why = problem(check);
        if (why.empty()) result.miis.push_back(std::move(mii));
        else result.skipped.push_back(describe(mii) + ": " + why);
    };
    if (data.size() == kMiiSize) {
        take(data.data());
    } else if (data.size() == kMiiSize + 2) {
        if (checksum(data.data(), data.size()) != 0) result.error = "The file is damaged: its checksum is wrong.";
        else take(data.data());
    } else if (data.size() >= Database::kHeaderSize && std::equal(data.begin(), data.begin() + 4, "RNOD")) {
        if (!Database::open(data)) {
            result.error = "The Mii database is damaged: its checksum is wrong.";
            return result;
        }
        for (std::size_t slot = 0; slot < Database::kSlots; ++slot) {
            const std::uint8_t* const bytes = data.data() + 4 + slot * kMiiSize;
            if (std::any_of(bytes + kId, bytes + kId + sizeof(MiiId), [](std::uint8_t b) { return b != 0; })) take(bytes);
        }
    } else {
        result.error = "This is not a Wii Mii file or a Wii Mii database.";
    }
    return result;
}

} // namespace mii
