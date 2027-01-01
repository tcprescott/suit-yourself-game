// The player's own Miis. A Wii keeps them in one file, RFL_DB.dat, that every game reads when it starts; this
// makes that file when it is missing and adds Miis to it from other Mii files, a Wii's or Dolphin's.
// The game reads the file only once, so a change is also copied into its memory by "Choose a Mii" (fs_choose_mii.cpp).
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>
#include <aurora/aurora.h>
#include <imgui.h>

#include "abi_bridge.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "mii/mii.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "storage/nand_internal.h"

// Everything is inside FsMiis because WiiCompiled compiles several files as one, where short names would clash.
namespace FsMiis {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto kNoticeTime = std::chrono::seconds(8);
constexpr const char* kDatabase = "/shared2/menu/FaceLib/RFL_DB.dat";
constexpr std::uintmax_t kLargestFile = 4u << 20;  // a Mii database is under 1 MB
// Points to the Mii library's manager, which has its copy of the database at +0x10.
constexpr uint32_t kMiiManager = 0x80818D30u;

std::mutex g_mutex;                 // guards what follows; the game and the menu bar run on different threads
std::optional<mii::Database> g_database;
bool g_changed = false;             // the game's copy is out of date
Changes g_changes;

// Only used by the thread that handles events and draws, except that a file dialog may answer from its own.
std::vector<std::string> g_notice;
Clock::time_point g_noticeUntil;
int g_confirmRemove = -1;
std::mutex g_dialogMutex;
std::vector<std::filesystem::path> g_chosen;
std::string g_dialogError;

std::string PathText(const std::filesystem::path& path) { return RuntimeConfigFile::PathToUtf8(path); }

std::filesystem::path DatabasePath() { return TranslateNandPath(kDatabase); }

std::optional<mii::Bytes> ReadBytes(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > kLargestFile) return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    mii::Bytes bytes{std::istreambuf_iterator<char>(file), {}};
    if (!file.is_open() || file.bad()) return std::nullopt;
    return bytes;
}

// Writes beside the old file and then swaps them, so that a failure leaves the old one.
bool Save(const mii::Database& database) {
    const auto path = DatabasePath();
    auto part = path;
    part += ".new";
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    {
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(database.bytes().data()),
                   static_cast<std::streamsize>(database.bytes().size()));
        file.close();
        if (!file) return false;
    }
    std::filesystem::rename(part, path, error);
    return !error;
}

// Makes `database` the player's Miis. Needs g_mutex.
bool Use(mii::Database database) {
    if (!Save(database)) return false;
    g_database = std::move(database);
    g_changed = true;
    ++g_changes.count;
    g_changes.savedSlot = -1;
    return true;
}

void Notify(std::vector<std::string> lines) {
    for (const auto& line : lines) RT_LOG(RT_TAG_RUNTIME) << "Miis: " << line << std::endl;
    g_notice = std::move(lines);
    g_noticeUntil = Clock::now() + kNoticeTime;
}

std::string Miis(std::size_t count) { return std::to_string(count) + (count == 1 ? " Mii" : " Miis"); }

mii::MiiId FreshId(const mii::Database& database) {
    static std::random_device random;
    mii::MiiId id;
    do id = mii::newId(static_cast<std::uint64_t>(std::time(nullptr)), random());
    while (database.contains(id));
    return id;
}

void Import(const std::vector<std::filesystem::path>& files) {
    std::vector<std::string> lines;
    std::size_t added = 0, known = 0, full = 0;
    {
        const std::lock_guard lock(g_mutex);
        if (!g_database) {
            Notify({"Nothing was added, because the file with your Miis can't be used. See Game > Miis in the menu (F10)."});
            return;
        }
        mii::Database database = *g_database;
        for (const auto& path : files) {
            const std::string name = PathText(path.filename());
            const auto bytes = ReadBytes(path);
            if (!bytes) {
                lines.push_back(name + ": could not be read.");
                continue;
            }
            mii::ReadResult found = mii::read(*bytes);
            if (!found.error.empty()) lines.push_back(name + ": " + found.error);
            for (const auto& why : found.skipped) lines.push_back("Left out " + why + ".");
            for (mii::Mii& one : found.miis) {
                if (!mii::usableId(one.id)) one.id = FreshId(database);
                if (database.contains(one.id)) ++known;
                else if (database.add(one)) ++added;
                else ++full;
            }
        }
        if (added > 0 && !Use(std::move(database))) {
            Notify({"The Miis could not be saved to " + PathText(DatabasePath()) + "."});
            return;
        }
    }
    if (full > 0) lines.insert(lines.begin(), Miis(full) + " did not fit. There is room for 100.");
    if (known > 0) lines.insert(lines.begin(), Miis(known) + (known == 1 ? " was" : " were") + " already here.");
    if (added > 0) lines.insert(lines.begin(), "Added " + Miis(added) + ". Open \"Choose a Mii\" to use them.");
    if (lines.empty()) lines.push_back("There are no Miis in there.");
    constexpr std::size_t kMost = 6;
    if (lines.size() > kMost) {
        const std::size_t more = lines.size() - (kMost - 1);
        lines.resize(kMost - 1);
        lines.push_back("and " + std::to_string(more) + " more like this.");
    }
    Notify(std::move(lines));
}

