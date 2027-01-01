// The screen where everyone joins a match with friends; see fs_party_join.h.
//
// The game would ask for its rules, then how many people play and with how many Wii Remotes. Our screen comes first and
// answers the last two, so the game goes from its rules to the characters.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_party_join.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "abi_bridge.h"
#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_party.h"
#include "fs_privacy.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsPartyJoin {
bool WithFriends() { return Memory::Read32(0x8081CA80u - 0x4BD0u) == 1; }    // of Game::GameSequenceDataAdapter

namespace {
using FsGuest::Call;
using FsGuest::Stack;
using ::GuestFunctions::NextTranslation;

constexpr int kPlaces = 4;
constexpr uint32_t kUp = 0x0008, kDown = 0x0004;    // as the game counts the buttons
constexpr uint32_t kMenus = 0x80817DC4, kSceneNumber = 0x2A8, kStep = 0x1D8, kList = 0x1F0, kChosen = 0x570;
constexpr uint32_t kTitleScene = 1, kRuleScene = 4, kStartScene = 10, kOwnScene = 0x12, kCharacters = 36, kMoreCharacters = 38;
constexpr uint32_t kVolatile = 0x8081727C, kSettings = 0x214;    // the settings of the match, see fs_party_setup.cpp
constexpr uint32_t kFriendsPrompt = FsInput::kOne | FsInput::kB;    // the button "With friends" takes both

struct Holder {
    By by = By::Nobody;    // never By::Phone: FsParty knows those
    uint32_t pad = 0;
    bool yields = false;   // given without asking; a phone may take it
};
std::array<Holder, kPlaces> g_places;
int g_open = 0;             // frames in which the screen still counts as open: it doesn't run in every one
bool g_settled = false;     // the places are chosen, and the menus go on to the match
bool g_oneEach = false;
std::vector<int> g_people;  // the places taken when that happened, in order
bool g_continue = false;
uint32_t g_before = 0, g_otherBefore = 0;    // the buttons held in the last frame
std::vector<std::pair<uint32_t, uint32_t>> g_padsBefore;
std::vector<uint32_t> g_joining;             // controllers that hold the button with which they joined
uint32_t g_all = 0, g_rest = 0;              // of this frame: everything, and what belongs to no controller with a place

// Of Game::GameSequenceDataAdapter: what the button beside "Back" offers.
constexpr uint32_t kTitleReturn = 0x8081CA80u - 0x6784;
enum : uint32_t { kOffersAlone, kOffersFriends };
bool Active() { return g_open > 0 || g_settled; }
bool PhoneAt(int place) { return FsParty::Holds(place); }
bool Taken(int place) { return PhoneAt(place) || g_places[static_cast<size_t>(place)].by != By::Nobody; }
Holder* HolderOf(uint32_t pad) {
    const auto found = std::ranges::find_if(g_places, [pad](const Holder& place) { return place.by == By::Pad && place.pad == pad; });
    return found == g_places.end() ? nullptr : &*found;
}

void Forget() {
    g_settled = g_oneEach = false;
    g_people.clear();
}

void Take(int place, By by, uint32_t pad = 0) {
    if (place < 0) for (place = 0; place < kPlaces && Taken(place); ++place) {}
    if (place >= kPlaces || Taken(place)) return;
    g_places[static_cast<size_t>(place)] = {by, pad};
    FsGameMenu::Refresh();
    FsParty::SeatsChanged();
}

// Somebody has to play: the device that was used last, but a phone may have the place instead.
void TakeFirst() {
    for (int i = 0; i < kPlaces; ++i) if (Taken(i)) return;
    const bool pad = FsInput::LastDevice() == FsInput::Device::Pad && FsInput::LastPad() != 0;
    Take(0, pad ? By::Pad : By::Keyboard, pad ? FsInput::LastPad() : 0);
    g_places[0].yields = true;
}

// A phone took a place that was only lent, or a controller came back with another number.
void Tidy() {
    for (int i = 0; i < kPlaces; ++i) if (PhoneAt(i) && g_places[static_cast<size_t>(i)].by != By::Nobody) Free(i);
    const std::vector<uint32_t> pads = FsInput::Pads();
    for (Holder& place : g_places) {
        if (place.by != By::Pad || std::ranges::find(pads, place.pad) != pads.end()) continue;
        const auto other = std::ranges::find_if(pads, [](uint32_t pad) { return HolderOf(pad) == nullptr; });
        if (other != pads.end()) place.pad = *other;
    }
}

// Everyone is in. Without phones the room closes, and people at one device share its controller, as the game then asks
// them one after another also where it would ask everybody at once.
void Settle() {
    TakeFirst();
    g_people.clear();
    bool phones = false, mixed = false;
    const Holder* first = nullptr;
    for (int i = 0; i < kPlaces; ++i) {
        if (!Taken(i)) continue;
        g_people.push_back(i);
        Holder& place = g_places[static_cast<size_t>(i)];
        place.yields = false;
        phones |= PhoneAt(i);
        if (first == nullptr) first = &place;
        else mixed |= place.by != first->by || place.pad != first->pad;
    }
    g_oneEach = phones || mixed;
    g_settled = true;
    if (!phones) FsParty::CloseRoom();
    RT_LOG(RT_TAG_RUNTIME) << "With friends: " << g_people.size() << (g_people.size() == 1 ? " place" : " places") << (phones ? ", with phones" : g_oneEach ? ", one device each" : ", one device") << std::endl;
}

bool Everyone() { return std::ranges::all_of(std::array{0, 1, 2, 3}, Taken); }
std::string Help() {
    using FsGameMenu::Words;
    return Everyone() ? Words("Everyone is here.", "Tout le monde est là.", "Ya están todos.")
                            : Words("Everyone takes a place. The computer plays empty places.", "Chacun prend une place. L'ordinateur joue les places libres.",
                                    "Cada uno ocupa un puesto. El ordenador juega los puestos libres.");
}

// What to press for a place without a phone, for the device that was used last.
std::string HowToJoin(bool phones) {
    using FsGameMenu::Words;
    const FsInput::Hint hint = FsInput::HintFor(FsInput::kA);
    const std::string key = !hint.pad.empty() ? hint.pad : hint.key == "Return" ? "Enter" : hint.key;    // as most keyboards call it
    if (key.empty()) return phones ? Words("Scan or click", "Scannez ou cliquez", "Escanea o haz clic") : Words("Click to join", "Cliquez ici", "Haz clic aquí");
    return (phones ? Words("Scan or press ", "Scannez ou ", "Escanea o pulsa ") : Words("Press ", "Appuyez sur ", "Pulsa ")) + key;
}

// Somebody chose a place, on the panel.
void Choose(int place) {
    using FsGameMenu::Words;
    if (PhoneAt(place)) {
        const std::string name = FsParty::Look().places[static_cast<size_t>(place)].name;
        FsGameMenu::Ask(Words("Remove this phone?", "Retirer ce téléphone ?", "¿Quitar este móvil?") + "\n" + name, [place, name](bool yes) {
            if (yes && FsParty::Look().places[static_cast<size_t>(place)].name == name) FsParty::RemovePhone(place);
        });
    } else if (FsInput::LastDevice() == FsInput::Device::Pad) {
        // It has a place already. Back gives that up.
    } else if (!Taken(place)) {
        Take(place, By::Keyboard);
    } else if (std::ranges::count_if(std::array{0, 1, 2, 3}, Taken) > 1) {
        Free(place);
    }
}

std::vector<FsGameMenu::Button> Rows() {
    using namespace FsGameMenu;
    std::vector<Button> rows;
    const std::array<Place, 4> places = Places();
    const FsParty::Room room = FsParty::Look();
    const bool phones = !room.code.empty() && !room.shut;
    for (int i = 0; i < kPlaces; ++i) {
        const Place& place = places[static_cast<size_t>(i)];
        const std::string value = place.by == By::Nobody ? HowToJoin(phones)
                                : place.by == By::Phone  ? place.name + (place.away ? Words(" (away)", " (absent)", " (ausente)") : place.phones > 1 ? Words(", a team", ", en équipe", ", en equipo") : "")
                                : place.by == By::Pad    ? Words("Controller", "Manette", "Mando")
                                                         : Words("Keyboard", "Clavier", "Teclado");
        Button row = Info(Words("Player ", "Joueur ", "Jugador ") + std::to_string(i + 1),
                          place.by == By::Phone ? Words("Choose this to remove the phone.", "Choisissez ceci pour retirer le téléphone.", "Elige esto para quitar el móvil.") : Help(), value, [i] { Choose(i); });
        // Enter again and again lets one more person play each time, also on a place that is taken. A click frees it.
        if (place.by == By::Keyboard || place.by == By::Pad) row.chosen = [i] { Everyone() || FsInput::LastDevice() == FsInput::Device::Pad ? Choose(i) : Take(-1, By::Keyboard); };
        row.row.lit = place.by != By::Nobody;
        rows.push_back(std::move(row));
    }
    if (HasFeet())
        rows.push_back({Words("Let phones in", "Accepter des téléphones", "Dejar entrar móviles"), Words("Phones can join again, also a removed one.", "Les téléphones peuvent revenir, même un téléphone retiré.", "Los móviles pueden volver a entrar, también uno que quitaste."),
                        [] { FsParty::LetNewPhones(true); }});
    return rows;
}

void GoOn() {
    Settle();
    Memory::Write32(kTitleReturn, kOffersAlone);
    FsGameMenu::Leave(kRuleScene, false);    // forward would be the camera's flight from the title again
}

const FsGameMenu::Screen& Screen() {
    using namespace FsGameMenu;
    static const FsGameMenu::Screen screen{
        .title = [] { return Words("With friends", "Avec des amis", "Con amigos"); },
        // The places are rows, and the code is drawn beside them. The button prompt at the bottom goes on.
        .buttons = Rows,
        .each = [] {
            g_open = 4;
            if (FsPrivacy::Accepted()) FsParty::OpenRoom();
            static std::string shown;
            std::string now;
            for (const Button& row : Rows()) now += row.label + row.help + (row.row.texts.empty() ? "" : row.row.texts[0]) + '\n';
            if (now != shown) {
                shown = std::move(now);
                Refresh();
            }
            if (std::exchange(g_continue, false)) GoOn();
        },
        .back = [] {
            g_open = 0;
            Forget();
            bool phones = false;
            for (int i = 0; i < kPlaces; ++i) phones |= PhoneAt(i);
            if (!phones) FsParty::CloseRoom();
            // As the game's rules do it, so that the camera flies back to the title.
            Memory::Write32(kTitleReturn, kOffersFriends);
            Leave(kTitleScene, false);
        },
        .panel = true,
        .slots = kPlaces,
        .aside = kAside};
    return screen;
}

void Prepare() {
    g_continue = false;
    TakeFirst();
    g_open = 60;    // until its first frame
}
} // namespace

