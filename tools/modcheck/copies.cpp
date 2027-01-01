// An online match in two copies, as far as mods see it: a mod fails or is slow on one computer only, and the repair
// brings both together again. Without the game: the scripts run as in it, and what mods keep travels in the game's own
// format (fs_mod_saved.h). The match around them is a small stand-in.
//   copies SCRIPT-FOLDER...    the folders with mods that have to agree in every turn
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "fs_mod_events.h"
#include "fs_mod_saved.h"
#include "scripting/host.h"

using FsModMemory::Kept;
using scripting::Player;
using scripting::Square;
using Bytes = std::vector<std::uint8_t>;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}

struct Mod { std::string name, source; };

// One player's computer.
class Copy : public scripting::GameView {
public:
    explicit Copy(const std::vector<Mod>& mods) {
        std::vector<std::string> events;
        for (const auto& event : FsMods::kModEvents) events.emplace_back(event.name);
        scripting::Limits limits;
        limits.wallMilliseconds = 200;    // much more than a turn takes, also on a busy computer
        host_ = std::make_unique<scripting::Host>(*this, events, limits);
        host_->letRemember({FsMods::kModMemoryEvents.begin(), FsMods::kModMemoryEvents.end()});
        for (const auto& mod : mods) check(host_->load(mod.name, mod.source), mod.name + " loads");
        kept_.seed = 12345;
    }

    // The match as it is before a turn: what a repair sends, and what the copies compare.
    Bytes save() const {
        Bytes bytes(FsModMemory::At(FsModMemory::kWords - 1) + 4);
        const auto write = [&](std::uint32_t at, std::uint32_t word) {
            for (int i = 0; i < 4; ++i) bytes[at + static_cast<std::uint32_t>(i)] = static_cast<std::uint8_t>(word >> (24 - 8 * i));
        };
        write(0, static_cast<std::uint32_t>(turn_));
        for (std::uint32_t i = 0; i < 4; ++i) write(4 + 4 * i, static_cast<std::uint32_t>(cash_[i]));
        kept_.WriteTo(write);
        write(FsModMemory::At(FsModMemory::kSwitchedOff), host_->switchedOff());
        return bytes;
    }
    void load(const Bytes& bytes) {
        const auto read = [&](std::uint32_t at) {
            return std::uint32_t{bytes[at]} << 24 | std::uint32_t{bytes[at + 1]} << 16 | std::uint32_t{bytes[at + 2]} << 8 | bytes[at + 3];
        };
        turn_ = static_cast<int>(read(0));
        for (std::uint32_t i = 0; i < 4; ++i) cash_[i] = static_cast<std::int32_t>(read(4 + 4 * i));
        const auto kept = Kept::ReadFrom(read);
        check(kept.has_value(), "a saved match has what mods keep");
        if (kept) kept_ = *kept;
        host_->switchOff(read(FsModMemory::At(FsModMemory::kSwitchedOff)));
    }

    // A turn of the match. `asked` more times, this copy asks about prices and the like, which a player's screens do.
    void play(int asked = 0) {
        const int player = turn_ % 4, square = turn_ * 7 % kSquares;
        if (const int turn = turn_ + 1; turn != kept_.told) {
            kept_.told = turn;
            host_->tell("turn_begins", {Player{player}}, turn);
        }
        for (int i = 0; i < asked; ++i) {
            host_->number("shop_price", {Square{(square + i) % kSquares}}, 200, 1, 99999);
            host_->number("salary", {Player{(player + i) % 4}}, 500, -999999, 999999);
        }
        cash_[static_cast<std::size_t>(player)] += host_->number("salary", {Player{player}}, 500, -999999, 999999);
        int card = host_->numberAt("land", player, square, 0, 0, scripting::kVentureCards);
        if (card == 0) card = turn_ * 5 % scripting::kVentureCards + 1;
        if (!host_->playCard(card, player)) {
            const int each = host_->number("venture_cash", {Player{player}, double(card)}, 100, -999999, 999999);
            cash_[static_cast<std::size_t>(player)] += each;
        }
        ++turn_;
    }

