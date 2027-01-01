#include <algorithm>

#include "mii/mii.h"

namespace mii {
namespace {
constexpr std::size_t kMiis = 4;
constexpr std::size_t kHidden = 0x1D00;         // the Miis met from other consoles: a table, then their data
constexpr std::size_t kHiddenEntries = 10000, kHiddenEntrySize = 12;
constexpr std::size_t kChecksum = Database::kHeaderSize - 2;
} // namespace

Database::Database() : data_(kFileSize) {
    std::copy_n("RNOD", 4, data_.begin());
    data_[0x1CEC] = 0x80;  // Miis do not travel to other consoles
    std::copy_n("RNHD", 4, data_.begin() + kHidden);
    std::fill_n(data_.begin() + kHidden + 4, 4, std::uint8_t{0xFF});  // first and last: none
    for (std::size_t i = 0; i < kHiddenEntries; ++i)  // each entry ends in its neighbours: none
        for (std::size_t k = 0; k < 4; ++k) data_[kHidden + 8 + i * kHiddenEntrySize + 8 + k] = k % 2 ? 0xFF : 0x7F;
    seal();
}

std::optional<Database> Database::open(const Bytes& data) {
    if (data.size() < kHeaderSize || !std::equal(data.begin(), data.begin() + 4, "RNOD") ||
        checksum(data.data(), kHeaderSize) != 0)
        return std::nullopt;
    Database database;
    database.data_ = data;
    return database;
}

bool Database::slotIsFree(std::size_t slot) const {
    const auto id = decode(data_.data() + kMiis + slot * kMiiSize).id;
    return std::all_of(id.begin(), id.end(), [](std::uint8_t b) { return b == 0; });
}

std::optional<Mii> Database::get(std::size_t slot) const {
    if (slot >= kSlots || slotIsFree(slot)) return std::nullopt;
    Mii mii = decode(data_.data() + kMiis + slot * kMiiSize);
    if (!problem(mii).empty()) return std::nullopt;
    return mii;
}

std::size_t Database::count() const {
    std::size_t total = 0;
    for (std::size_t slot = 0; slot < kSlots; ++slot) total += get(slot).has_value();
    return total;
}

bool Database::contains(const MiiId& id) const {
    for (std::size_t slot = 0; slot < kSlots; ++slot) {
        const auto mii = get(slot);
        if (mii && mii->id == id) return true;
    }
    return false;
}

std::optional<std::size_t> Database::add(const Mii& mii) {
    for (std::size_t slot = 0; slot < kSlots; ++slot)
        if (slotIsFree(slot)) {
            set(slot, mii);
            return slot;
        }
    return std::nullopt;
}

void Database::set(std::size_t slot, const Mii& mii) {
    if (slot >= kSlots) return;
    const auto bytes = encode(mii);
    std::copy(bytes.begin(), bytes.end(), data_.begin() + static_cast<std::ptrdiff_t>(kMiis + slot * kMiiSize));
    seal();
}

void Database::remove(std::size_t slot) {
    if (slot >= kSlots) return;
    std::fill_n(data_.begin() + static_cast<std::ptrdiff_t>(kMiis + slot * kMiiSize), kMiiSize, std::uint8_t{0});
    seal();
}

void Database::seal() {
    const std::uint16_t crc = checksum(data_.data(), kChecksum);
    data_[kChecksum] = static_cast<std::uint8_t>(crc >> 8);
    data_[kChecksum + 1] = static_cast<std::uint8_t>(crc);
}

} // namespace mii
