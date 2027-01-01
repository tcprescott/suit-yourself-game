// Texture packs: pictures in a higher resolution, made by the community.
#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "community/boards.h"
#include "community/worker.h"

namespace community {

struct Pack {
    std::string id; // the name of its folder
    std::string name;
    std::string author;
    std::string about;
    std::string license;
    std::string page;
    int mod = 0; // its number on GameBanana, or 0 if the player has to download it from `page`
};
const std::vector<Pack>& packs();

class Packs {
public:
    Packs(std::filesystem::path packs, std::filesystem::path work, Fetch fetch);
    ~Packs();

    void download(const Pack& pack);
    // From .zip files on the player's computer. A pack that comes in parts needs all of them at once.
    void add(const Pack& pack, std::vector<std::filesystem::path> archives);
    void cancel(const std::string& id);
    Status status(const std::string& id) const;
    void clearStatus(const std::string& id); // forgets how it ended
    std::string remove(const std::string& id);

    std::filesystem::path folder(const std::string& id) const { return packs_ / id; }
    // How many pictures each pack that is there has.
    std::map<std::string, int> installed() const;
    // Whether a pack came or went since the last call.
    bool takeChanged();

private:
    void start(const Pack& pack, std::function<std::string(const std::filesystem::path& work, std::vector<std::filesystem::path>&, Progress&)> get);
    std::map<std::string, int> scan() const;
    void step(const std::string& id, Status::Step step);

    struct Job {
        Status status;
        std::shared_ptr<Progress> progress;
    };
    const std::filesystem::path packs_, work_;
    const Fetch fetch_;
    mutable std::mutex mutex_;
    std::map<std::string, Job> jobs_;
    std::map<std::string, int> installed_;
    bool changed_ = false;
    Worker worker_;
};

} // namespace community
