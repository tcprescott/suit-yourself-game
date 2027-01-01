#include <cstdio>
#include <set>

#include "miimaker/faces.h"

static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))

int main() {
    mii::Mii mii = miimaker::plain();
    mii.name = u"Tester";
    mii.id = mii::newId(1700000000, 1);
    CHECK(mii::problem(mii).empty());

    std::mt19937 random{1};
    std::set<int> hair, eyes, mouths;
    for (int i = 0; i < 20000; ++i) {
        mii.female = i % 2 != 0;
        mii.height = static_cast<std::uint8_t>(i % 128);
        miimaker::shuffle(mii, random);
        // A file must keep every part as it is, so nothing was too large for its place.
        const auto bytes = mii::encode(mii);
        CHECK(mii::problem(mii).empty());
        CHECK(mii::encode(mii::decode(bytes.data())) == bytes);
        CHECK(mii::decode(bytes.data()).hairType == mii.hairType);
        for (const mii::Limit& limit : mii::limits())
            CHECK(mii.*limit.field >= limit.min && mii.*limit.field <= limit.max);
        CHECK(mii.name == u"Tester" && mii.female == (i % 2 != 0) && mii.height == i % 128);
        CHECK(!mii.female || (mii.mustacheType == 0 && mii.beardType == 0));
        hair.insert(mii.hairType), eyes.insert(mii.eyeType), mouths.insert(mii.mouthType);
    }
    CHECK(hair.size() == 72 && eyes.size() == 48 && mouths.size() == 24);
    std::printf("%d failed\n", failures);
    return failures != 0;
}
