// The reports, each in a file of its own. See README.md.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace inbox {

struct Report {
    std::string id;      // Made by the game, so that a second try isn't a second report.
    std::string number;  // What the player sees.
    int64_t sent = 0;    // Seconds since 1970, like `until`.
    int64_t until = 0;   // Deleted after this.
    std::string sender;  // A scrambled network address, different each day.
    std::string what, version, system, details;
    std::string state = "new";  // Or opening, public, closed.
    std::string issue;          // The address of the public one.
    uint64_t size = 0;          // Of the log.
};

// Not for several threads at once.
class Reports {
public:
    // Reads what is there. False if the folder can't be used.
    bool open(const std::filesystem::path& folder);
    const std::vector<Report>& all() const { return all_; }
    Report* find(const std::string& number);
    bool add(Report report, const std::string& log);  // False if it can't be written.
    bool save(const Report& report);                  // After a change of one from find().
    std::optional<std::string> log(const Report& report) const;
    template <class Which> void remove(Which&& which) {
        for (size_t i = all_.size(); i-- > 0;)
            if (which(all_[i])) {
                wipe(file(all_[i].number));
                all_.erase(all_.begin() + static_cast<std::ptrdiff_t>(i));
            }
    }

private:
    std::filesystem::path file(const std::string& number) const { return folder_ / (number + ".report"); }
    bool write(const Report& report, const std::string& log) const;
    static void wipe(const std::filesystem::path& file);  // Overwrites it first.
    std::filesystem::path folder_;
    std::vector<Report> all_;
};

}  // namespace inbox
