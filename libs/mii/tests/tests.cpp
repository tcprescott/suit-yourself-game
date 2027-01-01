#include <algorithm>
#include <cstdio>
#include <random>

#include "mii/mii.h"

using namespace mii;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))

static Mii sample(std::uint32_t number = 1) {
    Mii mii;
    mii.name = u"Tester";
    mii.creator = u"Ünï";
    mii.id = newId(1700000000, number);
    mii.female = true;
    mii.birthMonth = 2, mii.birthDay = 29;
    mii.favoriteColor = 11;
    mii.hairType = 71, mii.hairFlipped = true;
    mii.browY = 10;
    mii.mole = true, mii.moleX = 16, mii.moleY = 30;
    return mii;
}

static void encoding() {
    const auto bytes = encode(sample());
    CHECK(encode(decode(bytes.data())) == bytes);
    CHECK(bytes[0] == (0x40 | 2 << 2 | 29 >> 3) && bytes[1] == ((29 & 7) << 5 | 11 << 1));
    CHECK(bytes[0x02] == 0 && bytes[0x03] == 'T');
    CHECK(bytes[0x22] == 71 << 1 && bytes[0x23] == 0x20);
    CHECK(decode(bytes.data()).creator == u"Ünï");

    // Every part has its own bits, and limits() names each one an editor can change.
    for (const Limit& limit : limits()) {
        Mii mii = sample();
        mii.*limit.field = limit.max;
        CHECK(problem(mii).empty());
        const Mii back = decode(encode(mii).data());
        for (const Limit& other : limits()) CHECK(back.*other.field == mii.*other.field);
        if (limit.min > 0) {
            mii.*limit.field = static_cast<std::uint8_t>(limit.min - 1);
            CHECK(!problem(mii).empty());
        }
    }

    Mii longName = sample();
    longName.name = u"ABCDEFGHIJKLMN";
    CHECK(decode(encode(longName).data()).name == u"ABCDEFGHIJ");
}

static void problems() {
    CHECK(problem(sample()).empty());
    Mii mii = sample();
    mii.name.clear();
    CHECK(!problem(mii).empty());
    mii = sample(), mii.birthDay = 30;
    CHECK(!problem(mii).empty());
    mii = sample(), mii.birthMonth = 0;
    CHECK(!problem(mii).empty());
    mii = sample(), mii.id = {};
    CHECK(!problem(mii).empty() && !usableId(mii.id));
    mii = sample(), mii.id[0] |= 0x20;
    CHECK(!problem(mii).empty() && !usableId(mii.id));
    mii = sample(), mii.id[0] &= 0x7F;
    CHECK(!problem(mii).empty());
    mii.noMingle = true;
    CHECK(problem(mii).empty());
    CHECK(newId(1700000000, 1) != newId(1700000004, 1));
    CHECK(usableId(newId(0, 0)) && usableId(newId(~0ull, 0)));
}

static void files() {
    const auto bytes = encode(sample());
    Bytes file(bytes.begin(), bytes.end());
    CHECK(read(file).miis.size() == 1 && read(file).error.empty());
    const std::uint16_t crc = checksum(file.data(), file.size());
    file.push_back(static_cast<std::uint8_t>(crc >> 8));
    file.push_back(static_cast<std::uint8_t>(crc));
    CHECK(read(file).miis.size() == 1);
    file[5] ^= 1;
    CHECK(read(file).miis.empty() && !read(file).error.empty());

    Mii bad = sample();
    bad.noseType = 15;
    const auto refused = encode(bad);
    const ReadResult result = read(Bytes(refused.begin(), refused.end()));
    CHECK(result.miis.empty() && result.skipped.size() == 1 && result.skipped[0].find("Tester") == 0);

    // One with a temporary ID is still good after it gets a new one.
    Mii moved = sample();
    moved.id[0] |= 0x20;
    const auto temporary = encode(moved);
    CHECK(read(Bytes(temporary.begin(), temporary.end())).miis.size() == 1);

    std::mt19937 random(1);
    for (std::size_t size : {0, 1, 4, 73, 75, 77, 0x1F1DF, 0x1F1E0}) {
        Bytes junk(size);
        for (auto& b : junk) b = static_cast<std::uint8_t>(random());
        CHECK(!read(junk).error.empty());
        if (size >= 4) std::copy_n("RNOD", 4, junk.begin());
        CHECK(!read(junk).error.empty());
    }
}

static void database() {
    Database db;
    CHECK(db.bytes().size() == Database::kFileSize && db.count() == 0);
    CHECK(Database::open(db.bytes()).has_value());
    for (std::uint32_t i = 0; i < Database::kSlots; ++i) CHECK(db.add(sample(i)) == std::optional<std::size_t>(i));
    CHECK(!db.add(sample(200)));
    CHECK(db.count() == 100 && db.contains(sample(99).id) && !db.contains(sample(100).id));
    db.remove(40);
    CHECK(db.count() == 99 && !db.get(40) && db.add(sample(300)) == std::optional<std::size_t>(40));
    const auto again = Database::open(db.bytes());
    CHECK(again && again->get(40)->id == sample(300).id);
    CHECK(read(db.bytes()).miis.size() == 100);
    Bytes damaged = db.bytes();
    damaged[1000] ^= 4;
    CHECK(!Database::open(damaged) && !read(damaged).error.empty());
    // What games keep behind the header stays.
    Bytes more = db.bytes();
    more.back() = 7;
    auto kept = Database::open(more);
    kept->remove(0);
    CHECK(kept->bytes().back() == 7);
}

static void text() {
    for (const char* s : {"", "Mii", "\u00e9\u3042", "\U0001F600"}) CHECK(toUtf8(fromUtf8(s)) == s);
    CHECK(fromUtf8("\xFF") == u"\uFFFD" && fromUtf8("\xE3\x81") == u"\uFFFD");
    CHECK(toUtf8(std::u16string(1, u'\xD800')) == "\uFFFD");
}

int main() {
    encoding();
    problems();
    files();
    database();
    text();
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures != 0;
}
