// Leaves the Wii Remote out of the game: it is played with a keyboard and mouse.
//
// Skipped: the wrist strap picture at startup, "Hold the Wii Remote horizontally" after the company logos and in
// menus, the choice between one remote each and a shared one, adding remotes, and the warnings about a remote's
// battery and connection. Players on one computer share the controls, except with phones as controllers.
//
// Taken out: the grip setting, the pictures of remotes, and the strip of four lights that says which remote it is.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include "abi_bridge.h"
#include "fs_mods.h"
#include "fs_party_join.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsWiiRemote {
namespace {

// ---- startup ----

// Strap::Disp::exec shows the wrist strap picture while the first files load. Its states: 0 and 1 fade the picture
// in, 2 loads and waits, 3 waits for a button, 4 fades out, 7 starts the company logos. The loading still happens,
// under the fade that hides the picture, and the waiting does not.
constexpr uint32_t kStrapState = 0x2C, kStrapTime = 0x28;

void SkipStrap(uint32_t strap) {
    const uint32_t state = Memory::Read32(strap + kStrapState);
    if (state <= 1) {
        Memory::Write32(strap + kStrapState, 2);
        Memory::WriteFloat32(strap + kStrapTime, 0.0f);    // state 2 loads when it sees a time of 0
    } else if (state <= 4 && Memory::ReadFloat32(strap + kStrapTime) != 0.0f) {
        Memory::WriteFloat32(strap + kStrapTime, 60.0f);   // longer than any of them waits
    }
}

// ---- words ----

// A change to one message. The game's own text stays in its file on the disc; only the words to look for are here.
// The new words must not be longer than the old ones, because the text is changed where it lies.
struct Change {
    uint32_t message;
    std::string_view from;
    std::string_view to;
    bool whole = false;    // replaces the whole message, if it has these words
};

constexpr Change kChanges[] = {
    // Rolling the die: there is nothing to shake.
    {2814, " or shake the Wii Remote", ""},
    {2814, " ou agite la télécommande Wii", ""},
    {2814, " o agita<n>el mando de Wii", ""},
    // The computer plays for somebody who is out for lunch.
    {3004, "the Wii console (COM)", "the computer"}, {3004, "à la console Wii (IA)", "à l'ordinateur"},
    {3004, "la consola Wii<n>(COM)", "el ordenador"},
    {3005, "The Wii console (COM)", "The computer"}, {3005, "La console Wii (IA)", "L'ordinateur"},
    {3005, "La consola Wii (COM)", "El ordenador"},
    // Trades and auctions between people who share the controls.
    {3040, "Wii Remote", "controls"}, {3040, "télécommande Wii", "manette"}, {3040, "mando de Wii", "mando"},
    {3135, "Wii Remote", "controls"}, {3135, "télécommande Wii", "manette"}, {3135, "mando de Wii", "mando"},
    {3136, "Wii Remote", "controls"}, {3136, "télécommande Wii", "manette"}, {3136, "mando de Wii", "mando"},
    {3138, "Wii Remote", "controls"}, {3138, "télécommande Wii", "manette"}, {3138, "mando de Wii", "mando"},
    {3140, "Wii Remote", "controls"}, {3140, "télécommande Wii", "manette"}, {3140, "mando de Wii", "mando"},
    {3142, "Wii Remote", "controls"}, {3142, "télécommande Wii", "manette"}, {3142, "mando de Wii", "mando"},
    {3245, "Wii Remote", "controls"}, {3245, "télécommande Wii", "manette"}, {3245, "mando de Wii", "mando"},
    {3248, "Wii Remote", "controls"}, {3248, "télécommande Wii", "manette"}, {3248, "mando de Wii", "mando"},
    // The block minigame. Keys, mouse and remote can all select a block.
    {3496, " using the +Control Pad", ""}, {3496, " avec la manette\u00A0+", ""}, {3496, " con la cruz de control", ""},
    // The game shows a picture of the key or mouse button, so "Button" after it reads oddly. Spanish has no such word.
    {2814, "the <btn_A> Button", "<btn_A>"}, {2814, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3106, "the <btn_A> Button", "<btn_A>"}, {3106, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3111, "the <btn_A> Button", "<btn_A>"}, {3111, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3462, "the <btn_A> Button", "<btn_A>"}, {3462, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3463, "the <btn_A> Button", "<btn_A>"}, {3463, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3496, "the <btn_A> Button", "<btn_A>"}, {3496, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3514, "the <btn_A> Button", "<btn_A>"}, {3514, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3558, "the <btn_A> Button", "<btn_A>"}, {3558, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3559, "the <btn_A> Button", "<btn_A>"}, {3559, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3560, "the <btn_A> Button", "<btn_A>"}, {3560, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3561, "the <btn_A> Button", "<btn_A>"}, {3561, "sur le bouton <btn_A>", "sur <btn_A>"},
    {3627, "the <btn_A> Button", "<btn_A>"}, {3627, "sur le bouton <btn_A>", "sur <btn_A>"},
    // A tip about turning the Wii Remote. Ours is about the keys instead.
    {5146, "Wii Remote", "Rather use other keys? Press F10 and choose Options, then Controls.", true},
    {5146, "télécommande Wii", "Envie d'autres touches ? Appuie sur F10, puis Options et Controls.", true},
    {5146, "mando de Wii", "¿Prefieres otras teclas? Pulsa F10 y elige Options y Controls.", true},
    // There is no Mii Channel, and no Mii Plaza in it. Game > Miis in the menu bar adds the player's own Miis instead.
    {4270, "Wii console", "My Miis"}, {4270, "Console Wii", "Mes Mii"}, {4270, "Consola Wii", "Mis Mii"},
    {4252, "a Mii you've created on this Wii console", "another Mii"},
    {4252, "un Mii créé sur cette console Wii", "un autre Mii"}, {4252, "un Mii creado en esta consola Wii", "otro Mii"},
    {4242, " from the Mii Plaza", ""}, {4242, " de la place Mii", ""}, {4242, " de la Plaza Mii", ""},
    {4243, " saved on the Wii console", ""}, {4243, " sur la console Wii", ""}, {4243, "La consola Wii no tiene", "No tienes"},
    {4243, " Please create a Mii on the Mii Channel.", " Press F10 and choose Game, then Miis."},
    {4243, " Crée un Mii sur la chaîne Mii.", " Appuie sur F10 : Game > Miis."},
    {4243, " Crea un Mii en el Canal Mii.", " Pulsa F10: Game > Miis."},
    {4244, " Please check the Mii on the Mii Channel.", ""},
    {4244, " Merci de vérifier les données du Mii sur la chaîne Mii.", ""},
    {4244, "<n>Comprueba los personajes Mii en el Canal Mii.", ""},
    {4245, " on the Mii Plaza. You can create a new Mii on the Mii Channel.", ". Press F10 and choose Game, then Miis to add yours."},
    {4245, " sur la place Mii. Tu peux créer un nouveau Mii sur la chaîne Mii.", ". Appuie sur F10, puis Game et Miis."},
    {4245, " en la Plaza Mii.<n>Puedes crear uno en el Canal Mii.", ". Pulsa F10 y elige Game y Miis."},
    {4277, " from the Mii Plaza", ""}, {4277, " de la place Mii", ""}, {4277, " de la Plaza Mii", ""},
    {4279, " created on the Mii Channel", ""},
    {4279, " créé sur la chaîne Mii", ""},
    {4279, " creado en el Canal Mii", ""},
    {4288, "This Wii console has", "You have"}, {4288, " de la console Wii", ""}, {4288, "Esta consola Wii no tiene", "No tienes"},
    {4288, " Please go to the Mii Channel and create a new one.", " Press F10 and choose Game, then Miis to add yours."},
    {4288, " Va créer un nouveau Mii sur la chaîne Mii.", " Appuie sur F10, puis Game et Miis."},
    {4288, "<n>Crea uno nuevo en el Canal Mii.", "<n>Pulsa F10 y elige Game y Miis."},
    // Save errors the game was shipped without words for, in any language. A name for programmers stands there.
    {4338, "SYSTEM_MSG_OUT_save_data_message_17", "Can't read or write the save file.", true},
    {4339, "SYSTEM_MSG_OUT_save_data_message_18", "Can't read or write the save file.", true},
};

constexpr bool NothingGrows() {
    for (const Change& change : kChanges)
        if (!change.whole && change.to.size() > change.from.size()) return false;
    return true;
}
static_assert(NothingGrows());

// The table maps a message number to its UTF-8 text: buckets, then a list of {number, text, next}.
uint32_t FindText(uint32_t table, uint32_t message) {
    const uint32_t buckets = Memory::Read32(table), first = Memory::Read32(table + 4);
    if (buckets == 0 || Memory::Read32(table + 8) == 0) return 0;
    uint32_t node = Memory::Read32(first + message % buckets * 4);
    while (node != 0 && Memory::Read32(node) != message) node = Memory::Read32(node + 8);
    return node == 0 ? 0 : Memory::Read32(node + 4);
}

std::string ReadText(uint32_t address) {
    std::string text;
    while (const char c = static_cast<char>(Memory::Read8(address++))) text += c;
    return text;
}

void ChangeWords(uint32_t table) {
    for (const Change& change : kChanges) {
        const uint32_t address = FindText(table, change.message);
        if (address == 0) continue;
        std::string text = ReadText(address);
        const size_t room = text.size();
        size_t at = text.find(change.from);
        if (at == std::string::npos) continue;
        if (change.whole) {
            text = change.to;
        } else {
            for (; at != std::string::npos; at = text.find(change.from, at + change.to.size()))
                text.replace(at, change.from.size(), change.to);
        }
        if (text.size() > room) {
            RT_LOG(RT_TAG_RUNTIME) << "message " << change.message << " has no room for its new words" << std::endl;
            continue;
        }
        for (size_t i = 0; i <= text.size(); ++i) Memory::Write8(address + i, static_cast<uint8_t>(text.c_str()[i]));
    }
}

// ---- layouts ----

// Calls a game function with whole-number arguments. The caller of a hooked function expects the volatile
// registers to change; the link register is kept.
template <uint32_t Address>
uint32_t Call(CpuContext* ctx, std::initializer_list<uint32_t> arguments) {
    static const auto function = ::GuestFunctions::NextTranslation(Address);
    const uint32_t lr = ctx->lr;
    size_t i = 3;
    for (uint32_t argument : arguments) ctx->gpr[i++] = argument;
    (*function)(ctx);
    ctx->lr = lr;
    return ctx->gpr[3];
}

// An nw4r::lyt::Pane: its children, its place and its name.
constexpr uint32_t kPaneChildren = 0x14, kPaneY = 0x30, kPaneName = 0xBC;

// Finds a pane inside another one by name. 0 if there is none.
uint32_t FindPane(uint32_t pane, std::string_view name, int depth = 0) {
    if (ReadText(pane + kPaneName) == name) return pane;
    if (depth == 12) return 0;
    const uint32_t end = pane + kPaneChildren;
    for (uint32_t node = Memory::Read32(end); node != end && node != 0; node = Memory::Read32(node))
        if (const uint32_t found = FindPane(node - 4, name, depth + 1)) return found;
    return 0;
}

// The pane that holds all of a Scene::Layout::Obj.
uint32_t RootPane(uint32_t layout) { return Memory::Read32(layout + 0x50); }

void MovePane(uint32_t pane, float down) {
    if (pane != 0) Memory::WriteFloat32(pane + kPaneY, Memory::ReadFloat32(pane + kPaneY) - down);
}

// Puts a pane far below the screen. The game keeps showing and hiding some panes, but never moves these.
void Banish(uint32_t pane) { MovePane(pane, 4000.0f); }

// ---- the options ----

// Both options menus are made of five rows; the third is how the Wii Remote is held. It stays, and keeps the value
// from the save, but it is hidden, the others close the gap, and the selection steps over it.
constexpr uint32_t kGripRow = 2;
constexpr uint32_t kSelectedRow = 0x30, kRowSize = 0x48;

void HideGrip(CpuContext* ctx, uint32_t menu, uint32_t rows) {
    const uint32_t row = menu + rows + kGripRow * kRowSize;    // COptionMenuCaption: its name, then its choices
    Call<0x8016BD98u>(ctx, {Memory::Read32(row + 0x8), 0});    // BaseChildUI::Show
    for (uint32_t choice = 0; choice < Memory::Read32(row + 0x10); ++choice)
        Call<0x8016BD98u>(ctx, {Memory::Read32(row + 0x20 + choice * 4), 0});

    // The names of the rows, the bars behind the selected one, and the choices, each with how far it moves down.
    struct Move { std::string_view pane; float down; };
    constexpr float k1 = 4.0f, k2 = 13.0f, k4 = -13.0f, k5 = -4.0f;    // 35 between the rows becomes 44
    constexpr Move kMoves[] = {
        {"n_r_00", k1}, {"n_m_12", k1}, {"n_m_00", k1}, {"n_m_01", k1}, {"n_m_02", k1},
        {"n_r_01", k2}, {"n_m_13", k2}, {"n_m_03", k2}, {"n_m_04", k2}, {"n_m_05", k2},
        {"n_r_03", k4}, {"n_m_15", k4}, {"n_s_00", k4}, {"n_s_01", k4}, {"n_s_02", k4}, {"n_s_03", k4}, {"n_s_04", k4},
        {"n_r_04", k5}, {"n_m_16", k5}, {"n_s_06", k5}, {"n_s_07", k5}, {"n_s_08", k5}, {"n_s_09", k5}, {"n_s_10", k5},
    };
    const uint32_t root = RootPane(Memory::Read32(menu + 0x54));
    for (const Move& move : kMoves) MovePane(FindPane(root, move.pane), move.down);
}

// Runs a menu's own code for the buttons, then leaves the hidden row the way the player was going.
template <uint32_t Exec, uint32_t OnFocus>
void StepOverGrip(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(Exec);
    const uint32_t menu = ctx->gpr[3];
    const uint32_t before = Memory::Read32(menu + kSelectedRow);
    (*next)(ctx);
    if (Memory::Read32(menu + kSelectedRow) == kGripRow)
        Call<OnFocus>(ctx, {menu, before < kGripRow ? kGripRow + 1 : kGripRow - 1});
}
} // namespace

