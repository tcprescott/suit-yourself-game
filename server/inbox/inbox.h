// The inbox for problem reports from the game: a part of the server's program, but a process of its own. See README.md.
#pragma once

#include <vector>

#include "netplay/server.h"

namespace inbox {

std::vector<netplay::WebFile> pages();  // From public/.
int run(int argc, char** argv);         // "roomserver inbox OPTIONS", with what comes after "inbox".

}  // namespace inbox
