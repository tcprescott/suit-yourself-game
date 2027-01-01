// Plays a custom board's own music and shows its own background, from the files in the board's folder:
//
//   TRACK.brstm                        each track that the .yaml names
//   BACKGROUND.cmpres and .scene       the models, and how they are placed, lit and animated
//
// A file that is missing or damaged is left out, and the board gets the original music or background that it would
// have had without it.
//
// Music: the game plays a sound by its number in the disc's sound archive, which ends at 172. Tracks get numbers far
// above that. Where the archive is asked about such a number, it answers with what it says about the original sound
// that the track replaces, apart from the volume and the file.
//
// Both kinds of file are read through a few extra files on the disc (see custom_boards.h), whose contents and size
// change here.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
//
// Which sound each use of music in a .yaml stands for, and that a list of tracks follows the layouts, come from Custom
// Street Map Manager, https://github.com/FortuneStreetModding/csmm-qt (GPL-3.0, by its contributors).
#include "fs_board_media.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>

#include "abi_bridge.h"
#include "boardfile/media.h"
#include "custom_boards.h"
#include "fs_guest.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace fs = std::filesystem;

namespace BoardMedia {
namespace {

using ::GuestFunctions::Entry;
using ::GuestFunctions::NextTranslation;
using Bytes = std::vector<uint8_t>;

// ---- files ----

// Boards are made on Windows, where "Song.brstm" also finds "song.BRSTM".
fs::path FindFile(const fs::path& folder, const std::string& name) {
    const auto lower = [](std::string text) {
        for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    };
    std::error_code error;
    const fs::path exact = folder / RuntimeConfigFile::PathFromUtf8(name);
    if (fs::is_regular_file(exact, error)) return exact;
    const std::string wanted = lower(name);
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (lower(RuntimeConfigFile::PathToUtf8(it->path().filename())) == wanted && it->is_regular_file(ignored))
            return it->path();
    }
    return {};
}

// 0 if there is none.
uint64_t FileSize(const fs::path& path) {
    std::error_code error;
    const uintmax_t size = fs::file_size(path, error);
    return error ? 0 : static_cast<uint64_t>(size);
}

Bytes ReadFile(const fs::path& path, size_t limit, uint64_t start = 0) {
    std::ifstream file(path, std::ios::binary);
    if (!file || !file.seekg(static_cast<std::streamoff>(start))) return {};
    Bytes bytes(limit);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(limit));
    bytes.resize(static_cast<size_t>(file.gcount()));
    return bytes;
}

// ---- extra files on the disc ----

constexpr uint32_t kMusicSlots = 8, kMusicRoom = 0x10000000u;    // 256 MB; one of Custom Street World Tour's has 122
constexpr uint32_t kBackgroundSlots = 4, kModelRoom = 0x2000000u, kSceneRoom = 0x100000u;
constexpr const char* kLanguages[] = {"EN", "UK", "DE", "ES", "FR", "IT"};

// A track on the disc. It stays while the game reads it, and gives way to another one when the slots run out.
struct MusicSlot {
    uint32_t sound = 0;
    uint64_t used = 0;
    fs::path file;
    uint32_t size = 0;    // 0 if the file no longer works
};
std::array<MusicSlot, kMusicSlots> g_musicSlots;
uint64_t g_clock = 0;

struct BackgroundSlot {
    Bytes models, scene;
};
std::array<BackgroundSlot, kBackgroundSlots> g_backgroundSlots;
uint32_t g_backgroundSlot = 0;
std::string g_background;

std::string MusicPath(uint32_t slot) { return "/sound/stream/custom_" + std::to_string(slot) + ".brstm"; }
std::string BackgroundName(uint32_t slot) { return "custom_" + std::to_string(slot); }
std::string ScenePath(uint32_t slot) { return "/scene/" + BackgroundName(slot) + ".scene"; }

// The game loads the background made for its language. A board has one for all of them.
std::vector<std::string> ModelPaths(uint32_t slot) {
    std::vector<std::string> paths{"/bg/" + BackgroundName(slot) + ".cmpres"};
    for (const char* language : kLanguages)
        paths.push_back(std::string("/bg/lang") + language + '/' + BackgroundName(slot) + '_' + language + ".cmpres");
    return paths;
}

// ---- music ----

struct Track {
    fs::path file;
    uint32_t volume;
    uint32_t original;    // the sound that it replaces
};
constexpr uint32_t kFirstSound = 0x10000u;
std::vector<Track> g_tracks;    // of every match so far, so that a number never means another track