extern "C" void FS_StrapExec(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x802183D4u);
    SkipStrap(ctx->gpr[3]);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF02183D4, FS_StrapExec, "FS_StrapExec");

// Strap::Draw::DrawOpa: the wrist strap picture itself, and nothing else. The fade leaves it open for a frame or more
// before the company logos, so it is never drawn.
extern "C" void FS_StrapDraw(CpuContext*) {}
REGISTER_NATIVE_WRAPPER_AS(0xF021A3BC, FS_StrapDraw, "FS_StrapDraw");

// Strap::HoldingLogo::Start: how to hold the Wii Remote, after the company logos. It counts as shown at once
// (state 4), and leaves the white fade on, as the screen does when it ends, while the last files load.
extern "C" void FS_HoldingLogoStart(CpuContext* ctx) {
    static const auto getFade = ::GuestFunctions::NextTranslation(0x80046478u);
    static const auto setFadeEnable = ::GuestFunctions::NextTranslation(0x8004653Cu);
    const uint32_t lr = ctx->lr;
    Memory::Write32(ctx->gpr[3] + 0x18Cu, 4);
    (*getFade)(ctx);
    ctx->gpr[4] = 1;
    (*setFadeEnable)(ctx);
    ctx->lr = lr;
}
REGISTER_NATIVE_WRAPPER_AS(0xF02195F8, FS_HoldingLogoStart, "FS_HoldingLogoStart");

