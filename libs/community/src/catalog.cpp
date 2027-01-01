#include "community/catalog.h"

#include <algorithm>
#include <charconv>
#include <set>
#include <cmath>
#include <cstdio>

#include "json.h"

namespace community {
namespace {

bool isPlain(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
}

bool isSlug(const std::string& s) {
    return !s.empty() && s.size() <= 100 && s.front() != '.' && s.back() != '.' && std::all_of(s.begin(), s.end(), isPlain);
}

// One line of text for the screen.
std::string line(const std::string& s, std::size_t most) {
    std::string out;
    for (const char c : s) {
        const bool blank = static_cast<unsigned char>(c) <= ' ';
        if (blank && (out.empty() || out.back() == ' ')) continue;
        out += blank ? ' ' : c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > most) {
        out.resize(most);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty()) out.pop_back();
        out += "...";
    }
    return out;
}

std::int64_t time(const Json& value) {
    const double t = value.num();
    return t > 0 && t < 1e14 ? static_cast<std::int64_t>(t) : 0;
}

} // namespace

std::string catalogUrl() { return std::string(kSite) + "boards.json"; }
std::string pageUrl(const Entry& entry) { return std::string(kSite) + "boards/" + entry.slug; }
std::string boardUrl(const Entry& entry) { return pageUrl(entry) + ".zip"; }

bool isMediaUrl(const std::string& url) {
    constexpr std::string_view kServer = "https://nikkums.io/cswt/";
    if (url.size() > 300 || url.rfind(kServer, 0) != 0 || url.find("..") != std::string::npos) return false;
    return std::all_of(url.begin() + static_cast<std::ptrdiff_t>(kServer.size()), url.end(),
                       [](char c) { return isPlain(c) || c == '/' || c == '%'; });
}

std::string siteOf(const std::string& url) {
    const auto start = url.find("://");
    return start == std::string::npos ? "" : url.substr(start + 3, url.find('/', start + 3) - start - 3);
}

std::optional<std::uint64_t> sizeInHeaders(std::string_view headers) {
    constexpr std::string_view kName = "content-length:";
    std::optional<std::uint64_t> size;
    while (!headers.empty()) {
        std::string_view one = headers.substr(0, headers.find('\n'));
        headers.remove_prefix(std::min(headers.size(), one.size() + 1));
        if (one.rfind("HTTP/", 0) == 0) size.reset();
        if (one.size() <= kName.size() || !std::equal(kName.begin(), kName.end(), one.begin(), [](char a, char b) {
                return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b + 32) : b);
            })) continue;
        one.remove_prefix(kName.size());
        while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
        std::uint64_t value = 0;
        if (std::from_chars(one.data(), one.data() + one.size(), value).ec == std::errc()) size = value;
    }
    return size;
}

std::string sizeText(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f MB", std::max(0.1, static_cast<double>(bytes) / 1e6));
    return text;
}

std::optional<std::vector<Entry>> readCatalog(std::string_view json) {
    auto file = readJson(json);
    // The site writes the list as text inside of JSON, which may well be an accident. Either form will do.
    if (file && file->type == Json::Type::String) file = readJson(file->string);
    if (!file || file->type != Json::Type::List) return std::nullopt;
    std::vector<Entry> entries;
    std::set<std::string> slugs;
    for (const Json& board : file->list) {
        Entry e;
        e.slug = board["slug"].text();
        e.name = line(board["nameEn"].text(), 80);
        if (!isSlug(e.slug) || e.name.empty()) continue;
        // A few boards share an address, and the site then serves the first of them.
        if (!slugs.insert(e.slug).second) continue;
        e.description = line(board["descEn"].text(), 600);
        for (const Json& author : board["authors"].list) {
            const std::string name = line(author["name"].text(), 60);
            if (!name.empty() && e.authors.size() < 200) e.authors += (e.authors.empty() ? "" : ", ") + name;
        }
        e.version = line(board["currentVersion"].text(), 20);
        e.updated = time(board["lastUpdated"]);
        e.uploaded = time(board["uploadDate"]);
        e.easy = board["ruleSet"].text() == "Easy";
        e.layouts = std::max(1, static_cast<int>(std::min<std::size_t>(board["frbFiles"].list.size(), 999)));
        e.background = board["background"].text();
        const Json& background = board["backgroundData"];
        e.backgroundName = line(background["name"].text(), 60);
        const Json& download = background["download"];
        for (const Json& url : download.list)
            if (e.backgroundUrl.empty() && isMediaUrl(url.text())) e.backgroundUrl = url.text();
        if (e.backgroundUrl.empty() && isMediaUrl(download.text())) e.backgroundUrl = download.text();
        entries.push_back(std::move(e));
    }
    if (entries.empty()) return std::nullopt;
    return entries;
}

std::string modUrl(int mod) { return "https://gamebanana.com/apiv11/Mod/" + std::to_string(mod) + "/ProfilePage"; }
std::string modPageUrl(int mod) { return "https://gamebanana.com/mods/" + std::to_string(mod); }

std::optional<ModFile> readModFile(std::string_view json) {
    const auto file = readJson(json);
    if (!file) return std::nullopt;
    std::optional<ModFile> newest;
    double added = -1;
    for (const Json& one : (*file)["_aFiles"].list) {
        const std::string url = one["_sDownloadUrl"].text();
        constexpr std::string_view kDownload = "https://gamebanana.com/dl/";
        if (url.rfind(kDownload, 0) != 0 || url.size() == kDownload.size() || url.size() > 60 ||
            url.find_first_not_of("0123456789", kDownload.size()) != std::string::npos ||
            one["_bIsArchived"].flag || one["_tsDateAdded"].num() <= added) continue;
        const std::string name = one["_sFile"].text();
        if (name.size() < 4 || name.compare(name.size() - 4, 4, ".zip") != 0) continue;
        added = one["_tsDateAdded"].num();
        const double size = one["_nFilesize"].num();
        newest = ModFile{url, line(one["_sVersion"].text(), 20), size > 0 && size < 1e12 ? static_cast<std::uint64_t>(size) : 0};
        if (newest->version.empty()) newest->version = line((*file)["_sVersion"].text(), 20);
    }
    return newest;
}

} // namespace community
