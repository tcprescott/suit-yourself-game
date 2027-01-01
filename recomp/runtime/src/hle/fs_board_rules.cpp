// Rules that community boards ask for in their settings and that the original game does not have: districts of one or
// two shops, other shop and stock prices, and a die that multiplies what a shop charges.
//
// Everything here does nothing unless a community board is being played. The rules, and the numbers in the tables,
// are those of CSMM (Custom Street Map Manager, https://github.com/FortuneStreetModding/csmm-qt, GPL-3.0), so that a
// board plays as its author meant it to.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <cstdint>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_board_rules.h"
#include "fs_guest.h"
#include "fs_mod_buildings.h"
#include "fs_mod_cards.h"
#include "fs_mod_memory.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace FsBoardRules {
namespace {
using namespace FsGuest;

// The part of the board's settings that changes the rules, or nullptr on an original board.
const boardfile::Mutators* Mutators() {
    const CustomBoards::Playing* playing = CustomBoards::Current();
    return playing == nullptr ? nullptr : &playing->settings.mutators;
}

int64_t Change(const boardfile::PriceChange& change, int64_t price) {
    return price * change.numerator / std::max(change.denominator, 1) + change.constant;
}

// ---- small districts ----

// What owning 1, 2 or 3 shops of a district does, by how many shops it has. 256 is 1 for the price; the most that can
// be invested is counted in the same way. The original tables start at districts of three shops.
constexpr int16_t kPriceTimes[3][4] = {{0, 0x100, 0, 0}, {0, 0x100, 0x200, 0}, {0, 0x100, 0x180, 0x3C0}};
constexpr int16_t kCapitalTimes[3][4] = {{0, 0x200, 0, 0}, {0, 0x180, 0x300, 0}, {0, 0x180, 0x240, 0x600}};

bool SmallDistrict(CpuContext* ctx, const int16_t (&table)[3][4]) {
    const uint32_t shops = Memory::Read32(ctx->gpr[3] + 0x10), owned = ctx->gpr[4];
    if (CustomBoards::Current() == nullptr || shops < 1 || shops > 3 || owned > shops) return false;
    ctx->gpr[3] = static_cast<uint32_t>(int32_t{table[shops - 1][owned]});
    return true;
}

// ---- prices ----

constexpr uint32_t kAreaShops = 0x10, kAreaValue = 0x64, kAreaStockPrice = 0x68;
constexpr uint32_t kPlaceBasePrice = 0x28, kPlacePrice = 0x40, kPlaceRank = 0x4E;

// Gives a shop that was just set up the board's price instead.
void ChangeShopPrice(CpuContext* ctx, uint32_t place) {
    const boardfile::Mutators* mutators = Mutators();
    if (mutators == nullptr || !mutators->shopPrice || !IsShop(Memory::Read8(place + kPlaceType))) return;
    const auto price = static_cast<uint32_t>(
        Change(*mutators->shopPrice, static_cast<int32_t>(Memory::Read32(place + kPlaceBasePrice))));
    Memory::Write32(place + kPlaceBasePrice, price);
    Memory::Write32(place + kPlacePrice, price);
    const Stack stack(ctx);
    Memory::Write8(place + kPlaceRank, static_cast<uint8_t>(Call(ctx, 0x8008EA48, {place, price})));    // CalcRank
}

// The stock price of a district whose shops are worth `value` together.
uint32_t StockPrice(uint32_t area, int64_t value, const boardfile::PriceChange& change) {
    const auto number = [area](uint32_t at) { return static_cast<int32_t>(Memory::Read32(area + at)); };
    const int64_t shops = int64_t{number(kAreaShops)} * 0x10000;
    const int64_t price = shops == 0 ? 0 : number(0x00) * value / shops;
    return static_cast<uint32_t>(std::clamp<int64_t>(Change(change, price), 1, 9999));
}

// ---- a die for what a shop charges ----

// Stopping on someone's shop first shows a die. What was rolled multiplies the price, and then it is paid.
constexpr uint32_t kRollDie = 0x05, kStop = 0x09, kPay = 0x19;    // Game::EN_PROGRESS_MODE
bool g_stopping = false;    // inside ProcStop
bool g_rolled = false;      // the player's stop has its roll
int32_t g_asked = 0;        // what the shop charges before the roll

int MaxRoll() {
    const boardfile::Mutators* mutators = Mutators();
    return mutators == nullptr ? 0 : mutators->rollShopPriceMaxRoll.value_or(0);
}

uint32_t Progress() { return Memory::Read32(0x80817708); }    // Game::GameProgress::Get
} // namespace

