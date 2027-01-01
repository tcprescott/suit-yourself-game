// Packs a text the way gzip does, for sending it.
#pragma once

#include <string>
#include <string_view>

namespace community {

// Empty if there is no memory for it.
std::string Gzip(std::string_view text);

} // namespace community