    int milliseconds = 0;      // what each look at a player takes on this computer
    std::int32_t& cash(std::size_t player) { return cash_[player]; }
    const std::vector<std::string>& log() const { return host_->log(); }
    std::uint32_t off() const { return host_->switchedOff(); }
    Kept& kept() { return kept_; }

private:
    static constexpr int kSquares = 16;

    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (milliseconds != 0) std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
        const auto at = static_cast<std::size_t>(player);
        if (name == "index") *out = player + 1.0;
        else if (name == "cash" || name == "net_worth" || name == "ready_cash") *out = double(cash_[at]);
        else if (name == "playing") *out = true;
        else if (name == "rank") *out = 1.0 + double(std::count_if(cash_.begin(), cash_.end(), [&](std::int32_t each) { return each > cash_[at]; }));
        else if (name == "square") *out = Square{player};
        else if (name == "level" || name == "suits") *out = 1.0 + player;
        else *out = std::monostate();
        return true;
    }
    bool squareField(int square, const std::string& name, scripting::Field* out) override {
        *out = std::monostate();
        if (name == "index") *out = double(square);
        else if (name == "type") *out = std::string(square % 2 ? "shop" : "venture");
        else if (name == "district") *out = square / 4 + 1.0;
        else if (name == "owner") *out = square % 4 + 1.0;
        else if (name == "price" || name == "value") *out = 200.0;
        return true;
    }
    bool playing() override { return true; }
    bool matchField(const std::string& name, scripting::Field* out) override {
        if (name == "players") *out = std::vector<Player>{{0}, {1}, {2}, {3}};
        else if (name == "squares") {
            std::vector<Square> all;
            for (int i = 0; i < kSquares; ++i) all.push_back({i});
            *out = all;
        } else if (name == "stock_prices") *out = std::vector<double>{10, 20, 30, 40};
        else if (name == "current_player") *out = Player{turn_ % 4};
        else if (name == "turn") *out = turn_ + 1.0;
        else if (name == "target") *out = 10000.0;
        else if (name == "rules") *out = std::string("standard");
        else return false;
        return true;
    }
    std::optional<std::uint64_t> chance(const scripting::Arguments&) override { return std::uint64_t{kept_.seed} << 32 | static_cast<std::uint32_t>(turn_ + 1); }
    std::optional<std::int32_t> recall(std::uint32_t key) override { return kept_.Recall(key); }
    bool remember(std::uint32_t key, std::optional<std::int32_t> value) override { return kept_.Remember(key, value); }
    bool addCash(int player, std::int32_t amount) override { return cash_[static_cast<std::size_t>(player)] += amount, true; }

    std::unique_ptr<scripting::Host> host_;
    std::vector<std::int32_t> cash_ = {1500, 1500, 1500, 1500};
    int turn_ = 0;
    Kept kept_;
};

// Plays both, and before each turn repairs the guest with the host's match if they differ. Returns in which turns.
template <class Before>
static std::vector<int> together(Copy& host, Copy& guest, int turns, Before before) {
    std::vector<int> repaired;
    for (int turn = 0; turn < turns; ++turn) {
        const Bytes now = host.save();
        if (guest.save() != now) {
            repaired.push_back(turn);
            guest.load(now);
            check(guest.save() == now, "the repair in turn " + std::to_string(turn) + " brings everything over");
        }
        before(turn);
        host.play();
        guest.play(3);
    }
    return repaired;
}
static std::string list(const std::vector<int>& turns) {
    std::string all;
    for (int turn : turns) all += " " + std::to_string(turn);
    return all.empty() ? " none" : all;
}
static void repairs(const std::string& what, const std::vector<int>& got, const std::vector<int>& wanted) {
    check(got == wanted, what + ": repaired in" + list(got) + ", not in" + list(wanted));
}