void BeforeStop(uint32_t step) {
    if (MaxRoll() == 0) return;
    g_stopping = true;
    g_asked = 0;
    // The second time, the player has already said that they stop here. 0x11C is the step after "yes".
    if (g_rolled && Memory::Read32(step + 0x28) == 0) Memory::Write32(step + 0x28, 0x11C);
}

void AfterStop() { g_stopping = false; }

void ChangeMode(CpuContext* ctx) {
    const int maxRoll = MaxRoll();
    if (maxRoll == 0) return;
    const uint32_t progress = ctx->gpr[3];
    if (g_stopping && !g_rolled && g_asked > 0 && ctx->gpr[4] == kPay) {
        g_rolled = true;
        Memory::Write32(progress + 0x22814, static_cast<uint32_t>(maxRoll));
        ctx->gpr[4] = kRollDie;
        ctx->gpr[5] = kStop;
        ctx->gpr[6] = ~0u;
        ctx->gpr[7] = 0;
    } else if (g_rolled && Memory::Read32(progress + 0x38) == kPay) {
        // It is paid, and the die can go.
        const uint32_t mode = ctx->gpr[4], then = ctx->gpr[5], cancelled = ctx->gpr[6], last = ctx->gpr[7];
        const Stack stack(ctx);
        Call(ctx, 0x80101570, {Memory::Read32(progress + 0x404), 0});    // Game::Dice::Close
        ctx->gpr[3] = progress, ctx->gpr[4] = mode, ctx->gpr[5] = then, ctx->gpr[6] = cancelled, ctx->gpr[7] = last;
    }
}

// Gm::Area::GetGainCoeff(int) const
extern "C" void FS_AreaGainCoeff(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800923CCu);
    const uint32_t shops = Memory::Read32(ctx->gpr[3] + kAreaShops), owned = ctx->gpr[4];
    if (!SmallDistrict(ctx, kPriceTimes)) (*next)(ctx);
    ctx->gpr[3] = FsModBuildings::DistrictBonus("price", shops, owned, ctx->gpr[3]);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00923CC, FS_AreaGainCoeff, "FS_AreaGainCoeff");

// Gm::Area::GetMaxCapitalCoeff(int) const
extern "C" void FS_AreaMaxCapitalCoeff(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800923F0u);
    const uint32_t shops = Memory::Read32(ctx->gpr[3] + kAreaShops), owned = ctx->gpr[4];
    if (!SmallDistrict(ctx, kCapitalTimes)) (*next)(ctx);
    ctx->gpr[3] = FsModBuildings::DistrictBonus("investment", shops, owned, ctx->gpr[3]);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00923F0, FS_AreaMaxCapitalCoeff, "FS_AreaMaxCapitalCoeff");

// Game::GPProcMonopoly::Ready(int): whether to celebrate that a player has a whole district. A district of one shop
// is no feat.
extern "C" void FS_MonopolyReady(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801C45E0u);
    const uint32_t index = ctx->gpr[4];
    (*next)(ctx);
    if (ctx->gpr[3] == 0 || CustomBoards::Current() == nullptr || index >= kPlaceCount) return;
    const uint32_t area = Memory::Read32(kPlaces + index * kPlaceSize + 0x3C);
    if (area != 0 && Memory::Read32(kEasyRule) == 0 && Memory::Read32(area + kAreaShops) == 1) ctx->gpr[3] = 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01C45E0, FS_MonopolyReady, "FS_MonopolyReady");

// Gm::Place::Init(int, _FRB_PLACE_DATA const*, int)
extern "C" void FS_PlaceInit(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008EBD0u);
    const uint32_t place = ctx->gpr[3], index = ctx->gpr[4];
    (*next)(ctx);
    if (index < kPlaceCount) ChangeShopPrice(ctx, place);
}
REGISTER_NATIVE_WRAPPER_AS(0xF008EBD0, FS_PlaceInit, "FS_PlaceInit");

