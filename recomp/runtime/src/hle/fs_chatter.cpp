// What the characters say to each other during a match, off unless the player wants it.
//
// The original has this as "Chat speed" in its own options: Normal, Fast or No chat. Its rules look at that one byte of
// the match settings before each remark, so nothing else has to change. The game keeps the choice in the save and starts
// a new save with Normal. Here it is kept in Config.toml instead, so that it is off for the saves people already have
// and without one, and the game's own options show and change that.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_chatter.h"

#include <array>
#include <atomic>
#include <optional>
#include <string>

#include <toml.hpp>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_match_entry.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"

namespace FsChatter {
namespace {
constexpr const char* kSection = "chat";
constexpr const char* kName = "characters";
constexpr std::array<const char*, 3> kWords{"normal", "fast", "none"};    // as the game numbers them

constexpr uint32_t kChat = 0x22E;            // in Game::GAMESELECT_INFO
constexpr uint32_t kMode = 0x38;             // in Game::GameProgress
constexpr uint32_t kModeRemark = 132;        // Game::GPProcChat: a remark is on the screen

// Game::OutOptionMenuUI, the options of the main menu: the line that is selected and its choice, and the line for chat.
constexpr uint32_t kLine = 0x30, kChoice = 0x38, kChatLine = 0x110, kChatChoice = 0x11C, kChatNumber = 1;

Chat Load() {
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        if (file.is_table() && file.contains(kSection)) {
            const toml::value& section = file.at(kSection);
            if (section.is_table() && section.contains(kName) && section.at(kName).is_string())
                for (std::size_t i = 0; i < kWords.size(); ++i)
                    if (section.at(kName).as_string() == kWords[i]) return static_cast<Chat>(i);
        }
    } catch (const std::exception&) {
        // No settings yet, or none that can be read: the default.
    }
    return Chat::None;
}

std::atomic<Chat>& Setting() {
    static std::atomic<Chat> chat{Load()};
    return chat;
}

std::optional<Chat> g_shared;    // only on the game's thread

void Apply() {
    if (const uint32_t settings = FsMatchEntry::Settings()) Memory::Write8(settings + kChat, static_cast<uint8_t>(g_shared.value_or(Get())));
}
} // namespace

Chat Get() { return Setting(); }

void Set(Chat chat) {
    if (Setting().exchange(chat) == chat) return;
    RuntimeConfigFile::WriteSetting(kSection, kName, std::string("\"") + kWords[static_cast<std::size_t>(chat)] + "\"");
}

void SetShared(Chat chat) { g_shared = chat; }

void MatchStarting() { Apply(); }

void BeforeFrame(uint32_t progress) {
    // A remark that is on the screen looks up its times by the setting, and there are none for no chat.
    if (Memory::Read32(progress + kMode) != kModeRemark) Apply();
}

void MatchEnding() { g_shared.reset(); }

// Game::GameOptionMenuUI::ReadGSI() and Game::OutOptionMenuUI::ReadGSI(): the options, in a match and from the main
// menu, look up what is set.
extern "C" void FS_ReadMatchOptions(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E05A4u);
    Apply();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E05A4, FS_ReadMatchOptions, "FS_ReadMatchOptions");

extern "C" void FS_ReadMenuOptions(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E1404u);
    Apply();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E1404, FS_ReadMenuOptions, "FS_ReadMenuOptions");

// Game::Sys::SetupGSIToUserData(): both have written down what the player chose, and it goes into the save.
extern "C" void FS_OptionsChosen(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801EEE84u);
    if (const uint32_t settings = FsMatchEntry::Settings(); settings != 0 && !g_shared)
        if (const uint8_t chosen = Memory::Read8(settings + kChat); chosen < kWords.size()) Set(static_cast<Chat>(chosen));
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01EEE84, FS_OptionsChosen, "FS_OptionsChosen");

// Game::OutOptionMenuUI::Default(): the "Default" button.
extern "C" void FS_DefaultOptions(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E110Cu);
    const uint32_t menu = ctx->gpr[3];
    const FsGuest::Stack stack(ctx);
    (*next)(ctx);
    FsGuest::Call(ctx, 0x801E009Cu, {menu + kChatLine, static_cast<uint32_t>(Chat::None)});    // COptionMenuCaption::Activate
    if (Memory::Read32(menu + kLine) == kChatNumber) Memory::Write32(menu + kChoice, static_cast<uint32_t>(Chat::None));
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E110C, FS_DefaultOptions, "FS_DefaultOptions");

// Game::OutOptionMenuUI::IsDefaultDiffParam(): whether that button would change anything. The original compares with
// Normal, which is 0.
extern "C" void FS_OptionsDiffer(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E1048u);
    const uint32_t at = ctx->gpr[3] + kChatChoice, choice = Memory::Read32(at);
    Memory::Write32(at, choice != static_cast<uint32_t>(Chat::None));
    (*next)(ctx);
    Memory::Write32(at, choice);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E1048, FS_OptionsDiffer, "FS_OptionsDiffer");

} // namespace FsChatter
