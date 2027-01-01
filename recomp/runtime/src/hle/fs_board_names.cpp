// Names that a community board gives its shops and districts.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_board_names.h"
#include "fs_guest.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace FsBoardNames {
namespace {
using namespace FsGuest;

// The board's names in the game's language, or in English, or nullptr.
template <typename Names>
const Names* InLanguage(const std::map<std::string, Names>& byLanguage) {
    for (const char* language : {Language(), "en"})
        if (const auto names = byLanguage.find(language); names != byLanguage.end() && !names->second.empty())
            return &names->second;
    return nullptr;
}

const std::string* ShopName(uint32_t model) {
    const CustomBoards::Playing* playing = CustomBoards::Current();
    const auto* names = playing == nullptr ? nullptr : InLanguage(playing->settings.shopNames);
    if (names == nullptr) return nullptr;
    const auto name = names->find(static_cast<int>(model));
    return name == names->end() ? nullptr : &name->second;
}

const std::vector<std::string>* DistrictNames() {
    const CustomBoards::Playing* playing = CustomBoards::Current();
    return playing == nullptr ? nullptr : InLanguage(playing->settings.districtNames);
}

void GiveShopName(CpuContext* ctx, ::GuestFunctions::Entry next) {
    if (const std::string* name = ShopName(ctx->gpr[4])) MakeString(ctx, ctx->gpr[3], *name);
    else (*next)(ctx);
}

// A board's name for a district is the whole name, such as "Old Town", so the game's messages lose their own word
// before it: "District <area>" becomes "<area>".
std::string WithoutDistrictWord(std::string text) {
    static const std::map<std::string, std::vector<std::string_view>> words = {
        {"jp", {"エリア"}},
        {"en", {"District ", "district "}},
        {"de", {"Bezirk ", "bezirk "}},
        {"fr", {"Quartier ", "quartier "}},
        {"es", {"Distrito ", "distrito "}},
        {"it", {"Quartiere<outline_off><n><outline_0>", "Quartiere ", "quartiere "}},
    };
    for (size_t at = text.find("<area>"); at != std::string::npos; at = text.find("<area>", at + 1))
        for (const std::string_view word : words.at(Language()))
            if (at >= word.size() && std::string_view(text).substr(at - word.size(), word.size()) == word) {
                at -= word.size();
                text.erase(at, word.size());
                break;
            }
    return text;
}
} // namespace

bool GiveDistrictName(CpuContext* ctx) {
    const auto* names = DistrictNames();
    if (names == nullptr || ctx->gpr[4] >= names->size()) return false;
    MakeString(ctx, ctx->gpr[3], (*names)[ctx->gpr[4]]);
    return true;
}

void ChangeMessage(CpuContext* ctx, uint32_t message) {
    constexpr uint32_t kDistrict = 2781;    // the word alone, above the name of a shop's district
    if (message != kDistrict || ctx->gpr[3] == 0 || DistrictNames() == nullptr) return;
    for (uint32_t& at = ctx->gpr[3]; Memory::Read8(at) != 0;) ++at;    // the empty text at the end of the word
}

// Game::uitext::getShopName(int) and get_shop_name(int): a shop's name, and what it is in a sentence.
extern "C" void FS_ShopName(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F88D0u);
    GiveShopName(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F88D0, FS_ShopName, "FS_ShopName");
extern "C" void FS_ShopNameInText(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F8558u);
    GiveShopName(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F8558, FS_ShopNameInText, "FS_ShopNameInText");

// Game::uitext::insert_tag_string(SStringAns*, char const*, StrArg const*, int, SStringEnv const&): fills in a
// message, which is the third number here because the first is where the answer goes.
extern "C" void FS_InsertTags(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80111298u);
    if (DistrictNames() == nullptr || ctx->gpr[5] == 0) return (*next)(ctx);
    std::string text;
    for (uint32_t at = ctx->gpr[5]; const uint8_t c = Memory::Read8(at); ++at) text += static_cast<char>(c);
    const std::string shorter = WithoutDistrictWord(text);
    if (shorter.size() == text.size()) return (*next)(ctx);
    const Stack stack(ctx, static_cast<uint32_t>(shorter.size()) + 1);
    WriteText(stack.at(0), shorter);
    ctx->gpr[5] = stack.at(0);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0111298, FS_InsertTags, "FS_InsertTags");

} // namespace FsBoardNames