// Game::MessageWindowUI::OneShot(message, ...): "Hold the Wii Remote vertically" (4257) and "horizontally" (4258)
// never open, nor does the notice that games "With friends" save no results (4234). The screens that show them go on
// once the window is closed, which it already is.
extern "C" void FS_MessageOneShot(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8018ADE4u);
    const uint32_t message = ctx->gpr[4];
    if (message == 4257 || message == 4258 || message == 4234) return;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018ADE4, FS_MessageOneShot, "FS_MessageOneShot");

// OutOptionMenuUI and GameOptionMenuUI ::IsModifiRemocon: whether to ask for the new grip after the options close.
extern "C" void FS_GripChanged(CpuContext* ctx) { ctx->gpr[3] = 0; }
REGISTER_NATIVE_WRAPPER_AS(0xF01E1184, FS_GripChanged, "FS_GripChanged");
extern "C" void FS_GripChangedInMatch(CpuContext* ctx) { ctx->gpr[3] = 0; }
REGISTER_NATIVE_WRAPPER_AS(0xF01E0490, FS_GripChangedInMatch, "FS_GripChangedInMatch");

// OutOptionMenuUI (from the main menu) and GameOptionMenuUI (in a match): made, and reading the buttons.
extern "C" void FS_MakeOptions(CpuContext* ctx) {
    const uint32_t menu = Call<0x801E0C84u>(ctx, {ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]});
    HideGrip(ctx, menu, 0xC8);
    ctx->gpr[3] = menu;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E0C84, FS_MakeOptions, "FS_MakeOptions");
