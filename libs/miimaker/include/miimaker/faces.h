// Faces to start from.
#pragma once

#include <random>

#include "mii/mii.h"

namespace miimaker {

// A new Mii with a plain face, without a name or an ID.
mii::Mii plain();
// Gives a Mii another face and keeps the rest, such as its name.
void shuffle(mii::Mii& mii, std::mt19937& random);

} // namespace miimaker
