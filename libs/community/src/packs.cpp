#include "community/packs.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <utility>

#include "community/catalog.h"
#include "files.h"
#include "zip.h"

namespace fs = std::filesystem;

namespace community {
namespace {

constexpr std::uint64_t kGB = 1u << 30;
constexpr std::uint64_t kDownloadLimit = 4 * kGB;
constexpr ZipLimits kLimits{12 * kGB, 100000};

bool isTexture(const std::string& name) {
    const std::string extension = lowerExtension(name);
    return name.rfind("tex1_", 0) == 0 && (extension == ".png" || extension == ".dds");
}

// Keeps the pack's folders, because their order decides which of two pictures for the same place is used.
fs::path placeFor(const fs::path& root, const std::string& path) {
    fs::path place = root;
    std::size_t start = 0;
    for (std::size_t slash; (slash = path.find('/', start)) != std::string::npos; start = slash + 1) {
        std::string folder = path.substr(start, slash - start);
        if (folder.empty() || folder == ".") continue;
        if (folder == "..") return {};
        for (char& c : folder)
            if (!isSafeFileName(std::string("a") + c + "a")) c = '_';
        if (!isSafeFileName(folder)) folder = "_" + folder + "_";
        if (!isSafeFileName(folder)) return {};
        place /= toPath(folder);
    }
    const std::string name = path.substr(start);
    return isTexture(name) && isSafeFileName(name) ? place / toPath(name) : fs::path();
}

struct Temporary {
    fs::path path;
    ~Temporary() { removeQuietly(path); }
};

bool move(const fs::path& from, const fs::path& to) {
    std::error_code error;
    for (int i = 0; i < 20; ++i) { // a picture may just be being read, or a virus scanner looks at it
        fs::rename(from, to, error);
        if (!error) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

int countTextures(const fs::path& folder) {
    int count = 0;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (isTexture(toUtf8(it->path().filename()))) ++count;
    return count;
}

} // namespace

const std::vector<Pack>& packs() {
    static const std::vector<Pack> all{
        {"faithful-uhd", "Faithful UHD Fortune Street", "ItsPancho8",
         "The menus, letters, characters, dice and minigames in higher resolution, close to the original.",
         "CC BY-NC-ND 4.0", modPageUrl(691121), 691121},
        {"hq", "Fortune Street HQ Texture Pack", "Fixed Fun and the Custom Street community",
         "The pack from the community site, with many pictures drawn anew. It also covers Custom Street World Tour.",
         "", "https://drive.google.com/drive/folders/1MLcVs5P1bBjDxC5Q83Z0Y4tpixnzWMjP", 0},
    };
    return all;
}

Packs::Packs(fs::path packs, fs::path work, Fetch fetch)
    : packs_(std::move(packs)), work_(std::move(work)), fetch_(std::move(fetch)) {
    removeQuietly(work_ / "unpack-textures");
    installed_ = scan();
}

Packs::~Packs() {
    const std::lock_guard lock(mutex_);
    for (auto& [id, job] : jobs_)
        if (job.progress) job.progress->cancel = true;
}

void Packs::step(const std::string& id, Status::Step step) {
    const std::lock_guard lock(mutex_);
    Job& job = jobs_[id];
    job.status.step = step;
    job.status.what = "textures";
    if (job.progress) job.progress->done = 0;
}

void Packs::start(const Pack& pack, std::function<std::string(const fs::path&, std::vector<fs::path>&, Progress&)> get) {
    const auto progress = std::make_shared<Progress>();
    {
        const std::lock_guard lock(mutex_);
        Job& job = jobs_[pack.id];
        if (job.status.busy()) return;
        job = {{Status::Step::Waiting, 0, {}, {}}, progress};
    }
    worker_.add([this, id = pack.id, progress, get = std::move(get)] {
        const auto work = [&]() -> std::string {
            const std::string full = "The files can't be saved. The disk may be full.";
            const Temporary folder{freshFolder(work_ / "unpack-textures")};
            if (folder.path.empty()) return full;
            std::vector<fs::path> archives;
            if (std::string problem = get(folder.path, archives, *progress); !problem.empty()) return problem;
            step(id, Status::Step::Unpacking);
            const fs::path stage = folder.path / "pack";
            std::error_code error;
            fs::create_directories(stage, error);
            for (const fs::path& archive : archives) {
                std::string problem = unzip(archive, kLimits, [&](const std::string& path) { return placeFor(stage, path); }, progress->cancel);
                if (!problem.empty()) return archives.size() > 1 ? toUtf8(archive.filename()) + ": " + problem : problem;
            }
            if (countTextures(stage) == 0) return "There are no textures in it.";
            fs::create_directories(packs_, error);
            const fs::path target = packs_ / toPath(id), old = folder.path / "old";
            const bool replaces = fs::exists(target, error);
            if (replaces && !move(target, old)) return "The old version of the pack is in use. Switch it off and try again.";
            if (!move(stage, target)) {
                if (replaces) move(old, target);
                return full;
            }
            return {};
        };
        std::string problem;
        try {
            problem = progress->cancel ? kCancelled : work();
        } catch (const std::exception& e) {
            problem = e.what();
        }
        auto found = scan();
        const std::lock_guard lock(mutex_);
        installed_ = std::move(found);
        changed_ = changed_ || problem.empty();
        jobs_[id].status = {problem.empty() ? Status::Step::Done : Status::Step::Failed, 0, {}, problem};
        if (progress->cancel) jobs_[id].status = {};
    });
}

void Packs::download(const Pack& pack) {
    if (pack.mod == 0) return;
    start(pack, [this, id = pack.id, mod = pack.mod](const fs::path& work, std::vector<fs::path>& archives, Progress& progress) -> std::string {
        step(id, Status::Step::Downloading);
        const fs::path info = work / "mod.json";
        if (std::string problem = fetch_(modUrl(mod), info, 4u << 20, progress); !problem.empty()) return problem;
        const auto text = readFile(info, 4u << 20);
        const auto file = text ? readModFile(*text) : std::nullopt;
        if (!file) return "GameBanana has no download for it that this version can use.";
        progress.done = 0;
        archives.push_back(work / "pack.zip");
        return fetch_(file->url, archives.back(), kDownloadLimit, progress);
    });
}

void Packs::add(const Pack& pack, std::vector<fs::path> chosen) {
    if (chosen.empty()) return;
    start(pack, [chosen = std::move(chosen)](const fs::path&, std::vector<fs::path>& archives, Progress&) {
        archives = chosen;
        return std::string();
    });
}

void Packs::cancel(const std::string& id) {
    const std::lock_guard lock(mutex_);
    if (const auto it = jobs_.find(id); it != jobs_.end() && it->second.progress) it->second.progress->cancel = true;
}

Status Packs::status(const std::string& id) const {
    const std::lock_guard lock(mutex_);
    const auto it = jobs_.find(id);
    if (it == jobs_.end()) return {};
    Status status = it->second.status;
    if (it->second.progress) status.bytes = it->second.progress->done;
    return status;
}

void Packs::clearStatus(const std::string& id) {
    const std::lock_guard lock(mutex_);
    if (const auto it = jobs_.find(id); it != jobs_.end() && !it->second.status.busy()) jobs_.erase(it);
}

std::map<std::string, int> Packs::scan() const {
    std::map<std::string, int> found;
    for (const Pack& pack : packs())
        if (const int count = countTextures(folder(pack.id)); count > 0) found[pack.id] = count;
    return found;
}

std::map<std::string, int> Packs::installed() const {
    const std::lock_guard lock(mutex_);
    return installed_;
}

std::string Packs::remove(const std::string& id) {
    if (status(id).busy()) return "The pack is being downloaded.";
    std::error_code error;
    fs::remove_all(folder(id), error);
    auto found = scan();
    const std::lock_guard lock(mutex_);
    installed_ = std::move(found);
    jobs_.erase(id);
    changed_ = true;
    return error ? "Some of its files are in use. Try again after a restart." : "";
}

bool Packs::takeChanged() {
    const std::lock_guard lock(mutex_);
    return std::exchange(changed_, false);
}

} // namespace community