const FsGameMenu::Screen* Instead(uint32_t scene) {
    const uint32_t menus = Memory::Read32(kMenus), from = menus == 0 ? 0 : Memory::Read32(menus + kSceneNumber);
    const bool there = from == kTitleScene && scene == kRuleScene, back = from == kRuleScene && scene == kTitleScene;
    if (scene == kStartScene && WithFriends() && g_settled && g_oneEach) {
        // The game gave people the first controllers. Some of those may be free here, for the computer's players.
        uint32_t player = Memory::Read32(kVolatile) + kSettings + 4;
        for (const int place : g_people) {
            Memory::Write32(player + 0x60, static_cast<uint32_t>(place));
            player += 0x84;
        }
    }
    if (from == kOwnScene && scene == kTitleScene && WithFriends()) Memory::Write32(menus + kSceneNumber, kRuleScene);
    if ((!there && !back) || !WithFriends()) {
        if (from == kTitleScene) Forget();    // somebody plays alone
        return nullptr;
    }
    Forget();
    // The joining screen opens a room for phones by itself, so the online agreement comes first. After a no,
    // this goes on without phones.
    if (!FsPrivacy::Answered())
        return &FsPrivacy::Question([](bool) {
            Prepare();
            FsGameMenu::Open(Screen());
        }, false);
    Prepare();
    return &Screen();
}