const Track* FindTrack(uint32_t sound) {
    return sound >= kFirstSound && sound - kFirstSound < g_tracks.size() ? &g_tracks[sound - kFirstSound] : nullptr;
}

constexpr uint32_t kMusicTable = 0x8047CCB0u, kJingleTable = 0x8047CE90u;    // {Mario, Dragon Quest, ...} by number

// What the .yaml calls each piece of music, and its number in one of the two tables.
struct Use {
    const char* name;
    bool jingle;
    uint32_t number;
};
constexpr Use kUses[] = {
    {"map", false, 0}, {"stock", false, 26}, {"ventureCards", false, 25}, {"auction", false, 27},
    {"targetMet", false, 23}, {"win", false, 24}, {"roundTheBlocks", false, 28}, {"memoryBlock", false, 29},
    {"dartOfGold", false, 30}, {"slurpodromeSelect", false, 31}, {"slurpodromeRace", false, 32},
    {"guestAppear", true, 105}, {"guestLeave", true, 106}, {"badVentureCard", true, 104}, {"takeAbreak", true, 100},
    {"promotionMii", true, 95}, {"promotionMario", true, 96}, {"promotionDragonQuest", true, 97},
    {"forcedBuyout", true, 99}, {"domination", true, 98}, {"bankruptcy", true, 101}, {"roundTheBlocksWin", true, 108},
    {"roundTheBlocks777", true, 109}, {"slurpodromeStart", true, 102}, {"slurpodromeWin", true, 103},
};

// The sounds of the board being played for each use: one, or one for each layout. 0 where a file doesn't work.
std::map<const Use*, std::vector<uint32_t>> g_music;

uint32_t MusicFor(bool jingle, uint32_t number) {
    for (const auto& [use, sounds] : g_music) {
        if (use->jingle != jingle || use->number != number) continue;
        const uint32_t layout = Memory::Read32(FsGuest::kSwitchState);
        return sounds[std::min<size_t>(layout, sounds.size() - 1)];
    }
    return 0;
}

// Why a track can't be played, or an empty text.
std::string CheckTrack(const fs::path& file) {
    const uint64_t size = FileSize(file);
    return size > kMusicRoom ? "It is too large." : boardfile::checkMusic(ReadFile(file, 0x10000), size);
}

void FindMusic(const CustomBoards::Playing& board) {
    std::map<std::pair<std::string, uint32_t>, uint32_t> known;    // the same track is often named for several uses
    for (const Use& use : kUses) {
        const auto it = board.settings.music.find(use.name);
        if (it == board.settings.music.end() || it->second.empty()) continue;
        const uint32_t original = Memory::Read32((use.jingle ? kJingleTable : kMusicTable) + use.number * 12);
        std::vector<uint32_t> sounds;
        for (const boardfile::MusicTrack& track : it->second) {
            const auto [entry, isNew] = known.try_emplace({track.file, original}, 0);
            if (isNew) {
                const fs::path path = FindFile(board.folder, track.file + ".brstm");
                const std::string problem = path.empty() ? "There is no such file." : CheckTrack(path);
                if (problem.empty()) {
                    entry->second = kFirstSound + static_cast<uint32_t>(g_tracks.size());
                    const int volume = std::clamp(track.volume.value_or(50), 0, 127);
                    g_tracks.push_back({path, static_cast<uint32_t>(volume), original});
                } else {
                    RT_LOG(RT_TAG_RUNTIME) << "Music " << track.file << ".brstm is left out. " << problem << std::endl;
                }
            }
            sounds.push_back(entry->second);
        }
        g_music[&use] = std::move(sounds);
    }
}

// Puts a track on the disc for as long as it plays.
uint32_t PutOnDisc(uint32_t sound) {
    uint32_t slot = 0;
    for (uint32_t i = 0; i < kMusicSlots; ++i) {
        if (g_musicSlots[i].sound == sound) { slot = i; break; }
        if (g_musicSlots[i].used < g_musicSlots[slot].used) slot = i;
    }
    MusicSlot& place = g_musicSlots[slot];
    if (place.sound != sound) {
        // It may have changed since the match started. Without a size, the game skips the music.
        place.file = FindTrack(sound)->file;
        place.size = CheckTrack(place.file).empty() ? static_cast<uint32_t>(FileSize(place.file)) : 0;
        place.sound = sound;
        DvdSetFileSize(MusicPath(slot), place.size);
    }
    place.used = ++g_clock;
    return slot;
}

