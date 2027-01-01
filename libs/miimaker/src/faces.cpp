#include "miimaker/faces.h"

namespace miimaker {

mii::Mii plain() {
    mii::Mii m;
    m.favoriteColor = 5;
    m.hairType = 33;
    m.hairColor = 1;
    m.browType = 6;
    m.browColor = 1;
    m.browRotation = 4;
    m.browSize = 4;
    m.browY = 10;
    m.browX = 2;
    m.eyeType = 2;
    m.eyeRotation = 4;
    m.eyeSize = 4;
    m.eyeY = 12;
    m.eyeX = 2;
    m.noseType = 1;
    m.noseSize = 4;
    m.noseY = 9;
    m.mouthType = 21;
    m.mouthSize = 4;
    m.mouthY = 13;
    m.glassesSize = 4;
    m.glassesY = 10;
    m.mustacheSize = 4;
    m.mustacheY = 10;
    m.moleSize = 4;
    m.moleY = 20;
    m.moleX = 2;
    return m;
}

void shuffle(mii::Mii& mii, std::mt19937& random) {
    const auto below = [&random](int count) {
        return static_cast<std::uint8_t>(std::uniform_int_distribution<int>(0, count - 1)(random));
    };
    // Mostly the usual value, and sometimes a little more or less.
    const auto near = [&below](std::uint8_t usual) { return static_cast<std::uint8_t>(usual + below(3) - 1); };
    const auto chance = [&below](int percent) { return below(100) < percent; };

    const mii::Mii old = mii;
    mii = plain();
    mii.name = old.name;
    mii.creator = old.creator;
    mii.id = old.id;
    mii.birthMonth = old.birthMonth;
    mii.birthDay = old.birthDay;
    mii.favorite = old.favorite;
    mii.noMingle = old.noMingle;
    mii.female = old.female;
    mii.favoriteColor = old.favoriteColor;
    mii.height = old.height;
    mii.build = old.build;

    mii.faceShape = below(8);
    mii.skinColor = below(6);
    mii.faceFeature = chance(30) ? below(12) : std::uint8_t{0};
    mii.hairType = below(72);
    mii.hairColor = below(8);
    mii.hairFlipped = chance(50);
    mii.browType = below(24);
    mii.browColor = mii.hairColor;
    mii.browY = near(mii.browY);
    mii.eyeType = below(48);
    mii.eyeColor = below(6);
    mii.eyeSize = near(mii.eyeSize);
    mii.noseType = below(12);
    mii.noseSize = near(mii.noseSize);
    mii.mouthType = below(24);
    mii.mouthColor = below(3);
    mii.mouthSize = near(mii.mouthSize);
    if (chance(20)) mii.glassesType = static_cast<std::uint8_t>(1 + below(8));
    mii.glassesColor = below(6);
    if (!mii.female && chance(20)) mii.mustacheType = below(4);
    if (!mii.female && chance(20)) mii.beardType = below(4);
    mii.facialHairColor = mii.hairColor;
    mii.mole = chance(8);
}

} // namespace miimaker