bool IsOpen() { return g_open > 0; }
bool HasFeet() { return FsParty::On() && FsParty::Look().shut; }

uint32_t EveryFrame(uint32_t all, uint32_t other) {
    g_all = all;
    g_rest = other | FsInput::OwnButtons();
    const std::vector<uint32_t> pads = FsInput::Pads();
    if (Active()) Tidy();
    for (const uint32_t pad : pads) if (!Active() || HolderOf(pad) == nullptr) g_rest |= FsInput::PadButtons(pad);
    if (g_open == 0) return all;
    --g_open;

    uint32_t left = 0;
    const auto press = [&](uint32_t now, uint32_t before, By by, uint32_t pad) {
        const uint32_t fresh = now & ~before;
        if ((now & kFriendsPrompt) == kFriendsPrompt) {
            g_continue |= (before & kFriendsPrompt) != kFriendsPrompt;
            return;
        }
        Holder* mine = by == By::Pad ? HolderOf(pad) : nullptr;
        // A controller joins with its first press. After that it uses the panel, as the keyboard does.
        if (by == By::Pad && mine == nullptr) {
            if ((fresh & FsInput::kA) != 0) {
                Take(-1, by, pad);
                if (HolderOf(pad) != nullptr) g_joining.push_back(pad);
            }
        } else {
            left |= now & (kUp | kDown | (std::ranges::find(g_joining, pad) == g_joining.end() ? FsInput::kA : 0u));
        }
        if ((now & FsInput::kA) == 0) std::erase(g_joining, pad);
        // With several controllers, Back takes one of them out again.
        if ((fresh & FsInput::kB) != 0 && mine != nullptr && std::ranges::count_if(g_places, [](const Holder& place) { return place.by != By::Nobody; }) > 1) {
            *mine = {};
            FsGameMenu::Refresh();
            FsParty::SeatsChanged();
        } else {
            left |= now & FsInput::kB;
        }
    };
    press(FsInput::OwnButtons() | other, g_before, By::Keyboard, 0);
    g_before = FsInput::OwnButtons() | other;
    std::vector<std::pair<uint32_t, uint32_t>> held;
    for (const uint32_t pad : pads) {
        const auto before = std::ranges::find(g_padsBefore, pad, &std::pair<uint32_t, uint32_t>::first);
        held.emplace_back(pad, FsInput::PadButtons(pad));
        press(held.back().second, before == g_padsBefore.end() ? 0 : before->second, By::Pad, pad);
    }
    g_padsBefore = std::move(held);
    return left;
}

