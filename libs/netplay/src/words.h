// What the public list of rooms doesn't show. The same rules as relay/src/words.ts, so change both.
#pragma once

#include <string>

namespace netplay {

bool isOffensive(const std::string& text);
bool hasContact(const std::string& text, bool numbers = true);
bool hasOddCharacters(const std::string& text);

}  // namespace netplay
