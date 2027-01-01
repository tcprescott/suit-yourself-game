// Natives only Fortune Street needs. 0xF....... names the game's own 0x8....... address.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "abi_bridge.h"
#include "fs_board_browser.h"
#include "fs_freeze.h"
#include "fs_game_menu.h"
#include "fs_icons.h"
#include "fs_map_icons.h"
#include "fs_mii_face.h"
#include "fs_input.h"
#include "fs_invitation.h"
#include "fs_jump.h"
#include "fs_list_panel.h"
#include "fs_mouse.h"
#include "fs_online_watch.h"
#include "fs_party.h"
#include "fs_party_join.h"
#include "fs_prompts.h"
#include "fs_report.h"
#include "fs_room_browser.h"
#include "fs_seats.h"
#include "fs_speed.h"
#include "fs_statistics_page.h"
#include "fs_test_mode.h"
#include "fs_test_state.h"
#include "fs_title_label.h"
#include "fs_update.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace {
std::vector<char> LoadFont(const char* name) {
    std::ifstream in(RuntimeConfigFile::ApplicationDataDirectory() / name, std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.empty()) RT_LOG(RT_TAG_OS) << "system font " << name << " is missing" << std::endl;
    return data;
}
} // namespace

// __OSReadROM: the boot ROM's fonts, served from Dolphin's free replacements.
extern "C" uint32_t FS_OSReadROM(uint32_t buffer, uint32_t length, uint32_t offset) {
    static const std::vector<char> western = LoadFont("font_western.bin");
    static const std::vector<char> japanese = LoadFont("font_japanese.bin");
    uint8_t* out = Memory::GetPointer(buffer, length);
    std::memset(out, 0, length);
    const auto overlay = [&](const std::vector<char>& font, uint32_t base) {
        const uint32_t lo = std::max(offset, base);
        const uint32_t hi = std::min<uint32_t>(offset + length, base + static_cast<uint32_t>(font.size()));
        if (lo < hi) std::memcpy(out + (lo - offset), font.data() + (lo - base), hi - lo);
    };
    overlay(japanese, 0x1AFF00u);
    overlay(western, 0x1FCF00u);
    return 1;
}
PPC_NATIVE_OVERRIDE(F02D16C0, FS_OSReadROM, uint32_t, (uint32_t buffer, uint32_t length, uint32_t offset), (buffer, length, offset));

extern "C" void OS_HLE_ProcessAlarmsDeferred(int maxToProcess);

