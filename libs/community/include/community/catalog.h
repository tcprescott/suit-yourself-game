// What the community site offers.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace community {

inline constexpr const char* kSite = "https://fortunestreetmodding.github.io/";

struct Entry {
    std::string slug; // its name on the site: letters, digits, "-", "_" and "."
    std::string name;
    std::string description;
    std::string authors;
    std::string version;
    std::int64_t updated = 0;  // milliseconds since 1970
    std::int64_t uploaded = 0;
    bool easy = false; // Easy Rules
    int layouts = 1;
    std::string background;     // the name in the board's settings
    std::string backgroundName; // for people
    std::string backgroundUrl;  // empty for one of the game's own, or one that can't be downloaded
};

// Reads the site's boards.json. Entries that can't be used are left out. Nothing if it is no list of boards.
std::optional<std::vector<Entry>> readCatalog(std::string_view json);

std::string catalogUrl();
std::string pageUrl(const Entry& entry); // for people
std::string boardUrl(const Entry& entry);

// Boards say where their music is, and anyone can submit a board. So only the server that the community keeps its
// music and backgrounds on is allowed.
bool isMediaUrl(const std::string& url);
std::string siteOf(const std::string& url); // "nikkums.io"

// The size that a server names in the headers it answers with. After a redirect, those of the last answer count.
std::optional<std::uint64_t> sizeInHeaders(std::string_view headers);
std::string sizeText(std::uint64_t bytes); // "34.2 MB"

// The newest file of a mod on GameBanana, from its public API.
struct ModFile {
    std::string url;
    std::string version;
    std::uint64_t size = 0;
};
std::string modUrl(int mod);
std::string modPageUrl(int mod); // for people
std::optional<ModFile> readModFile(std::string_view json);

} // namespace community