// Gm::Place::SetType(int): what is built on a vacant plot. A three-star shop has a price of its own.
extern "C" void FS_PlaceSetType(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008F0ECu);
    const uint32_t place = ctx->gpr[3], type = ctx->gpr[4];
    if (type != 0x37) return (*next)(ctx);
    FsModBuildings::BeforeThreeStarShop();
    (*next)(ctx);
    FsModBuildings::AfterThreeStarShop(ctx, place);
    ChangeShopPrice(ctx, place);
}
REGISTER_NATIVE_WRAPPER_AS(0xF008F0EC, FS_PlaceSetType, "FS_PlaceSetType");

// Gm::Place::CalcRank(int) const: how big a shop looks, from its price. Boards can ask for the size that the price
// would have had without their change.
extern "C" void FS_PlaceCalcRank(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008EA48u);
    const boardfile::Mutators* mutators = Mutators();
    if (mutators != nullptr && mutators->shopPrice && mutators->shopPrice->affectShopRank &&
        IsShop(Memory::Read8(ctx->gpr[3] + kPlaceType))) {
        const boardfile::PriceChange& change = *mutators->shopPrice;
        const int64_t price = static_cast<int32_t>(ctx->gpr[4]) - change.constant + (change.numerator == 1 ? 0 : 1);
        ctx->gpr[4] = static_cast<uint32_t>(
            std::clamp<int64_t>(price * change.denominator / std::max(change.numerator, 1), 0, 999999));
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF008EA48, FS_PlaceCalcRank, "FS_PlaceCalcRank");

// Gm::Area::RecalcAll()
extern "C" void FS_AreaRecalcAll(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009213Cu);
    const uint32_t area = ctx->gpr[3];
    (*next)(ctx);
    const boardfile::Mutators* mutators = Mutators();
    if (mutators != nullptr && mutators->stockPrice)
        Memory::Write32(area + kAreaStockPrice,
                        StockPrice(area, static_cast<int32_t>(Memory::Read32(area + kAreaValue)), *mutators->stockPrice));
}
REGISTER_NATIVE_WRAPPER_AS(0xF009213C, FS_AreaRecalcAll, "FS_AreaRecalcAll");

// Gm::Area::CalcStockPriceTry(int) const: the price if this much more were invested.
extern "C" void FS_AreaStockPriceTry(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80092414u);
    const boardfile::Mutators* mutators = Mutators();
    if (mutators == nullptr || !mutators->stockPrice) return (*next)(ctx);
    const uint32_t area = ctx->gpr[3];
    const int64_t value = int64_t{static_cast<int32_t>(Memory::Read32(area + kAreaValue))} + static_cast<int32_t>(ctx->gpr[4]);
    ctx->gpr[3] = StockPrice(area, value, *mutators->stockPrice);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0092414, FS_AreaStockPriceTry, "FS_AreaStockPriceTry");

// Gm::Place::CalcGain(int, int) const: what the owner of a square gets when someone stops on it.
extern "C" void FS_PlaceCalcGain(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008FEDCu);
    const uint32_t place = ctx->gpr[3];
    (*next)(ctx);
    const int maxRoll = MaxRoll();
    if (maxRoll == 0 || !IsShop(Memory::Read8(place + kPlaceType))) return;
    auto price = static_cast<int32_t>(ctx->gpr[3]);
    if (g_rolled) {
        price *= static_cast<int32_t>(Memory::Read32(Progress() + 0x414));
    } else if (g_stopping) {
        g_asked = price;
        price = 0;    // nothing is paid before the roll
    } else {
        price = price * (maxRoll + 1) / 2;    // computer players plan with the average
    }
    ctx->gpr[3] = static_cast<uint32_t>(price);
}
REGISTER_NATIVE_WRAPPER_AS(0xF008FEDC, FS_PlaceCalcGain, "FS_PlaceCalcGain");

// Gm::Board::BeginTurn()
extern "C" void FS_BeginTurn(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007E954u);
    g_rolled = false;
    (*next)(ctx);
    FsModMemory::TurnBegins();
    FsModCards::ShowCash(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007E954, FS_BeginTurn, "FS_BeginTurn");
} // namespace FsBoardRules