// ---- background ----

// False if there is no such file in the folder; most often it is one of the disc's.
bool ReadBackground(const fs::path& folder, const std::string& name, BackgroundSlot& files, std::string& problem) {
    if (name.empty()) return false;
    const fs::path models = FindFile(folder, name + ".cmpres");
    if (models.empty()) return false;
    const fs::path scene = FindFile(folder, name + ".scene");
    if (scene.empty()) problem = "There is no " + name + ".scene file.";
    else if (FileSize(models) > kModelRoom || FileSize(scene) > kSceneRoom)
        problem = "Its files are too large.";
    else {
        files.models = ReadFile(models, static_cast<size_t>(FileSize(models)));
        files.scene = ReadFile(scene, static_cast<size_t>(FileSize(scene)));
        problem = boardfile::checkBackground(files.models, std::string(files.scene.begin(), files.scene.end()));
    }
    return true;
}

void FindBackground(const CustomBoards::Playing& board) {
    const std::string& name = board.settings.background;
    BackgroundSlot files;
    std::string problem;
    if (!ReadBackground(board.folder, name, files, problem)) return;
    if (!problem.empty()) {
        RT_LOG(RT_TAG_RUNTIME) << "Background " << name << " is left out. " << problem << std::endl;
        return;
    }
    // Another name than the last time, in case the game still holds on to that one.
    g_backgroundSlot = (g_backgroundSlot + 1) % kBackgroundSlots;
    DvdSetFileSize(ScenePath(g_backgroundSlot), static_cast<uint32_t>(files.scene.size()));
    for (const std::string& path : ModelPaths(g_backgroundSlot))
        DvdSetFileSize(path, static_cast<uint32_t>(files.models.size()));
    g_backgroundSlots[g_backgroundSlot] = std::move(files);
    g_background = BackgroundName(g_backgroundSlot);
}

} // namespace

// ---- for the rest of the program ----

std::optional<bool> OwnBackgroundHas(const fs::path& folder, const std::string& background, const std::string& model) {
    BackgroundSlot files;
    std::string problem;
    if (!ReadBackground(folder, background, files, problem) || !problem.empty()) return std::nullopt;
    return boardfile::hasModel(files.models, model);
}

void MatchStarting(const CustomBoards::Playing* board) {
    g_music.clear();
    g_background.clear();
    if (!board) return;
    FindMusic(*board);
    FindBackground(*board);
    const auto working = std::count_if(g_music.begin(), g_music.end(), [](const auto& use) {
        return std::any_of(use.second.begin(), use.second.end(), [](uint32_t sound) { return sound != 0; });
    });
    RT_LOG(RT_TAG_RUNTIME) << "The board brings " << working << " pieces of music of its own and "
                           << (g_background.empty() ? "no background" : "its background") << std::endl;
}

uint32_t MapMusic() { return MusicFor(false, 0); }
const std::string& Background() { return g_background; }

std::vector<DiscFile> DiscFiles() {
    std::vector<DiscFile> files;
    for (uint32_t i = 0; i < kMusicSlots; ++i) files.push_back({MusicPath(i), kMusicRoom});
    for (uint32_t i = 0; i < kBackgroundSlots; ++i) {
        files.push_back({ScenePath(i), kSceneRoom});
        for (const std::string& path : ModelPaths(i)) files.push_back({path, kModelRoom});
    }
    return files;
}

bool ReadDiscFile(const std::string& dvdPath, uint32_t offset, uint32_t length, Bytes& out) {
    if (dvdPath.find("/custom_") == std::string::npos) return false;
    out.assign(length, 0);
    const auto copy = [&](const Bytes& bytes, size_t start) {
        if (start < bytes.size()) std::copy_n(bytes.begin() + start, std::min<size_t>(length, bytes.size() - start), out.begin());
    };
    for (uint32_t i = 0; i < kMusicSlots; ++i) {
        if (dvdPath != MusicPath(i)) continue;
        g_musicSlots[i].used = ++g_clock;
        copy(ReadFile(g_musicSlots[i].file, length, offset), 0);
        return true;
    }
    for (uint32_t i = 0; i < kBackgroundSlots; ++i) {
        const auto& [models, scene] = g_backgroundSlots[i];
        const std::vector<std::string> paths = ModelPaths(i);
        const bool isScene = dvdPath == ScenePath(i);
        if (!isScene && std::find(paths.begin(), paths.end(), dvdPath) == paths.end()) continue;
        copy(isScene ? scene : models, offset);
        return true;
    }
    return false;
}

