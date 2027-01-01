// What the inbox sends elsewhere, with the system's curl, so that the system's updates take care of the encryption.
#pragma once

#include <string>

namespace inbox {

struct Answer {
    int status = 0;  // 0 if nobody answered.
    std::string body;
};
// Blocks for up to 15 seconds. The key can't be seen from outside: curl reads it and all the rest from a pipe.
Answer post(const std::string& address, const std::string& json, const std::string& key = {});

struct Opened {
    std::string address;  // Of the new issue, or empty and then this:
    std::string problem;
};
struct Issue {
    std::string title, text, version, system, details;
};
std::string bodyOf(const Issue& issue);
Opened openIssue(const std::string& api, const std::string& repository, const std::string& key, const Issue& issue);

}  // namespace inbox
