// A small JSON reader for what comes from the internet.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace community {

struct Json {
    enum class Type { Null, Bool, Number, String, List, Object };
    Type type = Type::Null;
    bool flag = false;
    double number = 0;
    std::string string;
    std::vector<Json> list;
    std::map<std::string, Json> object;

    // The value with this name, or a null.
    const Json& operator[](const std::string& name) const;
    std::string text() const; // a string, or a whole number written out; otherwise empty
    double num() const { return type == Type::Number ? number : 0; }
};

std::optional<Json> readJson(std::string_view text);

} // namespace community