bool OneEach() { return g_settled ? g_oneEach : FsParty::On(); }

uint32_t Buttons(int controller) {
    const uint32_t menus = Memory::Read32(kMenus), scene = menus == 0 ? 0 : Memory::Read32(menus + kSceneNumber);
    if (g_open > 0) {    // a phone goes on or back with its own buttons; the rest was read already
        static uint32_t before = 0;
        const uint32_t now = FsParty::Buttons(controller);
        if (controller != 0) return 0;
        const bool on = (now & kFriendsPrompt) == kFriendsPrompt;
        g_continue |= on && (before & kFriendsPrompt) != kFriendsPrompt;
        before = now;
        return on ? 0 : now & FsInput::kB;
    }
    const int orphan = FsParty::Orphan();
    if (!g_settled) {
        if (controller == 0) return g_all | FsParty::Buttons(0);
        return FsParty::Holds(controller) ? FsParty::Buttons(controller) | (controller == orphan ? g_all : 0) : g_all;
    }
    // The game asks its first, second, … person to choose a character, whichever places they have.
    const bool choosing = scene == kCharacters || scene == kMoreCharacters;
    int place = controller;
    if (choosing && g_oneEach) {
        if (static_cast<size_t>(controller) >= g_people.size()) return 0;
        place = g_people[static_cast<size_t>(controller)];
    }
    const uint32_t phone = FsParty::Buttons(place);
    if (!g_oneEach || (menus != 0 && !choosing)) return controller == 0 ? g_all | phone : 0;    // anyone goes through the menus
    if (PhoneAt(place)) {
        const bool alone = std::ranges::all_of(g_places, [](const Holder& other) { return other.by == By::Nobody; });
        return phone | (place == orphan || (place == 0 && alone) ? g_rest : 0);
    }
    const Holder& holder = g_places[static_cast<size_t>(place)];
    const std::vector<uint32_t> pads = FsInput::Pads();
    const bool here = holder.by == By::Pad && std::ranges::find(pads, holder.pad) != pads.end();
    return here ? FsInput::PadButtons(holder.pad) : g_rest;    // the keyboard plays for a controller that is gone
}

bool Holds(int place) {
    const Holder& holder = g_places[static_cast<size_t>(place)];
    return Active() && holder.by != By::Nobody && !holder.yields;
}

std::array<bool, 4> Here() {
    std::array<bool, 4> here{};
    for (size_t i = 0; i < here.size(); ++i) here[i] = Active() && g_places[i].by != By::Nobody;
    return here;
}

void Free(int place) {
    g_places[static_cast<size_t>(place)] = {};
    FsGameMenu::Refresh();
    FsParty::SeatsChanged();
}

bool OnTheWay() { return Active(); }

void SettleForPhones() {
    if (!Active()) return;
    Settle();
    g_oneEach = true;
    g_open = 0;
}

std::array<Place, 4> Places() {
    std::array<Place, 4> places;
    const FsParty::Room room = FsParty::Look();
    for (size_t i = 0; i < places.size(); ++i) {
        const bool phone = room.places[i].taken;
        places[i] = {phone ? By::Phone : g_places[i].by, phone && room.places[i].away, room.places[i].name, room.places[i].phones};
    }
    return places;
}