int main(int count, char** arguments) {
    const auto nothing = [](int) {};

    // Mods that do nothing wrong never need a repair, however often a copy asks, alone and all at once.
    std::vector<Mod> all;
    for (int i = 1; i < count; ++i) {
        for (const auto& entry : std::filesystem::directory_iterator(arguments[i])) {
            if (entry.path().extension() != ".luau") continue;
            std::ifstream file(entry.path(), std::ios::binary);
            all.push_back({entry.path().filename().string(), {std::istreambuf_iterator<char>(file), {}}});
        }
    }
    std::sort(all.begin(), all.end(), [](const Mod& a, const Mod& b) { return a.name < b.name; });
    for (const auto& mod : all) {
        Copy host({mod}), guest({mod});
        repairs(mod.name, together(host, guest, 24, nothing), {});
        check(host.off() == 0 && guest.off() == 0, mod.name + " stays on" + (guest.log().empty() ? "" : ": " + guest.log()[0]));
    }
    if (!all.empty()) {
        Copy host(all), guest(all);
        repairs("all of them", together(host, guest, 60, nothing), {});
        check(host.save() == guest.save(), "all of them agree at the end");
    }

    // Counts turns, pays and draws by chance: what goes wrong if a copy misses a turn of it, or has one twice.
    const Mod counts{"a.luau", "game.on('turn_begins', function(player, turn) game.memory.n = (game.memory.n or 0) + 1\n"
                               "player.memory.last = turn game.give(player, game.random(100)) end)"};
    // The first mod's memory must not hide what this one does, so it comes second.
    const Mod picky{"b.luau", "game.on('salary', function(player, amount) assert(player.cash < 50000) return amount + 10 end)"};
    const Mod slow{"b.luau", "game.on('land', function(player) for _, each in game.players do game.give(each, 1) end\n"
                             "game.memory.landed = (game.memory.landed or 0) + 1 end)"};

    // Cash that somebody gave themselves makes a mod fail on that copy only.
    for (const bool atHost : {false, true}) {
        Copy host({counts, picky}), guest({counts, picky});
        Copy& wrong = atHost ? host : guest;
        const auto turns = together(host, guest, 12, [&](int turn) { if (turn == 5) wrong.cash(1) = 60000; });
        const std::string where = atHost ? "a mod that fails at the host" : "a mod that fails at a guest";
        repairs(where, turns, {6});
        check(host.save() == guest.save(), where + ": both agree at the end");
        check(host.off() == guest.off() && host.off() == (atHost ? 2u : 0u), where + ": the host's mods count");
        check(host.kept().Recall(0) == guest.kept().Recall(0) && host.kept().numbers.size() == 5, where + ": memory is whole");
        check(wrong.log().size() == (atHost ? 1u : 2u), where + ": said in its log");
    }

    // A computer that is too slow for a while stops a mod in the middle of paying: some have their cash and some don't.
    for (const bool atHost : {false, true}) {
        Copy host({counts, slow}), guest({counts, slow});
        Copy& late = atHost ? host : guest;
        const auto turns = together(host, guest, 12, [&](int turn) { late.milliseconds = turn == 4 ? 60 : 0; });
        const std::string where = atHost ? "a slow host" : "a slow guest";
        repairs(where, turns, {5});
        check(host.save() == guest.save(), where + ": both agree at the end");
        check(host.off() == guest.off() && host.off() == (atHost ? 2u : 0u), where + ": the host's mods count");
        check(!late.log().empty() && late.log()[0].find("ran for too long") != std::string::npos, where + ": the mod ran for too long");
    }
    // One that stays slow needs a repair each turn, until the host removes the player.
    {
        Copy host({counts, slow}), guest({counts, slow});
        guest.milliseconds = 60;
        repairs("a guest that stays slow", together(host, guest, 5, nothing), {1, 2, 3, 4});
    }

    // A turn that is played again tells the mods again, and a quick save in the middle of a turn doesn't.
    {
        Copy once({counts}), again({counts});
        once.play();
        again.play();
        const Bytes before = again.save();
        again.play();
        again.load(before);
        again.play();
        once.play();
        check(once.save() == again.save(), "a turn that is played again changes nothing twice");
    }

    // What fits: the last number too, and the word behind it is the one for mods that are off.
    {
        Copy one({counts, picky}), two({counts, picky});
        auto& kept = one.kept();
        for (std::uint32_t key = 1; key <= FsModMemory::kMostNumbers; ++key) check(kept.Remember(key, -static_cast<std::int32_t>(key)), "room for number " + std::to_string(key));
        check(!kept.Remember(100000, 1) && kept.Remember(5, 1), "no more room, but for those that are there");
        two.load(one.save());
        check(two.kept().numbers == kept.numbers && two.off() == 0 && two.save() == one.save(), "all numbers arrive");
        check(kept.Remember(5, std::nullopt) && kept.Remember(100000, 1), "a forgotten number leaves its place");
    }

    std::printf("%d failures, %d mods tried\n", failures, static_cast<int>(all.size()));
    return failures != 0;
}