// Shutdown::Manager::IsShutdownReq. The game's "wait for this file" loops spin on it with
// interrupts enabled; that is the only place a completed read can be delivered.
extern "C" uint32_t FS_IsShutdownReq() {
    OS_HLE_ProcessAlarmsDeferred(32);
    const uint32_t manager = Memory::Read32(0x808172B8u);
    return manager != 0 && Memory::Read32(manager) != 0 ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(F001866C, FS_IsShutdownReq, uint32_t, (), ());

namespace aurora::video { void notify_input() noexcept; }    // lib/video.hpp in Aurora

// ---- Keyboard, mouse and controller buttons as Wii Remote 1; see fs_input.cpp ----
// Key::Manager::Update: once per frame. Slot 0 is kept away from the absent Bluetooth channel, then
// filled in from the keyboard, mouse and controllers; the game derives press, release and repeat from the held buttons.
extern "C" void FS_KeyManagerUpdate(CpuContext* ctx) {
    const uint32_t slot = Memory::Read32(ctx->gpr[3]);
    Memory::Write8(slot + 0x02u, 0);
    static const auto next = ::GuestFunctions::NextTranslation(0x8000CBA4u);
    (*next)(ctx);
    Memory::Write8(slot + 0x02u, 1);
    FsParty::EveryFrame(ctx);
    const uint32_t scripted = FsTestMode::Buttons();
    uint32_t hold = FsInput::TakeButtons();
    OnlineWatch::NoteButtons(hold);
    uint32_t other = FsMouse::TakePrompt() | FsJump::Buttons() | FsGameMenu::Buttons() | scripted;    // of no device in particular
    FsStatisticsPage::TakeButtons(hold, other);
    FsRoomBrowser::TakeButtons(hold, other);
    FsBoardBrowser::TakeButtons(hold, other);
    FsListPanel::TakeButtons(hold, other);
    FsGameMenu::NextFrame();
    hold = FsPartyJoin::EveryFrame(hold | other, other);
    // The icons on screen follow the device in use. The other slots are real Wii Remotes.
    if (scripted != 0) {
        FsInput::Used(FsInput::Device::Keyboard);
        aurora::video::notify_input();    // or the picture goes dark after a few minutes, as if nobody played
    }
    bool remote = FsTestMode::AsRemote() && (scripted != 0 || FsInput::Frame() == 1);
    const bool oneEach = FsPartyJoin::OneEach();
    for (uint32_t i = 1; i < 4; ++i) remote |= !oneEach && Memory::Read8(slot + i * 0x1020u + 0x02u) != 0 && Memory::Read32(slot + i * 0x1020u + 0x08u) != 0;
    if (remote) FsInput::Used(FsInput::Device::Remote);
    FsIcons::Update();
    FsMapIcons::Update();
    FsMiiFace::EveryFrame(ctx);
    FsPrompts::EveryFrame(ctx);
    FsSpeed::NoteButtons(hold);
    FsTitleLabel::Update();
    FsUpdate::EveryFrame();
    FsJump::EveryFrame();
    FsTestState::EveryFrame();
    FsReport::EveryFrame();
    FsInvitation::EveryFrame();
    FsFreeze::Beat();
    const auto fill = [](uint32_t at, uint32_t buttons) {
        Memory::Write8(at + 0x02u, 1);
        Memory::Write32(at + 0x08u, buttons);
        Memory::WriteFloat32(at + 0x14u, 0.0f);
        Memory::WriteFloat32(at + 0x18u, -1.0f);
        Memory::WriteFloat32(at + 0x1Cu, 0.0f);
        Memory::Write8(at + 0x64u, 0);
        Memory::Write8(at + 0x65u, 0);
        Memory::Write8(at + 0x1010u, 4);
    };
    // Our own list during a match obeys whoever has the turn.
    const uint32_t progress = Memory::Read32(0x80817708u), settings = Memory::Read32(0x8081727Cu);
    int onTurn = -1;
    if (oneEach && progress != 0 && settings != 0)
        if (const uint32_t player = Memory::Read32(progress + 0x408u); player < 4) onTurn = static_cast<int>(Memory::Read32(settings + 0x218u + player * 0x84u + 0x60u));
    for (int i = 0; i < 4; ++i) {
        if (i != 0 && !oneEach) break;
        const uint32_t buttons = FsSeats::Buttons(i, !oneEach, (i == 0 && FsPartyJoin::IsOpen() ? hold : 0) | FsPartyJoin::Buttons(i));
        fill(slot + static_cast<uint32_t>(i) * 0x1020u, buttons);
        if (i == onTurn) hold = buttons;
    }
    FsGameMenu::NoteButtons(hold);
}
REGISTER_NATIVE_WRAPPER_AS(0xF000CBA4, FS_KeyManagerUpdate, "FS_KeyManagerUpdate");

// Key::RemoconManager::SetVirtualKeyIndex(port, index): the keyboard always counts as held upright.
extern "C" void FS_SetVirtualKeyIndex(CpuContext* ctx) {
    if (ctx->gpr[4] == 0 || FsPartyJoin::OneEach()) ctx->gpr[5] = 0;
    static const auto next = ::GuestFunctions::NextTranslation(0x80067FA0u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0067FA0, FS_SetVirtualKeyIndex, "FS_SetVirtualKeyIndex");

// The tag <btn_A> in the game's texts ("Press the <btn_A> Button") writes a plain letter A. With other icons on
// screen it draws the button instead, as <mark_btn_A> does in other texts.
extern "C" void FS_TextTagButtonA(CpuContext* ctx) {
    static const auto letter = ::GuestFunctions::NextTranslation(0x8010DCD4u);
    static const auto icon = ::GuestFunctions::NextTranslation(0x8010DAE8u);
    (*(FsIcons::Showing() ? icon : letter))(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF010DCD4, FS_TextTagButtonA, "FS_TextTagButtonA");

// ---------------------------------------------------------------------------
// Player faces
//
// GameAvatar::CreateFaceIconTex draws a face, copies it out of the frame buffer
// with GXCopyTex, then calls Texture::Obj::Update, which stores the data cache
// over the copy. On the console that store has nothing to write, because the
// lines were invalidated before the copy. The runtime takes a store as "the CPU
// wrote new pixels here" and throws the copy away, which left every face empty.
// CreateFaceIconTex is the only caller, so the store is dropped.
// ---------------------------------------------------------------------------
extern "C" void FS_TextureObjUpdate(CpuContext*) {}
REGISTER_NATIVE_WRAPPER_AS(0xF006428C, FS_TextureObjUpdate, "FS_TextureObjUpdate");
