// The little JSON that party mode needs. Phones may only send one flat object of texts and whole numbers.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace party {

struct Message {
    std::map<std::string, std::string> texts;
    std::map<std::string, int> numbers;

    std::string text(const std::string& name) const;            // empty when missing
    int number(const std::string& name, int otherwise = -1) const;
};

// Nothing when it is anything else than such an object: nested, broken, too many entries, not UTF-8.
std::optional<Message> readMessage(std::string_view text);

// A text with its quotes. Bytes that are not UTF-8 are left out, and so are control characters except line breaks.
std::string quote(std::string_view text);

bool isUtf8(std::string_view text);

} // namespace party