std::filesystem::path Folder(const char* variable) {
    const char* const value = std::getenv(variable);
    return value != nullptr && *value != '\0' ? std::filesystem::path(value) : std::filesystem::path();
}

// Dolphin's Mii database, where Dolphin keeps its files unless told otherwise.
std::optional<std::filesystem::path> FindDolphin() {
    std::vector<std::filesystem::path> homes;
    const auto add = [&homes](const std::filesystem::path& base, const char* below) {
        if (!base.empty()) homes.push_back(base / below);
    };
#if defined(_WIN32)
    if (const char* const documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS))
        add(std::filesystem::path(reinterpret_cast<const char8_t*>(documents)), "Dolphin Emulator");
    if (const wchar_t* const roaming = _wgetenv(L"APPDATA")) add(roaming, "Dolphin Emulator");
#elif defined(__APPLE__)
    add(Folder("HOME"), "Library/Application Support/Dolphin");
#else
    add(Folder("XDG_DATA_HOME"), "dolphin-emu");
    add(Folder("HOME"), ".local/share/dolphin-emu");
    add(Folder("HOME"), ".dolphin-emu");
    add(Folder("HOME"), ".var/app/org.DolphinEmu.dolphin-emu/data/dolphin-emu");
#endif
    for (const auto& home : homes) {
        const auto path = home / "Wii" / "shared2" / "menu" / "FaceLib" / "RFL_DB.dat";
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error) && !std::filesystem::equivalent(path, DatabasePath(), error))
            return path;
    }
    return std::nullopt;
}

void SDLCALL FilesChosen(void*, const char* const* files, int) {
    const std::lock_guard lock(g_dialogMutex);
    if (files == nullptr) {
        g_dialogError = SDL_GetError();
        return;
    }
    for (; *files != nullptr; ++files) g_chosen.emplace_back(reinterpret_cast<const char8_t*>(*files));
}

void TakeChosenFiles() {
    std::vector<std::filesystem::path> files;
    std::string error;
    {
        const std::lock_guard lock(g_dialogMutex);
        files.swap(g_chosen);
        error.swap(g_dialogError);
    }
    if (!files.empty()) Import(files);
    if (!error.empty()) Notify({"The file window could not open. Drop the file on the game instead."});
}
} // namespace

std::string SaveMii(mii::Mii& mii) {
    const std::lock_guard lock(g_mutex);
    if (!g_database) return "The file with your Miis can't be used. See F10 > Game > Miis.";
    mii::Mii one = mii;
    mii::Database database = *g_database;
    std::optional<std::size_t> slot;
    for (std::size_t i = 0; i < mii::Database::kSlots && !slot; ++i)
        if (const auto other = database.get(i); other && other->id == one.id) slot = i;
    if (!slot) one.id = FreshId(database);
    if (const std::string why = mii::problem(one); !why.empty()) return "This Mii can't be saved: " + why + ".";
    if (slot) database.set(*slot, one);
    else if (!database.add(one)) return "There is no room for another Mii. Remove one in F10 > Game > Miis first.";
    if (!Use(std::move(database))) return "The Mii could not be saved to " + PathText(DatabasePath()) + ".";
    for (std::size_t i = 0; i < mii::Database::kSlots; ++i)
        if (const auto other = g_database->get(i); other && other->id == one.id) g_changes.savedSlot = static_cast<int>(i);
    mii = one;
    return "";
}

Changes LatestChanges() {
    const std::lock_guard lock(g_mutex);
    return g_changes;
}

void Load() {
    const std::lock_guard lock(g_mutex);
    const auto path = DatabasePath();
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        mii::Database empty;
        if (Save(empty)) g_database = std::move(empty);
        else RT_LOG(RT_TAG_RUNTIME) << "Miis: could not create " << PathText(path) << std::endl;
        return;
    }
    if (const auto bytes = ReadBytes(path)) g_database = mii::Database::open(*bytes);
    if (g_database) RT_LOG(RT_TAG_RUNTIME) << "Miis: " << g_database->count() << " to choose from" << std::endl;
    else RT_LOG(RT_TAG_RUNTIME) << "Miis: " << PathText(path) << " can't be used" << std::endl;
}

void HandleEvent(const SDL_Event& event) {
    // Several files dropped together come one by one, and are imported together when the drop is complete.
    static std::vector<std::filesystem::path> dropped;
    if (event.type == SDL_EVENT_DROP_BEGIN) dropped.clear();
    else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr)
        dropped.emplace_back(reinterpret_cast<const char8_t*>(event.drop.data));
    else if (event.type == SDL_EVENT_DROP_COMPLETE && !dropped.empty()) Import(std::exchange(dropped, {}));
}