extern "C" void FS_MakeOptionsInMatch(CpuContext* ctx) {
    const uint32_t menu = Call<0x801E01E0u>(ctx, {ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]});
    HideGrip(ctx, menu, 0xCC);
    ctx->gpr[3] = menu;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E01E0, FS_MakeOptionsInMatch, "FS_MakeOptionsInMatch");
extern "C" void FS_OptionsButtons(CpuContext* ctx) { StepOverGrip<0x801E1768u, 0x801E11CCu>(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0xF01E1768, FS_OptionsButtons, "FS_OptionsButtons");
extern "C" void FS_OptionsButtonsInMatch(CpuContext* ctx) { StepOverGrip<0x801E0A08u, 0x801DFBFCu>(ctx); }
REGISTER_NATIVE_WRAPPER_AS(0xF01E0A08, FS_OptionsButtonsInMatch, "FS_OptionsButtonsInMatch");

// RemoconSelectScene::Base_Exec: one Wii Remote each, or a shared one. Its list never opens. It counts as closed with
// "shared" chosen (one each with phones as controllers), or with "back" when the player comes back from choosing characters. The next scene, which adds
// remotes, skips itself when one is shared.
extern "C" void FS_ChooseRemotes(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8021BDD4u);
    constexpr uint32_t kState = 0x1D8, kList = 0x1F0, kWaitForList = 0x3C, kChosen = 0x570;
    const uint32_t scene = ctx->gpr[3];
    if (Memory::Read32(scene + kState) == 0) {
        const bool forward = Call<0x80167B78u>(ctx, {scene}) != 0;    // IsForward
        Memory::Write32(Memory::Read32(scene + kList) + kChosen, forward ? (FsPartyJoin::OneEach() ? 0u : 1u) : 0xFFFFFFFFu);
        Memory::Write32(scene + kState, kWaitForList);
        ctx->gpr[3] = scene;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF021BDD4, FS_ChooseRemotes, "FS_ChooseRemotes");

// RemoconAddScene::Base_Exec: waits until everybody has added a Wii Remote. Goes on to the characters, or back.
extern "C" void FS_AddRemotes(CpuContext* ctx) {
    constexpr uint32_t kCharacters = 0x24, kRemotes = 0x22;
    const uint32_t scene = ctx->gpr[3];
    const bool forward = Call<0x80167B78u>(ctx, {scene}) != 0;    // IsForward
    Call<0x80167A78u>(ctx, {scene, forward ? kCharacters : kRemotes, forward ? 1u : 0u});    // ChangeScene
}
REGISTER_NATIVE_WRAPPER_AS(0xF021BAD8, FS_AddRemotes, "FS_AddRemotes");

// Sys::RemoconDisconnect::Update: watches the batteries and connections, and shows the warnings.
extern "C" void FS_WatchRemotes(CpuContext*) {}
REGISTER_NATIVE_WRAPPER_AS(0xF01EF5BC, FS_WatchRemotes, "FS_WatchRemotes");

// WiiRemoconUI: a picture of a remote, such as the ones over the players' Miis.
extern "C" void FS_MakeRemotePicture(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x802134BCu);
    (*next)(ctx);
    const uint32_t root = RootPane(Memory::Read32(ctx->gpr[3] + 0x28));
    Banish(FindPane(root, "n_menu_36_00"));
}
REGISTER_NATIVE_WRAPPER_AS(0xF02134BC, FS_MakeRemotePicture, "FS_MakeRemotePicture");

