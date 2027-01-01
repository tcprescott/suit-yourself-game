// Saves without a word: no "Saving in progress. Please do not touch the Power Button or RESET.", and no wait for
// people to read it. A small card in the corner turns instead (fs_saving_sign.cpp). The first start creates the save file without asking.
//
// The original shows that window for three seconds, although writing takes a moment. The warning was for a console
// whose memory could be damaged halfway. Here WiiCompiled writes a copy beside the save (nand_async.cpp), and puts it in
// the save's place once all of it is on the disk, so whatever ends the program leaves the old save or the new one.
//
// Whoever saves waits for SaveLoad::NowSaving::IsEnd, and still does. It only comes sooner.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <cstdint>

#include "abi_bridge.h"
#include "fs_saving_sign.h"
#include "guest_function_imports.h"
#include "memory.h"

// nand_api.cpp
extern "C" int32_t NANDOpen_HLE(uint32_t path, uint32_t file, uint32_t mode);
extern "C" int32_t NANDGetLength_HLE(uint32_t file, uint32_t length);
extern "C" int32_t NANDClose_HLE(uint32_t file);

namespace FsSaving {
namespace {

// SaveLoad::NowSaving::cAccess: one time of loading or saving. exec goes through its steps.
constexpr uint32_t kJob = 0x30, kStep = 0x38, kAskedFrom = 0x3C, kWait = 0x4C, kNextWindow = 0x58, kNextMessage = 0x5C;
constexpr uint32_t kJobSave = 1;    // the others load
constexpr uint32_t kNone = 0xFFFFFFFFu;

enum Step : uint32_t {
    kWritten = 0,     // waits until the save file is read or written
    kWrite = 1,
    kAsk = 4,         // "Create a save file for Fortune Street?", when one of the game's three files is missing
    kMakeRoom = 6,    // what a yes leads to: check the free space, then write new files
    kCreate = 8,
    kCreated = 9,
    kDelete = 15,     // a damaged save, after a yes
    kDeleted = 16,
};

// The messages that only say what is going on, as places in the game's list for these steps.
constexpr uint32_t kSaving = 1, kDeleting = 6;

// Whether there is no user.dat, or an empty one: the first start makes an empty file and then fills it, and was stopped
// in between.
bool NoSave(uint32_t scratch) {
    constexpr uint32_t kFileNames = 0x8040E874, kRead = 1;
    constexpr int32_t kNoSuchFile = -12;
    const uint32_t file = scratch, length = scratch + 0xA0;    // a NANDFileInfo has 0x8C bytes
    const int32_t opened = NANDOpen_HLE(Memory::Read32(kFileNames + 4), file, kRead);
    if (opened != 0) return opened == kNoSuchFile;
    const bool empty = NANDGetLength_HLE(file, length) == 0 && Memory::Read32(length) == 0;
    NANDClose_HLE(file);
    return empty;
}

// Answers the question about a new save file, if there is none. A yes would replace the player's own file if only
// another one is missing, so then the game still asks. A damaged file, a full disk and a failed write have steps of
// their own, and still show their messages.
void CreateWithoutAsking(uint32_t access, uint32_t scratch) {
    if (Memory::Read32(access + kStep) != kAsk || !NoSave(scratch)) return;
    Memory::Write32(access + kAskedFrom, kAsk);
    Memory::Write32(access + kStep, kMakeRoom);
}

// After a step: takes back the window it asked for, if that only says to wait, and the time it would stand.
void DontWait(uint32_t access) {
    const uint32_t message = Memory::Read32(access + kNextMessage);
    if (message == kSaving || message == kDeleting) {
        Memory::Write32(access + kNextWindow, kNone);
        Memory::Write32(access + kNextMessage, kNone);
    }
    switch (Memory::Read32(access + kStep)) {
    case kWritten: case kWrite: case kCreate: case kCreated: case kDelete: case kDeleted:
        Memory::WriteFloat32(access + kWait, 0.0f);
        break;
    default:
        break;
    }
}
} // namespace

// SaveLoad::NowSaving::cAccess::Start: for a save, it only opens the window and makes the icon, and goes to the step
// that writes. The game manages without either: it looks whether they are there before it closes them.
extern "C" void FS_SaveStart(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8021663Cu);
    const uint32_t access = ctx->gpr[3];
    if (Memory::Read32(access + kJob) != kJobSave) {
        (*next)(ctx);
        return;
    }
    Memory::Write32(access + kStep, kWrite);
    Memory::WriteFloat32(access + kWait, 0.0f);
    FsSavingSign::Began();
}
REGISTER_NATIVE_WRAPPER_AS(0xF021663C, FS_SaveStart, "FS_SaveStart");

extern "C" void FS_SaveSteps(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x802168D0u);
    const uint32_t access = ctx->gpr[3];
    CreateWithoutAsking(access, ctx->gpr[1] - 0x100);    // below the stack of the function that is about to run
    (*next)(ctx);
    DontWait(access);
    if (Memory::Read32(access + kJob) == kJobSave && Memory::Read32(access + kStep) <= kWrite) FsSavingSign::GoesOn();
}
REGISTER_NATIVE_WRAPPER_AS(0xF02168D0, FS_SaveSteps, "FS_SaveSteps");

} // namespace FsSaving
