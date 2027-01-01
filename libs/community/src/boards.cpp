#include "community/boards.h"

#include <algorithm>
#include <utility>
#include <charconv>
#include <iterator>
#include <chrono>
#include <set>
#include <sstream>
#include <thread>

#include "files.h"
#include "zip.h"

namespace fs = std::filesystem;

namespace community {
namespace {

constexpr std::uint64_t kMB = 1u << 20;
constexpr std::uint64_t kListLimit = 20 * kMB;
constexpr ZipLimits kBoardLimits{8 * kMB, 300};
constexpr std::uint64_t kBoardZipLimit = 4 * kMB, kMediaZipLimit = 500 * kMB;
constexpr ZipLimits kMediaLimits{1000 * kMB, 2000};
constexpr const char* kRecord = "community.txt";

std::string baseName(const std::string& name) { return name.substr(name.rfind('/') + 1); }

bool isBoardFile(const std::string& extension) { return extension == ".yaml" || extension == ".yml" || extension == ".frb"; }
bool isBackgroundFile(const std::string& extension) {
    return extension == ".cmpres" || extension == ".scene" || extension == ".png";
}

std::vector<fs::path> filesIn(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_regular_file(ignored)) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

// Changes when one of the board's own files does.
std::string fingerprint(const fs::path& folder) {
    std::uint64_t hash = 14695981039346656037u;
    const auto add = [&](const std::string& s) {
        for (const char c : s) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211u;
        hash = (hash ^ 0x100) * 1099511628211u;
    };
    for (const fs::path& file : filesIn(folder)) {
        const std::string name = toUtf8(file.filename());
        if (!isBoardFile(lowerExtension(name))) continue;
        add(name);
        add(readFile(file, kBoardLimits.bytes).value_or(""));
    }
    std::ostringstream out;
    out << std::hex << hash;
    return out.str();
}

std::string freeName(const fs::path& parent, const std::string& name) {
    std::error_code error;
    for (int i = 1;; ++i) {
        const std::string candidate = i == 1 ? name : name + "-" + std::to_string(i);
        if (!fs::exists(parent / toPath(candidate), error)) return candidate;
    }
}

// On Windows, a virus scanner can hold on to new files for a moment.
bool move(const fs::path& from, const fs::path& to) {
    std::error_code error;
    for (int i = 0; i < 10; ++i) {
        fs::rename(from, to, error);
        if (!error) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

// Deletes the folder when the work is over, however it ends.
struct Temporary {
    fs::path path;
    ~Temporary() { removeQuietly(path); }
};

std::set<std::string> musicFiles(const boardfile::BoardSettings& settings) {
    std::set<std::string> files;
    for (const auto& [use, tracks] : settings.music)
        for (const auto& track : tracks) files.insert(track.file + ".brstm");
    return files;
}

std::string unpackBoard(const fs::path& zip, const fs::path& folder, const std::atomic<bool>& cancel) {
    return unzip(zip, kBoardLimits, [&](const std::string& path) {
        const std::string name = baseName(path), extension = lowerExtension(name);
        if (!isSafeFileName(name) || (!isBoardFile(extension) && extension != ".png")) return fs::path();
        return folder / toPath(name);
    }, cancel);
}

std::string packageError(const boardfile::PackageResult& package) {
    if (package.ok()) return {};
    for (const auto& issue : package.issues)
        if (issue.severity == boardfile::Severity::Error) return "This board can't be used: " + (issue.field.empty() ? "" : issue.field + ": ") + issue.message;
    return "This board can't be used.";
}

// What was downloaded into the folder, if anything was.
std::optional<Installed> readRecord(const fs::path& folder) {
    const auto record = readFile(folder / kRecord, 10000);
    if (!record) return std::nullopt;
    Installed one;
    one.folder = folder;
    std::string files, line;
    for (std::istringstream in(*record); std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto colon = line.find(": ");
        if (colon == std::string::npos) continue;
        const std::string name = line.substr(0, colon), value = line.substr(colon + 2);
        if (name == "slug") one.slug = value;
        else if (name == "version") one.version = value;
        else if (name == "updated") std::from_chars(value.data(), value.data() + value.size(), one.updated);
        else if (name == "media") one.media = value == "yes";
        else if (name == "files") files = value;
    }
    if (one.slug.empty()) return std::nullopt;
    one.edited = files != fingerprint(folder);
    return one;
}

} // namespace

Boards::Boards(fs::path boards, fs::path work, Fetch fetch, Measure measure)
    : boards_(std::move(boards)), work_(std::move(work)), fetch_(std::move(fetch)), measure_(std::move(measure)), list_(std::make_shared<std::vector<Entry>>()) {
    removeQuietly(work_ / "unpack"); // left over if the game was closed during a download
    installed_ = scan();
}

Boards::~Boards() {
    const std::lock_guard lock(mutex_);
    quickProgress_->cancel = true;
    for (auto& [slug, job] : jobs_)
        if (job.progress) job.progress->cancel = true;
}

// ---- the list ----

void Boards::refresh(bool force) {
    {
        const std::lock_guard lock(mutex_);
        if (loadingList_ || (!force && !list_->empty() && listError_.empty())) return;
        loadingList_ = true;
        listError_.clear();
        if (force) media_.clear();
    }
    quick_.add([this, force] {
        const fs::path kept = work_ / "boards.json", fresh = work_ / "boards.new";
        std::error_code error;
        fs::create_directories(work_, error);
        const auto written = fs::last_write_time(kept, error);
        const bool recent = !error && !force && fs::file_time_type::clock::now() - written < std::chrono::hours(1);
        std::string problem;
        std::optional<std::vector<Entry>> entries;
        if (!recent) {
            problem = fetch_(catalogUrl(), fresh, kListLimit, *quickProgress_);
            if (problem.empty()) {
                if (const auto text = readFile(fresh, kListLimit)) entries = readCatalog(*text);
                if (!entries) problem = "The site's list of boards has changed, and this version can't read it.";
                else fs::rename(fresh, kept, error);
            }
        }
        if (!entries)
            if (const auto text = readFile(kept, kListLimit)) entries = readCatalog(*text);
        if (!entries && recent) {
            fs::remove(kept, error); // damaged
            problem = "The list of boards could not be read. Try again.";
        }
        const std::lock_guard lock(mutex_);
        if (entries) list_ = std::make_shared<const std::vector<Entry>>(std::move(*entries));
        listError_ = problem;
        loadingList_ = false;
    });
}

std::shared_ptr<const std::vector<Entry>> Boards::list() const {
    const std::lock_guard lock(mutex_);
    return list_;
}
std::string Boards::listError() const {
    const std::lock_guard lock(mutex_);
    return listError_;
}
bool Boards::loadingList() const {
    const std::lock_guard lock(mutex_);
    return loadingList_;
}

// ---- getting a board ----

std::string Boards::getZip(const Entry& entry, fs::path& zip, Progress& progress) {
    const std::lock_guard lock(zipMutex_);
    const fs::path folder = work_ / "boards";
    std::error_code error;
    fs::create_directories(folder, error);
    // The time is in the name, so a new version is a new file.
    zip = folder / toPath(entry.slug + "-" + std::to_string(entry.updated) + ".zip");
    if (fs::exists(zip, error)) return {};
    const fs::path fresh = folder / "new.zip";
    const std::string problem = fetch_(boardUrl(entry), fresh, kBoardZipLimit, progress);
    if (!problem.empty()) return problem;
    return move(fresh, zip) ? "" : "The files can't be saved. The disk may be full.";
}

Boards::Shown* Boards::shown(const std::string& key) {
    const auto it = std::find_if(shown_.begin(), shown_.end(), [&](const Shown& one) { return one.key == key; });
    return it == shown_.end() ? nullptr : &*it;
}

std::shared_ptr<const Preview> Boards::preview(const Entry& entry) {
    static const auto loading = std::make_shared<const Preview>();
    const std::string key = entry.slug + "-" + std::to_string(entry.updated);
    {
        const std::lock_guard lock(mutex_);
        if (const Shown* one = shown(key)) return one->preview;
        if (shown_.size() == 2) shown_.erase(shown_.begin());
        shown_.push_back({key, loading});
    }
    quick_.add([this, entry, key] {
        {
            const std::lock_guard lock(mutex_);
            if (shown(key) == nullptr) return; // the player went on to another one
        }
        auto result = std::make_shared<Preview>();
        result->ready = true;
        fs::path zip;
        result->error = getZip(entry, zip, *quickProgress_);
        if (result->error.empty()) {
            const Temporary stage{freshFolder(work_ / "unpack")};
            result->error = stage.path.empty() ? "The files can't be saved. The disk may be full."
                                               : unpackBoard(zip, stage.path, quickProgress_->cancel);
            if (result->error.empty()) {
                auto package = boardfile::loadPackage(toUtf8(stage.path));
                result->error = packageError(package);
                result->settings = std::move(package.settings);
                result->layouts = std::move(package.layouts);
            }
            std::error_code error;
            if (!result->error.empty()) fs::remove(zip, error); // it may be better the next time
        }
        const std::lock_guard lock(mutex_);
        if (Shown* one = shown(key)) one->preview = std::move(result);
    });
    return loading;
}

Media Boards::media(const Entry& entry, const Preview& preview) {
    Media media;
    std::vector<std::string> music;
    if (preview.settings && !preview.settings->music.empty())
        std::copy_if(preview.settings->musicDownloads.begin(), preview.settings->musicDownloads.end(), std::back_inserter(music), isMediaUrl);
    media.music = !music.empty();
    media.background = !entry.backgroundUrl.empty() && (!preview.settings || preview.settings->background == entry.background);
    if (!media.any()) return media;
    media.site = siteOf(media.music ? music.front() : entry.backgroundUrl);
    if (!preview.settings || !measure_) return media;

    const std::string key = entry.slug + "-" + std::to_string(entry.updated);
    const std::lock_guard lock(mutex_);
    if (const auto [it, added] = media_.emplace(key, media); !added) return it->second;
    sizes_.add([this, key, media, music, background = media.background ? entry.backgroundUrl : std::string()]() mutable {
        {
            const std::lock_guard lock(mutex_);
            if (shown(key) == nullptr) {
                media_.erase(key); // asked again if the player comes back
                return;
            }
        }
        std::uint64_t total = 0;
        bool all = true;
        const auto add = [&](std::optional<std::uint64_t> size) {
            all = all && size;
            total += size.value_or(0);
        };
        if (media.music) {
            std::optional<std::uint64_t> size;
            for (const std::string& url : music) // as getMedia() does, the first that is there
                if (!size) size = measure_(url, *quickProgress_);
            add(size);
        }
        if (media.background) add(measure_(background, *quickProgress_));
        media.measured = true;
        if (all) media.bytes = total;
        const std::lock_guard lock(mutex_);
        media_[key] = media;
    });
    return media;
}

// ---- installing ----

void Boards::step(const std::string& slug, Status::Step step, const std::string& what) {
    const std::lock_guard lock(mutex_);
    Job& job = jobs_[slug];
    job.status.step = step;
    job.status.what = what;
    job.status.message.clear();
    if (job.progress) job.progress->done = 0;
}

void Boards::install(const Entry& entry, bool media) {
    const auto progress = std::make_shared<Progress>();
    {
        const std::lock_guard lock(mutex_);
        Job& job = jobs_[entry.slug];
        if (job.status.busy()) return;
        job = {{Status::Step::Waiting, 0, {}, {}}, progress};
    }
    slow_.add([this, entry, media, progress] {
        std::string note;
        std::string problem = progress->cancel ? kCancelled : "";
        if (problem.empty()) {
            try {
                problem = doInstall(entry, media, *progress, note);
            } catch (const std::exception& e) {
                problem = e.what();
            }
        }
        const std::lock_guard lock(mutex_);
        changed_ = true;
        Status& status = jobs_[entry.slug].status;
        status = {problem.empty() ? Status::Step::Done : Status::Step::Failed, 0, {}, problem.empty() ? note : problem};
        if (progress->cancel) status = {};
    });
}

std::string Boards::doInstall(const Entry& entry, bool media, Progress& progress, std::string& note) {
    const std::string full = "The files can't be saved. The disk may be full.";
    step(entry.slug, Status::Step::Downloading, "board");
    fs::path zip;
    if (std::string problem = getZip(entry, zip, progress); !problem.empty()) return problem;
    step(entry.slug, Status::Step::Unpacking);
    const Temporary work{freshFolder(work_ / "unpack")};
    const fs::path stage = work.path / "board";
    std::error_code error;
    if (work.path.empty() || !fs::create_directory(stage, error)) return full;
    std::string problem = unpackBoard(zip, stage, progress.cancel);
    boardfile::PackageResult package;
    if (problem.empty()) {
        package = boardfile::loadPackage(toUtf8(stage));
        problem = packageError(package);
    }
    if (!problem.empty()) {
        fs::remove(zip, error);
        return problem;
    }

    // Where it is now. The player may have moved or deleted folders since the last look.
    std::optional<Installed> old;
    {
        const std::lock_guard lock(mutex_);
        if (const auto it = installed_.find(entry.slug); it != installed_.end()) old = it->second;
    }
    if (old) old = readRecord(old->folder);
    if (!old || old->slug != entry.slug) {
        rescan();
        const std::lock_guard lock(mutex_);
        old.reset();
        if (const auto it = installed_.find(entry.slug); it != installed_.end()) old = it->second;
    }
    const fs::path oldFolder = old ? old->folder : fs::path();
    bool complete = true;
    if (media) {
        const std::string missing = getMedia(entry, *package.settings, stage, oldFolder, progress);
        if (progress.cancel) return kCancelled;
        complete = missing.empty();
        if (!complete) note = "The board is ready to play, but not everything came with it. " + missing;
    } else {
        // Downloaded without, but it may have them from before.
        complete = musicFiles(*package.settings).empty() && entry.backgroundUrl.empty();
    }
    std::ostringstream record;
    record << "This board was downloaded from " << pageUrl(entry) << "\n"
           << "slug: " << entry.slug << "\nversion: " << entry.version << "\nupdated: " << entry.updated
           << "\nmedia: " << (complete ? "yes" : "no") << "\nfiles: " << fingerprint(stage) << "\n";
    if (!writeFile(stage / kRecord, record.str())) return full;

    // The folder keeps its name, because quick saves know a board by it.
    fs::create_directories(boards_, error);
    fs::path target = oldFolder;
    if (oldFolder.empty()) {
        target = boards_ / toPath(freeName(boards_, entry.slug));
    } else if (old->edited) {
        const std::string kept = freeName(boards_, toUtf8(oldFolder.filename()) + "-edited");
        if (!move(oldFolder, boards_ / toPath(kept))) return "The board is in use. Finish the match and try again.";
        fs::remove(boards_ / toPath(kept) / kRecord, error); // the player's own board from now on
        note = "The version that you changed is now in the folder \"" + kept + "\". " + note;
    } else if (!move(oldFolder, work.path / "old")) {
        return "The board is in use. Finish the match and try again.";
    }
    if (!move(stage, target)) {
        if (fs::exists(work.path / "old", error)) move(work.path / "old", target);
        return full;
    }
    if (auto now = readRecord(target)) {
        const std::lock_guard lock(mutex_);
        installed_[entry.slug] = std::move(*now);
    }
    return {};
}

// Puts the music and the background beside the board. Returns what is missing in the end, and why.
std::string Boards::getMedia(const Entry& entry, const boardfile::BoardSettings& settings, const fs::path& stage,
                             const fs::path& old, Progress& progress) {
    std::error_code error;
    const auto has = [&](const std::string& name) { return fs::exists(stage / toPath(name), error); };
    const auto keep = [&](const fs::path& file) {
        const fs::path target = stage / file.filename();
        if (fs::exists(target, error)) return;
        fs::create_hard_link(file, target, error); // no copy needed on most disks
        if (error) fs::copy_file(file, target, error);
    };
    const std::set<std::string> music = musicFiles(settings);
    const std::string background = settings.background + ".cmpres";
    if (!old.empty()) {
        const bool sameBackground = fs::exists(old / toPath(background), error);
        for (const fs::path& file : filesIn(old)) {
            const std::string name = toUtf8(file.filename());
            if (music.count(name) || (sameBackground && isBackgroundFile(lowerExtension(name)))) keep(file);
        }
    }
    const auto get = [&](const std::string& url, const std::string& what,
                         const std::function<bool(const std::string&)>& wanted) -> std::string {
        step(entry.slug, Status::Step::Downloading, what);
        const Temporary folder{freshFolder(work_ / "unpack")};
        if (folder.path.empty()) return "The files can't be saved. The disk may be full.";
        const fs::path zip = folder.path / "media.zip";
        if (std::string problem = fetch_(url, zip, kMediaZipLimit, progress); !problem.empty()) return problem;
        step(entry.slug, Status::Step::Unpacking, what);
        return unzip(zip, kMediaLimits, [&](const std::string& path) {
            const std::string name = baseName(path);
            if (!isSafeFileName(name) || !wanted(name) || has(name)) return fs::path();
            return stage / toPath(name);
        }, progress.cancel);
    };

    std::string missing;
    const auto musicMissing = [&] { return std::any_of(music.begin(), music.end(), [&](const auto& name) { return !has(name); }); };
    if (musicMissing()) {
        std::string why = "The site has no download for it that can be used.";
        for (const std::string& url : settings.musicDownloads) {
            if (!isMediaUrl(url) || progress.cancel) continue;
            why = get(url, "music", [&](const std::string& name) { return music.count(name) != 0; });
            if (why.empty() && musicMissing()) why = "Some of it is not in the download.";
            if (why.empty()) break;
        }
        if (musicMissing()) missing += "Music: " + why + " ";
    }
    if (!entry.backgroundUrl.empty() && settings.background == entry.background && !has(background) && !progress.cancel) {
        std::string why = get(entry.backgroundUrl, "background", [](const std::string& name) { return isBackgroundFile(lowerExtension(name)); });
        if (why.empty() && !has(background)) why = "It is not in the download.";
        if (!why.empty()) missing += "Background: " + why + " ";
    }
    return missing;
}

void Boards::cancel(const std::string& slug) {
    const std::lock_guard lock(mutex_);
    if (const auto it = jobs_.find(slug); it != jobs_.end() && it->second.progress) it->second.progress->cancel = true;
}

Status Boards::status(const std::string& slug) const {
    const std::lock_guard lock(mutex_);
    const auto it = jobs_.find(slug);
    if (it == jobs_.end()) return {};
    Status status = it->second.status;
    if (it->second.progress) status.bytes = it->second.progress->done;
    return status;
}

void Boards::clearStatus(const std::string& slug) {
    const std::lock_guard lock(mutex_);
    if (const auto it = jobs_.find(slug); it != jobs_.end() && !it->second.status.busy()) jobs_.erase(it);
}

// ---- what is there ----

std::map<std::string, Installed> Boards::scan() const {
    std::map<std::string, Installed> found;
    std::error_code error;
    for (fs::directory_iterator it(boards_, error), end; !error && it != end; it.increment(error))
        if (auto one = readRecord(it->path())) found.emplace(one->slug, std::move(*one));
    return found;
}

std::map<std::string, Installed> Boards::installed() const {
    const std::lock_guard lock(mutex_);
    return installed_;
}

void Boards::rescan() {
    auto found = scan();
    const std::lock_guard lock(mutex_);
    installed_ = std::move(found);
}

std::string Boards::remove(const std::string& slug) {
    if (status(slug).busy()) return "The board is being downloaded.";
    const auto found = scan();
    const auto it = found.find(slug);
    if (it != found.end()) {
        const Temporary work{freshFolder(work_ / "unpack")};
        if (work.path.empty() || !move(it->second.folder, work.path / "old"))
            return "The board is in use. Finish the match and try again.";
    }
    clearStatus(slug);
    rescan();
    const std::lock_guard lock(mutex_);
    changed_ = true;
    return {};
}

bool Boards::takeChanged() {
    const std::lock_guard lock(mutex_);
    return std::exchange(changed_, false);
}

} // namespace community