// GeneralRemoconNoUI: the lights, next to a message or an auction bid.
extern "C" void FS_MakeRemoteLights(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8017040Cu);
    (*next)(ctx);
    Banish(FindPane(RootPane(Memory::Read32(ctx->gpr[3] + 0x28)), "n_so_00"));
}
REGISTER_NATIVE_WRAPPER_AS(0xF017040C, FS_MakeRemoteLights, "FS_MakeRemoteLights");

// MessageWindowUI::ShowRemocon(which): moves the text aside for the lights. Any number over 3 means no lights.
extern "C" void FS_MessageLights(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8018BFD4u);
    ctx->gpr[4] = 4;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018BFD4, FS_MessageLights, "FS_MessageLights");

// CharacterSelectIcon::SetRemocon(which): the lights under the selected character.
extern "C" void FS_CharacterLights(CpuContext* ctx) {
    const uint32_t lights = FindPane(RootPane(Memory::Read32(ctx->gpr[3] + 0x28)), "n_remo");
    if (lights != 0 && Memory::ReadFloat32(lights + kPaneY) > -2000.0f) Banish(lights);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0222374, FS_CharacterLights, "FS_CharacterLights");

// CharacterSelectView::UpdateRemocon: the lights over a player's chosen character. -1 means none.
extern "C" void FS_PlayerLights(CpuContext* ctx) {
    static const auto set = ::GuestFunctions::NextTranslation(0x80222C54u);
    ctx->gpr[4] = 0xFFFFFFFFu;
    (*set)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0223860, FS_PlayerLights, "FS_PlayerLights");

// Message::MessageData::ConvCsv(file, second): reads a language file into one of its two tables.
extern "C" void FS_ReadMessages(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8001A7A0u);
    const uint32_t table = ctx->gpr[3] + (ctx->gpr[5] == 0 ? 0x4u : 0x18u);
    (*next)(ctx);
    ChangeWords(table);
    FsMods::TextLoaded(table);
}
REGISTER_NATIVE_WRAPPER_AS(0xF001A7A0, FS_ReadMessages, "FS_ReadMessages");

} // namespace FsWiiRemote
