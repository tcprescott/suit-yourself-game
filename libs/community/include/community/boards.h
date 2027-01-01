// The boards of the community site, and the ones that were downloaded.
#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "boardfile/settings.h"
#include "community/catalog.h"
#include "community/worker.h"

namespace community {

// How far a download is. Boards and texture packs both have one.
struct Status {
    enum class Step { None, Waiting, Downloading, Unpacking, Done, Failed };
    Step step = Step::None;
    std::uint64_t bytes = 0; // so far, while downloading
    std::string what;        // what is being downloaded: "board", "music", "background" or "textures"
    std::string message;     // the error, or something to know about what is done

    bool busy() const { return step == Step::Waiting || step == Step::Downloading || step == Step::Unpacking; }
};

struct Installed {
    std::filesystem::path folder;
    std::string slug;
    std::string version;
    std::int64_t updated = 0;
    bool media = false;  // with the music and the background that it needs
    bool edited = false; // the player changed it since
};

struct Preview {
    bool ready = false;
    std::string error;
    std::optional<boardfile::BoardSettings> settings;
    std::vector<boardfile::Board> layouts;
};

// What a board brings along that isn't on the community site itself.
struct Media {
    bool music = false, background = false; // whether there is a download for them
    std::string site;                       // where they are
    bool measured = false;                  // whether the site was asked for the size
    std::optional<std::uint64_t> bytes;     // of both together, if it told

    bool any() const { return music || background; }
};

// All of it can be called from any thread, and nothing waits for a download.
class Boards {
public:
    // Boards go in `boards`, one folder each. `work` is for files on their way; both should be on one disk.
    Boards(std::filesystem::path boards, std::filesystem::path work, Fetch fetch, Measure measure = {});
    ~Boards();

    // Gets the list, unless there is one from less than an hour ago. If the site can't be reached, an older list is
    // used, and listError() says so.
    void refresh(bool force = false);
    std::shared_ptr<const std::vector<Entry>> list() const; // never null
    std::string listError() const;
    bool loadingList() const;

    // The board's settings and layouts, downloaded when they are first asked for. Only the last two that were asked for
    // are kept: the game's own screens and a window can each show one.
    std::shared_ptr<const Preview> preview(const Entry& entry);

    // The music and the background that install() would get, for a preview that is ready. Asks for their size once.
    Media media(const Entry& entry, const Preview& preview);

    // Downloads a board, or its newest version if there is one already. One that the player changed is kept beside it.
    void install(const Entry& entry, bool media);
    void cancel(const std::string& slug);
    Status status(const std::string& slug) const;
    void clearStatus(const std::string& slug);

    std::map<std::string, Installed> installed() const;
    void rescan();
    std::string remove(const std::string& slug); // returns an error, or an empty string
    // Whether boards were added or removed since the last call.
    bool takeChanged();

private:
    struct Job {
        Status status;
        std::shared_ptr<Progress> progress;
    };
    std::string getZip(const Entry& entry, std::filesystem::path& zip, Progress& progress);
    std::string doInstall(const Entry& entry, bool media, Progress& progress, std::string& note);
    std::string getMedia(const Entry& entry, const boardfile::BoardSettings& settings, const std::filesystem::path& stage,
                         const std::filesystem::path& old, Progress& progress);
    void step(const std::string& slug, Status::Step step, const std::string& what = {});
    std::map<std::string, Installed> scan() const;

    const std::filesystem::path boards_, work_;
    const Fetch fetch_;
    const Measure measure_;
    mutable std::mutex mutex_;
    std::shared_ptr<const std::vector<Entry>> list_;
    std::string listError_;
    bool loadingList_ = false;
    struct Shown {
        std::string key;
        std::shared_ptr<const Preview> preview;
    };
    Shown* shown(const std::string& key); // with mutex_ held; null if the player went on to others
    std::vector<Shown> shown_;
    std::map<std::string, Media> media_;
    std::map<std::string, Job> jobs_;
    std::map<std::string, Installed> installed_;
    bool changed_ = false;
    std::shared_ptr<Progress> quickProgress_ = std::make_shared<Progress>();
    std::mutex zipMutex_; // both workers can want the same .zip
    Worker quick_, sizes_, slow_; // last, so that they stop before the rest goes
};

} // namespace community