// ---- which sound ----

// The game has a GameManager from the start of a match to its end. Menus keep their music.
bool InMatch() { return Memory::Read32(0x8081774Cu) != 0; }

// Game::ConvBGMID(number, theme), for background music, and Game::ConvSEID(number, theme), for jingles.
extern "C" void FS_ConvBGMID(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801CC838u);
    const uint32_t number = ctx->gpr[3];
    // 0 is also the music of an original board; custom_boards.cpp asks for the board's own by itself.
    const uint32_t sound = number != 0 && !g_music.empty() && InMatch() ? MusicFor(false, number) : 0;
    if (sound != 0) ctx->gpr[3] = sound;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01CC838, FS_ConvBGMID, "FS_ConvBGMID");

extern "C" void FS_ConvSEID(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801CC8FCu);
    const uint32_t sound = !g_music.empty() && InMatch() ? MusicFor(true, ctx->gpr[3]) : 0;
    if (sound != 0) ctx->gpr[3] = sound;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01CC8FC, FS_ConvSEID, "FS_ConvSEID");

// ---- the sound archive ----

// nw4r::snd::detail::SoundArchiveFileReader::GetSoundType(sound)
extern "C" void FS_GetSoundType(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x803888F0u);
    if (const Track* track = FindTrack(ctx->gpr[4])) ctx->gpr[4] = track->original;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF03888F0, FS_GetSoundType, "FS_GetSoundType");

// ...::ReadSoundInfo(sound, out). In `out`, the file is at 0 and the volume at 0x10.
extern "C" void FS_ReadSoundInfo(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x803889E0u);
    const uint32_t sound = ctx->gpr[4], out = ctx->gpr[5];
    const Track* track = FindTrack(sound);
    if (track) ctx->gpr[4] = track->original;
    (*next)(ctx);
    if (!track || ctx->gpr[3] == 0) return;
    Memory::Write32(out, sound);    // the file gets the number of the sound
    Memory::Write32(out + 0x10u, track->volume);
}
REGISTER_NATIVE_WRAPPER_AS(0xF03889E0, FS_ReadSoundInfo, "FS_ReadSoundInfo");

// ...::ReadStrmSoundInfo(sound, out)
extern "C" void FS_ReadStrmSoundInfo(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80388C00u);
    if (const Track* track = FindTrack(ctx->gpr[4])) ctx->gpr[4] = track->original;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0388C00, FS_ReadStrmSoundInfo, "FS_ReadStrmSoundInfo");

// ...::ReadFileInfo(file, out): its size, the size of its wave data, its path, and its places inside the archive.
extern "C" void FS_ReadFileInfo(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80389310u);
    const uint32_t file = ctx->gpr[4], out = ctx->gpr[5];
    if (!FindTrack(file)) { (*next)(ctx); return; }
    const uint32_t slot = PutOnDisc(file);
    const uint32_t size = g_musicSlots[slot].size;
    if (size != 0) {
        Memory::Write32(out, size);
        Memory::Write32(out + 4u, 0);
        Memory::Write32(out + 8u, CustomBoards::PutText(MusicPath(slot)));
        Memory::Write32(out + 0xCu, 0);
    }
    ctx->gpr[3] = size != 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0389310, FS_ReadFileInfo, "FS_ReadFileInfo");

// Sound::Handle::Play(sound), which applies the music volume from the options to the numbers that it knows as music.
extern "C" void FS_SoundHandlePlay(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8000DF24u);
    const uint32_t handle = ctx->gpr[3];
    const bool custom = FindTrack(ctx->gpr[4]) != nullptr;
    (*next)(ctx);
    if (!custom || ctx->gpr[3] == 0) return;
    const uint32_t playing = Memory::Read32(handle + 0x10u), manager = Memory::Read32(0x8081724Cu);
    if (playing == 0) return;
    const uint32_t result = ctx->gpr[3];
    {
        const FsGuest::Stack stack(ctx);
        ctx->fpr[1].d = Memory::ReadFloat32(manager + 4u);
        FsGuest::Call(ctx, 0x8037E5D0u, {playing, 0});    // BasicSound::SetVolume(volume, frames)
    }
    ctx->gpr[3] = result;
}
REGISTER_NATIVE_WRAPPER_AS(0xF000DF24, FS_SoundHandlePlay, "FS_SoundHandlePlay");

} // namespace BoardMedia
