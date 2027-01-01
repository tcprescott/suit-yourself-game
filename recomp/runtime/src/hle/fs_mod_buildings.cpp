// Mods that change buildings on vacant plots, and what owning several shops of a district does.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_mod_buildings.h"

#include <algorithm>
#include <cstdint>
#include <string>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_mods_shared.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsModBuildings {
using namespace FsMods;
namespace {
constexpr uint32_t kThreeStarShop = 0x37;
constexpr uint32_t kType = 0x4D, kPrice = 0x40, kRank = 0x4E;    // in a square
constexpr uint32_t kCalcRank = 0x8008EA48;

// The cost of a three-star shop. Four functions have it as a number of their own; tools/patch_dol.py makes them read it
// from here, where the game has nothing. The others look it up in a table of what each building costs.
constexpr uint32_t kCost = 0x8081EDD8u, kCostInTable = 0x80411A2Cu;
constexpr int32_t kUsualValue = 1000, kUsualPrice = 200;

int32_t Setting(const char* name, int32_t number) {
    auto* host = Listeners("building_setting");
    if (!host) return number;
    number = host->number("building_setting", {std::string(name)}, number, 1, 9999);
    WriteLog();
    return number;
}
int32_t Value() { return Setting("three_star_shop_value", kUsualValue); }

void SetCost() {
    const auto value = static_cast<uint32_t>(Value());
    Memory::Write32(kCost, value);
    if (Memory::Read32(kCostInTable) != value) Memory::Write32(kCostInTable, value);
}

// What someone pays at the building on this square, or what the owner gets if it is below 0.
int32_t PlotPrice(uint32_t place, int32_t price) {
    auto* host = Listeners("plot_price");
    const uint32_t type = Memory::Read8(place + kType);
    if (!host || price == 0 || type == kThreeStarShop || Name(static_cast<uint8_t>(type)) == nullptr) return price;
    const int square = SquareAt(place);
    if (square < 0) return price;
    price = host->number("plot_price", {scripting::Square{square}}, price, -999999, 999999);
    WriteLog();
    return price;
}
} // namespace

const char* Name(uint8_t type) {
    switch (type) {
    case 0x31: return "checkpoint";
    case 0x32: return "circus";
    case 0x33: return "balloonport";
    case 0x34: return "tax_office";
    case 0x35: return "home";
    case 0x36: return "estate_agency";
    case 0x37: return "three_star_shop";
    default: return nullptr;
    }
}

void BeforeThreeStarShop() { SetCost(); }    // whoever builds one reads the table next

void AfterThreeStarShop(CpuContext* ctx, uint32_t place) {
    const int32_t value = Value(), price = Setting("three_star_shop_price", kUsualPrice);
    if (value != kUsualValue)
        for (const uint32_t at : {0x24u, 0x2Cu, 0x44u}) Memory::Write32(place + at, static_cast<uint32_t>(value));
    if (price == kUsualPrice) return;
    Memory::Write32(place + 0x28, static_cast<uint32_t>(price));
    Memory::Write32(place + kPrice, static_cast<uint32_t>(price));
    const FsGuest::Stack stack(ctx);
    Memory::Write8(place + kRank, static_cast<uint8_t>(FsGuest::Call(ctx, kCalcRank, {place, static_cast<uint32_t>(price)})));
}

uint32_t DistrictBonus(const char* name, uint32_t shops, uint32_t owned, uint32_t times) {
    auto* host = Listeners("district_bonus");
    if (!host) return times;
    const auto before = static_cast<int32_t>(times) * 100 / 256;
    const int32_t after = host->number("district_bonus", {std::string(name), static_cast<double>(shops), static_cast<double>(owned)}, before, 0, 10000);
    WriteLog();
    return after == before ? times : static_cast<uint32_t>(after * 256 / 100);
}

// Gm::Place::RecalcAll(): the price of a square, among other things. The game keeps it, and shows and takes it later.
extern "C" void FS_PlaceRecalcAll(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008F44Cu);
    const uint32_t place = ctx->gpr[3];
    (*next)(ctx);
    const auto before = static_cast<int32_t>(Memory::Read32(place + kPrice));
    const int32_t after = PlotPrice(place, before);
    if (after == before) return;
    Memory::Write32(place + kPrice, static_cast<uint32_t>(after));
    const FsGuest::Stack stack(ctx);
    Memory::Write8(place + kRank, static_cast<uint8_t>(FsGuest::Call(ctx, kCalcRank, {place, static_cast<uint32_t>(after)})));
}
REGISTER_NATIVE_WRAPPER_AS(0xF008F44C, FS_PlaceRecalcAll, "FS_PlaceRecalcAll");

// Gm::Place::CalcPayment0(int) const: what a player pays here, worked out anew. Computer players plan their way with it.
extern "C" void FS_PlaceCalcPayment(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008FB10u);
    const uint32_t place = ctx->gpr[3];
    (*next)(ctx);
    ctx->gpr[3] = static_cast<uint32_t>(PlotPrice(place, static_cast<int32_t>(ctx->gpr[3])));
}
REGISTER_NATIVE_WRAPPER_AS(0xF008FB10, FS_PlaceCalcPayment, "FS_PlaceCalcPayment");

// The amount in the message about a gift for a home. The game works it out again, as 30 for each level.
extern "C" void FS_HomePriceText(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8010D95Cu);
    const uint32_t text = ctx->gpr[3], about = ctx->gpr[10];
    auto square = static_cast<int32_t>(Memory::Read32(about + 4));
    if (square < 0) {
        auto player = static_cast<int32_t>(Memory::Read32(about));
        if (player < 0) player = static_cast<int32_t>(Memory::Read32(FsGuest::kCurrentPlayer));
        square = static_cast<int32_t>(Memory::Read32(FsGuest::kPlayers + static_cast<uint32_t>(player) * kPlayerSize + 0x40Cu));
    }
    (*next)(ctx);
    if (Listeners("plot_price") == nullptr || square < 0 || square >= static_cast<int32_t>(Memory::Read32(kSquareCount))) return;
    const uint32_t place = SquareAddress(square);
    const auto price = static_cast<int32_t>(Memory::Read32(place + kPrice));
    if (Memory::Read8(place + kType) != 0x35 || price <= 0) return;
    FsGuest::DropString(ctx, text);
    FsGuest::MakeString(ctx, text, std::to_string(price));
}
REGISTER_NATIVE_WRAPPER_AS(0xF010D95C, FS_HomePriceText, "FS_HomePriceText");

// The four functions that read the cost of a three-star shop from kCost.

// Game::GPProcViewMap::procAfterSelectVacant: can they pay for the building they chose?
extern "C" void FS_AfterSelectVacant(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800EA9BCu);
    SetCost();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00EA9BC, FS_AfterSelectVacant, "FS_AfterSelectVacant");

// Game::GPProcMoveStop::ProcVacantCheck: the same after stopping on a vacant plot
extern "C" void FS_VacantCheck(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800FC99Cu);
    SetCost();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00FC99C, FS_VacantCheck, "FS_VacantCheck");

// Game::VacantListUI::UpdateInformation: the cost in the list of buildings
extern "C" void FS_VacantListInformation(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8015CC0Cu);
    SetCost();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF015CC0C, FS_VacantListInformation, "FS_VacantListInformation");

// Game::GPProcRebuild::ProcRebuild: another building in place of an old one
extern "C" void FS_Rebuild(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80160BE0u);
    SetCost();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0160BE0, FS_Rebuild, "FS_Rebuild");
} // namespace FsModBuildings
