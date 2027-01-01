// Wii Miis: one Mii, the files a Mii is saved in, and the Wii's Mii database (RFL_DB.dat).
// Nothing here throws on bad input.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mii {

constexpr std::size_t kMiiSize = 74;       // as stored in the database, a .mii and a .mae
constexpr std::size_t kNameLength = 10;    // UTF-16 units, also for the creator's name

using MiiId = std::array<std::uint8_t, 8>;

// Everything about a Mii, with the numbers the Wii uses. `limits()` has the largest value of each part.
struct Mii {
    bool female = false;
    std::uint8_t birthMonth = 0, birthDay = 0;  // 0 and 0 when not given
    std::uint8_t favoriteColor = 0;             // red, orange, yellow, light green, green, blue, light blue, pink,
                                                // purple, brown, white, black
    bool favorite = false;
    std::u16string name, creator;
    std::uint8_t height = 64, build = 64;       // 0 to 127
    MiiId id{};                                 // see newId()
    std::uint8_t faceShape = 0, skinColor = 0, faceFeature = 0;
    bool noMingle = false;
    std::uint8_t hairType = 0, hairColor = 0;
    bool hairFlipped = false;
    std::uint8_t browType = 0, browRotation = 0, browColor = 0, browSize = 0, browY = 10, browX = 0;
    std::uint8_t eyeType = 0, eyeRotation = 0, eyeY = 0, eyeColor = 0, eyeSize = 0, eyeX = 0;
    std::uint8_t noseType = 0, noseSize = 0, noseY = 0;
    std::uint8_t mouthType = 0, mouthColor = 0, mouthSize = 0, mouthY = 0;
    std::uint8_t glassesType = 0, glassesColor = 0, glassesSize = 0, glassesY = 0;
    std::uint8_t mustacheType = 0, beardType = 0, facialHairColor = 0, mustacheSize = 0, mustacheY = 0;
    bool mole = false;
    std::uint8_t moleSize = 0, moleY = 0, moleX = 0;
};

using Bytes = std::vector<std::uint8_t>;

Mii decode(const std::uint8_t* bytes);                    // reads kMiiSize bytes
std::array<std::uint8_t, kMiiSize> encode(const Mii& mii); // names longer than kNameLength are cut

// Why a game would refuse this Mii, or empty if it would not. The same rules as the Wii's own Mii library.
std::string problem(const Mii& mii);

// The numbers a part may have, for an editor.
struct Limit {
    const char* name;
    std::uint8_t Mii::*field;
    std::uint8_t min, max;
};
const std::vector<Limit>& limits();

// An ID for a new Mii, made on `console` (any number that stays the same on one computer).
MiiId newId(std::uint64_t unixSeconds, std::uint32_t console);
bool usableId(const MiiId& id);  // false for an empty ID, and for the temporary kind games refuse

std::uint16_t checksum(const std::uint8_t* data, std::size_t size);

std::string toUtf8(const std::u16string& text);
std::u16string fromUtf8(const std::string& text);

struct ReadResult {
    std::vector<Mii> miis;
    std::vector<std::string> skipped;  // one line for each Mii that was left out, and why
    std::string error;                 // why the file could not be read, or empty
};
// Reads a Mii file (.mii, .mae, .miigx, .rcd, .rsd) or a whole Mii database (RFL_DB.dat), told apart by what is
// in it. Every Mii it returns can be used, though one with a bad ID needs a new one; see usableId().
ReadResult read(const Bytes& data);

// The Mii database a Wii keeps in /shared2/menu/FaceLib/RFL_DB.dat. Parts this class does not know are kept.
class Database {
public:
    static constexpr std::size_t kSlots = 100;
    static constexpr std::size_t kHeaderSize = 0x1F1E0;  // what games load
    static constexpr std::size_t kFileSize = 0xBE6C0;

    Database();  // an empty one
    static std::optional<Database> open(const Bytes& data);  // empty if it is damaged or not a database

    std::optional<Mii> get(std::size_t slot) const;  // empty for a free slot, or a Mii that games refuse
    std::size_t count() const;                       // Miis that games show
    bool contains(const MiiId& id) const;

    // Puts a Mii in the first free slot and returns the slot, or nothing when all are taken.
    std::optional<std::size_t> add(const Mii& mii);
    void set(std::size_t slot, const Mii& mii);
    void remove(std::size_t slot);

    const Bytes& bytes() const { return data_; }  // the file, with a correct checksum

private:
    bool slotIsFree(std::size_t slot) const;
    void seal();
    Bytes data_;
};

} // namespace mii
