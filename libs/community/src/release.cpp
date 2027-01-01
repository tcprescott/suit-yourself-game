#include "community/release.h"

#include <algorithm>
#include <charconv>

#include "json.h"

namespace community {

std::string Version::text() const {
    return std::to_string(parts[0]) + "." + std::to_string(parts[1]) + "." + std::to_string(parts[2]);
}

std::optional<Version> readVersion(std::string_view text) {
    constexpr std::ptrdiff_t kMostDigits = 5;
    if (text.starts_with('v')) text.remove_prefix(1);
    Version version;
    const char* at = text.data();
    const char* const end = at + text.size();
    for (std::size_t i = 0; i < version.parts.size(); ++i) {
        if (i != 0 && (at == end || *at++ != '.')) return std::nullopt;
        if (at == end || *at < '0' || *at > '9') return std::nullopt; // from_chars takes a minus
        const auto [next, error] = std::from_chars(at, end, version.parts[i]);
        if (error != std::errc() || next - at > kMostDigits) return std::nullopt;
        at = next;
    }
    return at == end ? std::optional(version) : std::nullopt;
}

namespace {
// As installer/build.sh names them.
std::string fileName(const std::string& version, System system) {
    switch (system) {
    case System::Windows: return "SuitYourself-" + version + "-Setup.exe";
    case System::Mac: return "SuitYourself-" + version + ".dmg";
    case System::Linux: break;
    }
    return "SuitYourself-" + version + "-x86_64.AppImage";
}
} // namespace

std::optional<Release> readRelease(std::string_view answer, System system) {
    const auto json = readJson(answer);
    if (!json || (*json)["draft"].flag || (*json)["prerelease"].flag) return std::nullopt;
    const std::string& tag = (*json)["tag_name"].string;
    const auto version = readVersion(tag);
    if (!version) return std::nullopt;
    const auto& files = (*json)["assets"].list;
    const std::string wanted = fileName(version->text(), system);
    if (std::none_of(files.begin(), files.end(), [&](const Json& file) { return file["name"].string == wanted && file["state"].string == "uploaded"; }))
        return std::nullopt;
    return Release{*version, "https://github.com/" SUIT_YOURSELF_RELEASES "/releases/tag/" + tag};
}

} // namespace community
