#include "reports.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include <fcntl.h>
#include <unistd.h>

#include "text.h"

namespace inbox {
namespace fs = std::filesystem;
namespace {

// A line of JSON, then the log as the game packed it.
std::string headOf(const Report& r) {
    return "{\"id\":" + quoted(r.id) + ",\"number\":" + quoted(r.number) + ",\"sent\":\"" + std::to_string(r.sent) + "\",\"until\":\"" + std::to_string(r.until) +
           "\",\"sender\":" + quoted(r.sender) + ",\"what\":" + quoted(r.what) + ",\"version\":" + quoted(r.version) + ",\"system\":" + quoted(r.system) +
           ",\"details\":" + quoted(r.details) + ",\"state\":" + quoted(r.state) + ",\"issue\":" + quoted(r.issue) + "}\n";
}

bool put(int to, const std::string& data) {
    for (size_t at = 0; at < data.size();) {
        const ssize_t n = ::write(to, data.data() + at, data.size() - at);
        if (n <= 0) return false;
        at += static_cast<size_t>(n);
    }
    return true;
}

// The place of a file, also after its name has gone to another one.
void overwrite(int one) {
    const off_t size = ::lseek(one, 0, SEEK_END);
    if (size > 0 && ::lseek(one, 0, SEEK_SET) == 0 && put(one, std::string(static_cast<size_t>(size), '\0'))) ::fsync(one);
}

}  // namespace

void Reports::wipe(const fs::path& file) {
    const int one = ::open(file.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (one >= 0) {
        overwrite(one);
        ::close(one);
    }
    std::error_code error;
    fs::remove(file, error);
}

bool Reports::open(const fs::path& folder) {
    folder_ = folder;
    all_.clear();
    std::error_code error;
    fs::create_directories(folder, error);
    std::vector<fs::path> files;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) files.push_back(it->path());
    if (error || ::access(folder.c_str(), W_OK) != 0) return false;
    for (const fs::path& path : files) {
        if (path.extension() == ".new") wipe(path);  // Never finished.
        if (path.extension() != ".report") continue;
        std::ifstream in(path, std::ios::binary);
        std::string head;
        std::getline(in, head);
        auto facts = readJson(head);
        Report r;
        if (facts && (*facts)["number"] == path.stem()) {
            auto& f = *facts;
            r = {f["id"], f["number"], std::atoll(f["sent"].c_str()), std::atoll(f["until"].c_str()), f["sender"], f["what"], f["version"], f["system"], f["details"], f["state"], f["issue"], 0};
            r.size = fs::file_size(path, error) - head.size() - 1;
            all_.push_back(std::move(r));
        } else if (fs::last_write_time(path, error) < fs::file_time_type::clock::now() - std::chrono::hours(90 * 24)) wipe(path);  // Damaged, but no reason to keep it for ever.
    }
    return true;
}

Report* Reports::find(const std::string& number) {
    const auto it = std::find_if(all_.begin(), all_.end(), [&](const Report& r) { return r.number == number; });
    return it == all_.end() ? nullptr : &*it;
}

// The whole file is there, or the one before it.
bool Reports::write(const Report& report, const std::string& log) const {
    const fs::path to = file(report.number), fresh = folder_ / (report.number + ".new");
    const int out = ::open(fresh.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) return false;
    const bool written = put(out, headOf(report)) && put(out, log) && ::fsync(out) == 0;
    ::close(out);
    const int old = ::open(to.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    const bool done = written && ::rename(fresh.c_str(), to.c_str()) == 0;
    if (old >= 0) {
        if (done) overwrite(old);
        ::close(old);
    }
    if (!done) wipe(fresh);
    return done;
}

bool Reports::add(Report report, const std::string& log) {
    report.size = log.size();
    if (!write(report, log)) return false;
    all_.push_back(std::move(report));
    return true;
}

bool Reports::save(const Report& report) {
    const auto kept = log(report);
    return kept && write(report, *kept);
}

std::optional<std::string> Reports::log(const Report& report) const {
    std::ifstream in(file(report.number), std::ios::binary);
    std::string head;
    if (!std::getline(in, head)) return {};
    return std::string(std::istreambuf_iterator<char>(in), {});
}

}  // namespace inbox