std::vector<Own> List() {
    const std::lock_guard lock(g_mutex);
    std::vector<Own> all;
    for (std::size_t slot = 0; g_database && slot < mii::Database::kSlots; ++slot)
        if (const auto one = g_database->get(slot)) all.push_back({static_cast<int>(slot), mii::toUtf8(one->name)});
    return all;
}
bool Usable() {
    const std::lock_guard lock(g_mutex);
    return g_database.has_value();
}
void Change(int slot) {
    const std::lock_guard lock(g_mutex);
    if (g_database) FsMiiMaker::Open(g_database->get(static_cast<std::size_t>(slot)));
}
bool Remove(int slot) {
    const std::lock_guard lock(g_mutex);
    if (!g_database) return false;
    mii::Database database = *g_database;
    database.remove(static_cast<std::size_t>(slot));
    return Use(std::move(database));
}
bool HasDolphin() { return FindDolphin().has_value(); }
void AddFromDolphin() {
    if (const auto path = FindDolphin()) Import({*path});
}
void AddFromFile() { SDL_ShowOpenFileDialog(FilesChosen, nullptr, SDL_GetKeyboardFocus(), nullptr, 0, nullptr, true); }

void DrawSettings() {
    const std::vector<Own> names = List();
    if (!Usable()) {
        static const std::string path = PathText(DatabasePath());
        ImGui::TextUnformatted("The file with your Miis can't be used, so only guests can be chosen:");
        ImGui::TextUnformatted(path.c_str());
        if (ImGui::Button("Set it aside and start with no Miis")) {
            const std::lock_guard lock(g_mutex);
            auto aside = DatabasePath();
            aside += ".damaged";
            std::error_code error;
            std::filesystem::rename(DatabasePath(), aside, error);
            if (error || !Use(mii::Database())) Notify({"That did not work. Move the file away yourself."});
            else Notify({"Restart the game to use your own Miis."});
        }
        return;
    }
    if (ImGui::Button("Make a new Mii")) FsMiiMaker::Open(std::nullopt);
    static auto dolphin = FindDolphin();
    if (ImGui::IsWindowAppearing()) {
        dolphin = FindDolphin();
        g_confirmRemove = -1;
    }
    if (dolphin && ImGui::Button("Add the Miis from Dolphin")) Import({*dolphin});
    if (ImGui::Button("Add from a file...")) AddFromFile();
    ImGui::TextUnformatted("A Wii's RFL_DB.dat, or .mii, .mae, .rcd and .rsd files.\nYou can also drop them on the game.");
    ImGui::Separator();
    if (names.empty()) {
        ImGui::TextUnformatted("You have no Miis yet.");
        return;
    }
    ImGui::Text("%s", Miis(names.size()).c_str());
    const float line = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("miis", ImVec2(ImGui::GetFontSize() * 20.0f, line * static_cast<float>(std::min<std::size_t>(names.size(), 10))))) {
        for (const auto& [slot, name] : names) {
            ImGui::PushID(slot);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(name.c_str());
            ImGui::SameLine(ImGui::GetFontSize() * 10.0f);
            if (ImGui::Button("Change")) Change(slot);
            ImGui::SameLine();
            if (g_confirmRemove != slot) {
                if (ImGui::Button("Remove")) g_confirmRemove = slot;
            } else if (ImGui::Button("Remove for good?")) {
                g_confirmRemove = -1;
                if (!Remove(slot)) Notify({"The change could not be saved."});
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void DrawNotice() {
    TakeChosenFiles();
    if (g_notice.empty() || Clock::now() > g_noticeUntil) return;
    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.95f),
                            ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Mii notice", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing)) {
        for (const auto& line : g_notice) ImGui::TextUnformatted(line.c_str());
    }
    ImGui::End();
}

// Copies the Miis into the game's memory if they changed since it read them.
void UpdateGame() {
    const std::lock_guard lock(g_mutex);
    const uint32_t manager = g_changed ? Memory::Read32(kMiiManager) : 0;
    const uint32_t copy = manager != 0 ? Memory::Read32(manager + 0x10u) : 0;
    if (copy == 0) return;
    for (std::size_t i = 0; i < mii::Database::kSlots * mii::kMiiSize; ++i)
        Memory::Write8(copy + 4u + static_cast<uint32_t>(i), g_database->bytes()[4 + i]);
    g_changed = false;
}
} // namespace FsMiis

extern "C" void OS_HLE_ProcessAlarmsDeferred(int maxToProcess);

// RFLiIsWorking(). The game waits for the Mii library by asking this in a tight loop. The library checks the
// database in steps, each from an alarm that interrupts the loop on a console; here alarms have to be let in.
extern "C" void FS_RFLiIsWorking(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x803A5000u);
    (*next)(ctx);
    if (ctx->gpr[3] != 0) OS_HLE_ProcessAlarmsDeferred(32);
}
REGISTER_NATIVE_WRAPPER_AS(0xF03A5000, FS_RFLiIsWorking, "FS_RFLiIsWorking");
