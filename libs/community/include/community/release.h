// Whether a newer version of Suit Yourself is out, from what GitHub says about its newest release.
#pragma once

#include <array>
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace community {

struct Version {
    std::array<int, 3> parts{};
    auto operator<=>(const Version&) const = default;
    std::string text() const; // "1.2.3"
};

// "1.2.3" or "v1.2.3" and nothing else, so that what is shown or put in an address is only ever numbers.
std::optional<Version> readVersion(std::string_view text);

struct Release {
    Version version;
    std::string page; // where a player gets it, made here and not taken from the answer
};

// The repository with the releases, "owner/name". This is the only place that has it for the look for updates. With "" the game
// asks nobody, and with one that isn't there or isn't public it stays quiet.
#ifndef SUIT_YOURSELF_RELEASES
#define SUIT_YOURSELF_RELEASES "tcprescott/suit-yourself-game"
#endif
inline constexpr bool kHasReleases = sizeof(SUIT_YOURSELF_RELEASES) > 1;
// Where to ask, and the page with the newest release.
inline constexpr const char* kReleaseAddress = "https://api.github.com/repos/" SUIT_YOURSELF_RELEASES "/releases/latest";
inline constexpr const char* kReleasePage = "https://github.com/" SUIT_YOURSELF_RELEASES "/releases/latest";

enum class System { Windows, Mac, Linux };

// Reads the answer of kReleaseAddress. Nothing if it can't be read, or if the release has no file for this system,
// such as while its Mac version is still to come.
std::optional<Release> readRelease(std::string_view answer, System system);

} // namespace community
