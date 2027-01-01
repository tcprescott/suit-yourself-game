// What the inbox does with words from strangers. See README.md.
#pragma once

#include <map>
#include <optional>
#include <string>

namespace inbox {

// The texts in a JSON object, by name. Other kinds of values are left out. Nothing if it isn't such an object, or not UTF-8.
std::optional<std::map<std::string, std::string>> readJson(const std::string& json);
std::string quoted(const std::string& text);  // As JSON has it.

// Without characters that nobody sees or that turn a line around, and cut to `longest`. Takes UTF-8.
std::string visible(const std::string& text, size_t longest, bool lines = false);
// For GitHub: no mentions, no links to other issues or commits, no pictures, no HTML, and no link that shows another address.
std::string harmless(const std::string& text);
std::string withoutMentions(const std::string& text);

}  // namespace inbox
