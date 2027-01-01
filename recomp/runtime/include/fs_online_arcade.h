// The random numbers that lay out arcade games: the same on every computer in an online match (recomp/docs/online-play.md),
// and in a replay the same as the first time (recomp/docs/match-log.md).
#pragma once

#include "netplay/fair.h"

namespace OnlineArcade {

// An arcade game opens, or is over. Online, `seed` is the same on every computer, and nobody knew it before.
void Begin(const netplay::Hash& seed);
void End();

namespace Choice {    // fs_arcade_choice.cpp: what is drawn once everybody has chosen
void Begin();
}

} // namespace OnlineArcade