// ---- where the game comes by ----

// Game::GameTitleScene::Base_Exec. "With friends" in the menus leads to the title, which would ask again whether to play
// alone or with friends. It counts as answered, and the title goes on once it is in view.
extern "C" void FS_TitleExec(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80161608u);
    constexpr uint32_t kSceneBefore = 0x2AC, kForward = 0x2B4, kOpening = 2, kStarts = 0, kFades = 0xF5, kCurtain = 0xF6, kWaitForChoice = 0x134;
    const uint32_t scene = ctx->gpr[3], step = Memory::Read32(scene + kStep), menus = Memory::Read32(kMenus);
    const uint32_t before = Memory::Read32(menus + kSceneBefore);
    if ((step == kStarts || step == kFades || step == kCurtain) && Memory::Read32(kTitleReturn) == kOffersFriends && Memory::Read8(menus + kForward) != 0 &&
        before != kOpening && static_cast<int32_t>(before) > static_cast<int32_t>(kTitleScene)) {
        const Stack stack(ctx);
        if (Call(ctx, 0x80167A68u, {scene}) != 0 && Call(ctx, 0x801E8B8Cu, {menus}) != 0) {    // IsEndFade, IsCurtainOpenEnd
            Call(ctx, 0x8004653Cu, {Call(ctx, 0x80046478u, {}), 0});                           // Fade::Manager: Get, SetEnable
            Memory::Write32(Memory::Read32(scene + kList) + 0x64, 1);                          // TitleScreenUI's result; it never opens
            Memory::Write32(scene + kStep, kWaitForChoice);
        }
    }
    ctx->gpr[3] = scene;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0161608, FS_TitleExec, "FS_TitleExec");

// Game::HumanNumSelectScene::Base_Exec: two, three or four people. Its list never opens; it counts as closed, with the
// number of places or, on the way back, with nothing chosen.
extern "C" void FS_ChooseHowMany(CpuContext* ctx) {
    static const auto next = NextTranslation(0x8021B6BCu);
    constexpr uint32_t kWaitForList = 0x3E;
    const uint32_t scene = ctx->gpr[3];
    if (!g_settled || Memory::Read32(scene + kStep) != 0) { (*next)(ctx); return; }
    bool forward = false;
    {
        const Stack stack(ctx);
        forward = Call(ctx, 0x80167B78u, {scene}) != 0;    // IsForward
    }
    const auto people = static_cast<uint32_t>(g_people.size());
    Memory::Write32(Memory::Read32(scene + kList) + kChosen, forward ? std::max(people, 2u) - 2 : 0xFFFFFFFFu);
    Memory::Write32(scene + kStep, kWaitForList);
    ctx->gpr[3] = scene;
    (*next)(ctx);
    if (!forward || people != 1) return;
    // The game's list begins at two. For one person the second becomes a player of the computer, like the others.
    const Stack stack(ctx);
    const uint32_t second = Call(ctx, 0x800113F0u, {}) + 4 + 0x84;    // Flag::Volatile::GetGameSelectInfo
    Memory::Write32(second + 0x54, 1);
    Memory::Write32(second + 0x58, 1);
    Memory::Write32(second + 0x68, 0);
    Call(ctx, 0x8020CD0Cu, {1});    // SetNumHumanPlayer
}
REGISTER_NATIVE_WRAPPER_AS(0xF021B6BC, FS_ChooseHowMany, "FS_ChooseHowMany");

// Game::BackTitleButton::ExecChild: writes "With friends", "Play alone" or "Back to title screen" on the button. On our
// screen it goes on.
extern "C" void FS_FriendsPrompt(CpuContext* ctx) {
    static const auto next = NextTranslation(0x8016FA94u);
    const uint32_t button = ctx->gpr[3];
    (*next)(ctx);
    if (g_open == 0) return;
    const Stack stack(ctx, 0x20);
    FsGuest::MakeString(ctx, stack.at(0), FsGameMenu::Words("Continue", "Continuer", "Continuar"));
    Call(ctx, 0x800DC574u, {Memory::Read32(button + 0x28), Memory::Read32(0x8081CA80u - 0x70F8u), stack.at(0)});    // SetLayoutAdjustText
    FsGuest::DropString(ctx, stack.at(0));
}
REGISTER_NATIVE_WRAPPER_AS(0xF016FA94, FS_FriendsPrompt, "FS_FriendsPrompt");

} // namespace FsPartyJoin
