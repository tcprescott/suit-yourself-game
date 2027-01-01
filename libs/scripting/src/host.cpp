#include "scripting/host.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <string_view>
#include <type_traits>

#include "lua.h"
#include "luacode.h"
#include "lualib.h"

namespace scripting {

namespace {
using Clock = std::chrono::steady_clock;
constexpr double kMaxSearchCost = 1e7;
constexpr std::size_t kMostHandlers = 1000;  // of a mod, for all events together
constexpr int kPrintedLines = 20;            // for each event, so that a loop can't flood whoever reads them
constexpr std::size_t kPrintedBytes = 500;   // of a line

void push(lua_State* L, std::int32_t v) { lua_pushnumber(L, v); }
void push(lua_State* L, bool v) { lua_pushboolean(L, v); }
void push(lua_State* L, const std::string& v) { lua_pushlstring(L, v.data(), v.size()); }

// Only reads real strings: converting a number would allocate, which is not
// safe outside a protected call.
std::string errorText(lua_State* L) {
    if (lua_type(L, -1) != LUA_TSTRING) return "error without a message";
    return lua_tostring(L, -1);
}

// FNV-1a over 64 bits, then mixed so that every bit counts. Part of what mods keep and of their chance, so changing it
// changes matches that are saved.
struct Mixer {
    std::uint64_t state = 0xCBF29CE484222325u;
    void byte(unsigned char value) { state = (state ^ value) * 0x100000001B3u; }
    void add(std::uint64_t value) { for (int i = 0; i < 8; ++i) byte(static_cast<unsigned char>(value >> (i * 8))); }
    void add(std::string_view text) {
        add(static_cast<std::uint64_t>(text.size()));
        for (const char c : text) byte(static_cast<unsigned char>(c));
    }
    std::uint64_t result() const {
        std::uint64_t out = state;
        out = (out ^ (out >> 30)) * 0xBF58476D1CE4E5B9u;
        out = (out ^ (out >> 27)) * 0x94D049BB133111EBu;
        return out ^ (out >> 31);
    }
};

void mix(Mixer& mixer, std::int32_t v) { mixer.add(static_cast<std::uint64_t>(static_cast<std::int64_t>(v))); }
void mix(Mixer& mixer, bool v) { mixer.add(static_cast<std::uint64_t>(v)); }
void mix(Mixer& mixer, const std::string& v) { mixer.add(std::string_view(v)); }

// Text the game can draw on one line: valid UTF-8, no control characters, none of
// the brackets the game reads as commands, and at most 20 characters.
std::string plainText(std::string_view text) {
    std::string out;
    int characters = 0;
    for (std::size_t i = 0; i < text.size() && characters < 20;) {
        const auto first = static_cast<unsigned char>(text[i]);
        const std::size_t size = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : 0;
        bool valid = size != 0 && i + size <= text.size();
        std::uint32_t code = size == 1 ? first : first & (0xFFu >> (size + 1));
        for (std::size_t k = 1; valid && k < size; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            valid = (next & 0xC0) == 0x80;
            code = code << 6 | (next & 0x3F);
        }
        if (!valid) {
            ++i;
            continue;
        }
        const bool skip = code < 0x20 || (code >= 0x7F && code < 0xA0) || code == '<' || code == '>' ||
                (size == 3 && code < 0x800) || (code >= 0xD800 && code < 0xF900) || code >= 0xFFF0 ||
                (code >= 0x2028 && code <= 0x202E);
        if (!skip) {
            out.append(text.substr(i, size));
            ++characters;
        }
        i += size;
    }
    return out;
}
}  // namespace

class Host::Mod {
  public:
    Mod(std::string name, GameView& game, const std::vector<std::string>& events,
            const Limits& limits, const Print* print)
            : name(std::move(name)), game_(game), events_(events), limits_(limits), print_(print) {
        open();
    }
    ~Mod() { lua_close(L_); }

    // Returns an error message, or "" on success.
    std::string load(const std::string& source) {
        lua_CompileOptions options{};
        options.optimizationLevel = 1;
        options.debugLevel = 1;
        // Always compiled here. Luau bytecode from outside is not safe to run.
        std::size_t size = 0;
        char* code = luau_compile(source.data(), source.size(), &options, &size);
        lua_State* thread = lua_newthread(L_);
        luaL_sandboxthread(thread);
        int failed = luau_load(thread, ("=" + name).c_str(), code, size, 0);
        std::free(code);
        begin(limits_.loadSteps);
        if (!failed) failed = protectedCall(thread, 0, 0);
        std::string error = failed ? errorText(thread) : "";
        lua_settop(L_, 0);
        loading_ = false;
        return error;
    }

    // Starts an event. All of the mod's handlers for it share one allowance of steps, time and printed lines.
    template <class T>
    void beginEvent(const std::string& event, const Arguments& arguments, const T& value, bool mayRemember) {
        begin(limits_.eventSteps);
        question_ = [this, &event, &arguments, value](std::uint64_t key) {
            Mixer mixer;
            mixer.add(key);
            mixer.add(std::string_view(name));
            mixer.add(std::string_view(event));
            for (const Argument& argument : arguments) {
                if (const auto* player = std::get_if<Player>(&argument)) mix(mixer, player->index);
                else if (const auto* square = std::get_if<Square>(&argument)) mix(mixer, square->index);
                else if (const auto* number = std::get_if<double>(&argument)) mix(mixer, static_cast<std::int32_t>(*number));
                else mix(mixer, std::get<std::string>(argument));
            }
            mix(mixer, value);
            mixer.add(static_cast<std::uint64_t>(drawn_++));
            return mixer.result();
        };
        arguments_ = &arguments;
        drawn_ = 0;
        mayRemember_ = mayRemember;
        notNow_.clear();
    }
    // Whether a handler stopped with this error only because no match is being played yet.
    bool cameTooEarly(const std::string& error) const {
        return !notNow_.empty() && error.size() >= notNow_.size() &&
               error.compare(error.size() - notNow_.size(), notNow_.size(), notNow_) == 0;
    }
    void endEvent() {
        arguments_ = nullptr;
        question_ = nullptr;
        mayRemember_ = false;
    }

    // Calls one handler with the arguments and the value. `take` reads the answer.
    template <class T, class Take>
    std::string call(int handler, const Arguments& arguments, T* value, Take take, std::string* label) {
        Call<T> call{handler, arguments, *value};
        lua_pushcfunction(L_, invoke<T>, "event");
        lua_pushlightuserdata(L_, &call);
        std::string error;
        if (protectedCall(L_, 1, 2)) {
            error = errorText(L_);
        } else {
            if (lua_type(L_, 2) == LUA_TSTRING) {
                std::size_t size = 0;
                const char* text = lua_tolstring(L_, 2, &size);
                *label = plainText({text, std::min<std::size_t>(size, 200)});
            }
            lua_settop(L_, 1);
            if (!lua_isnil(L_, 1)) error = take(L_, value);
        }
        lua_settop(L_, 0);
        return error;
    }

    const std::string name;
    bool active = true;
    std::set<std::string> left;     // events that came too early for it, once each
    std::string problem;
    std::map<std::string, std::vector<int>> handlers;
    struct Card {
        std::string text;
        int play;
    };
    std::map<int, Card> cards;
    std::optional<TeamVote> vote;

  private:
    template <class T>
    struct Call {
        int handler;
        const Arguments& arguments;
        const T& value;
    };

    // Building the arguments can run out of memory, so it is protected as well.
    template <class T>
    static int invoke(lua_State* L) {
        const auto* call = static_cast<const Call<T>*>(lua_tolightuserdata(L, 1));
        lua_getref(L, call->handler);
        for (const Argument& argument : call->arguments) {
            if (const auto* player = std::get_if<Player>(&argument)) pushThing(L, "Player", player->index);
            else if (const auto* square = std::get_if<Square>(&argument)) pushThing(L, "Square", square->index);
            else if (const auto* number = std::get_if<double>(&argument)) lua_pushnumber(L, *number);
            else push(L, std::get<std::string>(argument));
        }
        push(L, call->value);
        lua_call(L, static_cast<int>(call->arguments.size()) + 1, 2);
        return 2;
    }

    // Players and squares are only numbers underneath. Scripts never see a game address.
    static void pushThing(lua_State* L, const char* type, int number) {
        *static_cast<int*>(lua_newuserdata(L, sizeof(int))) = number;
        luaL_getmetatable(L, type);
        lua_setmetatable(L, -2);
    }

    void begin(std::uint32_t steps) {
        steps_ = steps;
        printed_ = 0;
        start_ = Clock::now();
    }

    // The memory limit only applies in here. Outside, a failed allocation would
    // have nowhere to report the error and would take the game down.
    int protectedCall(lua_State* L, int arguments, int results) {
        capped_ = true;
        const int failed = lua_pcall(L, arguments, results, 0);
        capped_ = false;
        return failed;
    }

    static Mod* of(lua_State* L) {
        return static_cast<Mod*>(lua_callbacks(L)->userdata);
    }

    static void* allocate(void* self, void* block, std::size_t before, std::size_t after) {
        auto* mod = static_cast<Mod*>(self);
        if (after == 0) {
            mod->used_ -= before;
            std::free(block);
            return nullptr;
        }
        if (mod->capped_ && after > before &&
                mod->used_ + (after - before) > mod->limits_.memoryBytes)
            return nullptr;
        void* moved = std::realloc(block, after);
        if (moved) mod->used_ += after - before;
        return moved;
    }

    // Luau calls this on every loop turn and function call.
    static void interrupt(lua_State* L, int gc) {
        if (gc >= 0) return;  // errors are not allowed during garbage collection
        step(L, false);
    }

    static void step(lua_State* L, bool slow) {
        Mod* mod = of(L);
        if (mod->steps_ > 0) {
            --mod->steps_;
            if (!slow && mod->steps_ % 64 != 0) return;
            const std::chrono::duration<double, std::milli> elapsed = Clock::now() - mod->start_;
            if (elapsed.count() <= mod->limits_.wallMilliseconds) return;
            mod->steps_ = 0;
        }
        // Every later step fails too, so a script can't hide the stop with pcall.
        luaL_checkstack(L, 2, nullptr);
        // Between a script's own steps, luaL_error doesn't know the line.
        lua_Debug at;
        if (!slow && lua_getinfo(L, 0, "sl", &at) && at.currentline > 0) luaL_error(L, "%s:%d: ran for too long", at.short_src, at.currentline);
        luaL_error(L, "ran for too long");
    }

    // game.on(event, handler)
    static int on(lua_State* L) {
        Mod* mod = of(L);
        const char* event = luaL_checkstring(L, 1);
        luaL_checktype(L, 2, LUA_TFUNCTION);
        if (!mod->loading_) luaL_error(L, "game.on only works while the mod is loading");
        if (std::find(mod->events_.begin(), mod->events_.end(), event) == mod->events_.end())
            luaL_error(L, "unknown event '%s'", event);
        if (mod->registered_++ >= kMostHandlers) luaL_error(L, "too many handlers");
        mod->handlers[event].push_back(lua_ref(L, 2));
        return 0;
    }

    // game.team_vote(teams, seconds)
    static int voteInTeams(lua_State* L) {
        Mod* mod = of(L);
        const double teams = lua_isnoneornil(L, 1) ? TeamVote{}.teams : wholeNumber(L, 1);
        const double seconds = lua_isnoneornil(L, 2) ? TeamVote{}.seconds : wholeNumber(L, 2);
        if (!mod->loading_) luaL_error(L, "game.team_vote only works while the mod is loading");
        if (teams < 1 || teams > kMostTeams) luaL_error(L, "game.team_vote takes 1 to %d teams", kMostTeams);
        if (seconds < kLeastVoteSeconds || seconds > kMostVoteSeconds) luaL_error(L, "game.team_vote takes %d to %d seconds", kLeastVoteSeconds, kMostVoteSeconds);
        mod->vote = TeamVote{static_cast<int>(teams), static_cast<int>(seconds)};
        return 0;
    }

    // game.card(number, {text = "...", play = function(player) ... end})
    static int card(lua_State* L) {
        Mod* mod = of(L);
        const double number = wholeNumber(L, 1);
        luaL_checktype(L, 2, LUA_TTABLE);
        if (!mod->loading_) luaL_error(L, "game.card only works while the mod is loading");
        if (number < 1 || number > kVentureCards) luaL_error(L, "there is no card %d, only 1 to %d", static_cast<int>(number), kVentureCards);
        if (mod->cards.count(static_cast<int>(number)) != 0) luaL_error(L, "card %d is there twice", static_cast<int>(number));
        for (lua_pushnil(L); lua_next(L, 2) != 0; lua_pop(L, 1)) {
            const std::string_view name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
            if (name != "text" && name != "play") luaL_error(L, "a card has only text and play");
        }
        lua_rawgetfield(L, 2, "text");
        lua_rawgetfield(L, 2, "play");
        if (lua_type(L, 3) != LUA_TSTRING) luaL_error(L, "a card needs text, in quotes");
        if (!lua_isfunction(L, 4)) luaL_error(L, "a card needs play, a function");
        std::size_t size = 0;
        const char* text = lua_tolstring(L, 3, &size);
        if (size == 0 || size > kLongestCard) luaL_error(L, "a card's text has 1 to %d letters", static_cast<int>(kLongestCard));
        if (std::string_view(text, size).find('\0') != std::string_view::npos) luaL_error(L, "a card's text can't have a zero byte");
        const int play = lua_ref(L, 4);
        mod->cards[static_cast<int>(number)] = {std::string(text, size), play};
        return 0;
    }

    // Cash moves only where every PC in an online match does it exactly once. Everything in here is looked up again
    // for each payment, because the one before may have changed it.
    static void mayPay(lua_State* L, const char* function) {
        needsMatch(L);
        step(L, true);
        if (!of(L)->mayRemember_) luaL_error(L, "%s can't be used in this event", function);
    }
    static std::int32_t cashOf(lua_State* L, int player) {
        Field cash;
        if (!of(L)->game_.playerField(player, "cash", &cash) || !std::holds_alternative<double>(cash)) luaL_error(L, "cash can't be moved here");
        return static_cast<std::int32_t>(std::get<double>(cash));
    }
    static bool inPlay(lua_State* L, int player) {
        Field playing;
        return of(L)->game_.playerField(player, "playing", &playing) && std::holds_alternative<bool>(playing) && std::get<bool>(playing);
    }
    static void addCash(lua_State* L, int player, std::int32_t amount) {
        if (amount != 0 && !of(L)->game_.addCash(player, amount)) luaL_error(L, "cash can't be moved here");
    }
    // Rounded down, as answers are.
    static double cashAmount(lua_State* L, int at) {
        luaL_checktype(L, at, LUA_TNUMBER);
        const double amount = std::floor(lua_tonumber(L, at));
        if (!(amount >= -kMostCash && amount <= kMostCash)) luaL_error(L, "this is no amount of cash");
        return amount;
    }
    static std::int32_t canPay(lua_State* L, int player) { return inPlay(L, player) ? std::max(cashOf(L, player), 0) : 0; }
    static std::int32_t canTake(lua_State* L, int player) { return inPlay(L, player) ? std::max(kMostCash - std::max(cashOf(L, player), 0), 0) : 0; }

    // game.pay(from, to, amount): returns what was paid, at most what `from` has. Nobody has to sell for it.
    static int pay(lua_State* L) {
        const int from = *static_cast<int*>(luaL_checkudata(L, 1, "Player")), to = *static_cast<int*>(luaL_checkudata(L, 2, "Player"));
        const auto wanted = static_cast<std::int32_t>(cashAmount(L, 3));
        if (wanted < 0) luaL_error(L, "game.pay needs an amount from 0 up");
        mayPay(L, "game.pay");
        const std::int32_t paid = from == to ? 0 : std::min({wanted, canPay(L, from), canTake(L, to)});
        addCash(L, from, -paid);
        addCash(L, to, paid);
        lua_pushnumber(L, paid);
        return 1;
    }

    // game.give(player, amount): from the bank, or to it if the amount is below 0. Returns what really changed.
    static int give(lua_State* L) {
        const int player = *static_cast<int*>(luaL_checkudata(L, 1, "Player"));
        const auto wanted = static_cast<std::int32_t>(cashAmount(L, 2));
        mayPay(L, "game.give");
        const std::int32_t given = wanted < 0 ? -std::min(-wanted, canPay(L, player)) : std::min(wanted, canTake(L, player));
        addCash(L, player, given);
        lua_pushnumber(L, given);
        return 1;
    }

    // A text for the audience: not empty, without line breaks and the like.
    static std::string shortText(lua_State* L, int at, std::size_t most, const char* what) {
        std::size_t size = 0;
        const char* text = lua_type(L, at) == LUA_TSTRING ? lua_tolstring(L, at, &size) : nullptr;
        if (!text) luaL_error(L, "%s has to be text, in quotes", what);
        if (size == 0 || size > most) luaL_error(L, "%s has 1 to %d letters", what, static_cast<int>(most));
        for (std::size_t i = 0; i < size; ++i)
            if (static_cast<unsigned char>(text[i]) < 0x20 || text[i] == 0x7F) luaL_error(L, "%s has to be one line", what);
        return std::string(text, size);
    }

    // game.ask(name, question, choices, turns): returns whether it was asked. The answer comes in audience_chose.
    static int ask(lua_State* L) {
        luaL_checktype(L, 3, LUA_TTABLE);
        const int count = lua_objlen(L, 3);
        if (count < 2 || count > static_cast<int>(kMostChoices)) luaL_error(L, "game.ask needs 2 to %d choices", static_cast<int>(kMostChoices));
        const double turns = lua_isnoneornil(L, 4) ? 0 : wholeNumber(L, 4);
        if (!lua_isnoneornil(L, 4) && (turns < 1 || turns > kMostVotingTurns)) luaL_error(L, "game.ask takes 1 to %d turns", kMostVotingTurns);
        mayPay(L, "game.ask");
        Question question;
        question.name = shortText(L, 1, kLongestQuestionName, "the name of a question");
        question.text = shortText(L, 2, kLongestQuestion, "a question");
        question.turns = static_cast<int>(turns);
        for (int i = 1; i <= count; ++i) {
            lua_rawgeti(L, 3, i);
            if (lua_isuserdata(L, -1)) question.choices.emplace_back(Player{*static_cast<int*>(luaL_checkudata(L, -1, "Player"))});
            else question.choices.emplace_back(shortText(L, lua_gettop(L), kLongestChoice, "a choice"));
            lua_pop(L, 1);
        }
        lua_pushboolean(L, of(L)->game_.ask(question));
        return 1;
    }

    // game.give_card(player, card): they get it where they stop next. Returns whether they will.
    static int giveCard(lua_State* L) {
        const int player = *static_cast<int*>(luaL_checkudata(L, 1, "Player"));
        const double number = wholeNumber(L, 2);
        if (number < 1 || number > kVentureCards) luaL_error(L, "there is no card %d, only 1 to %d", static_cast<int>(number), kVentureCards);
        mayPay(L, "game.give_card");
        lua_pushboolean(L, inPlay(L, player) && of(L)->game_.giveCard(player, static_cast<int>(number)));
        return 1;
    }

    static int playerIndex(lua_State* L) {
        const int player = *static_cast<int*>(luaL_checkudata(L, 1, "Player"));
        const char* field = luaL_checkstring(L, 2);
        if (std::string_view(field) == "memory") {
            pushThing(L, "Memory", player);
            return 1;
        }
        Field value;
        if (!of(L)->game_.playerField(player, field, &value))
            luaL_error(L, "player has no field '%s'", field);
        return pushField(L, value);
    }

    static int squareIndex(lua_State* L) {
        const int square = *static_cast<int*>(luaL_checkudata(L, 1, "Square"));
        const char* field = luaL_checkstring(L, 2);
        Field value;
        if (!of(L)->game_.squareField(square, field, &value))
            luaL_error(L, "square has no field '%s'", field);
        return pushField(L, value);
    }

    static int pushField(lua_State* L, const Field& value) {
        if (const auto* number = std::get_if<double>(&value)) lua_pushnumber(L, *number);
        else if (const auto* text = std::get_if<std::string>(&value)) lua_pushlstring(L, text->data(), text->size());
        else if (const auto* yes = std::get_if<bool>(&value)) lua_pushboolean(L, *yes);
        else if (const auto* player = std::get_if<Player>(&value)) pushThing(L, "Player", player->index);
        else if (const auto* square = std::get_if<Square>(&value)) pushThing(L, "Square", square->index);
        else if (const auto* numbers = std::get_if<std::vector<double>>(&value))
            pushList(L, *numbers, [L](double each) { lua_pushnumber(L, each); });
        else if (const auto* players = std::get_if<std::vector<Player>>(&value))
            pushList(L, *players, [L](Player each) { pushThing(L, "Player", each.index); });
        else if (const auto* squares = std::get_if<std::vector<Square>>(&value))
            pushList(L, *squares, [L](Square each) { pushThing(L, "Square", each.index); });
        else lua_pushnil(L);
        return 1;
    }

    // Making a list takes longer the longer it is, so each entry is a step.
    template <class T, class Push>
    static void pushList(lua_State* L, const std::vector<T>& list, Push pushEach) {
        lua_createtable(L, static_cast<int>(list.size()), 0);
        for (std::size_t i = 0; i < list.size(); ++i) {
            step(L, false);
            pushEach(list[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
    }

    // The same player or square is another object each time a script gets it.
    static int same(lua_State* L, const char* type) {
        lua_pushboolean(L, *static_cast<int*>(luaL_checkudata(L, 1, type)) == *static_cast<int*>(luaL_checkudata(L, 2, type)));
        return 1;
    }
    static int samePlayer(lua_State* L) { return same(L, "Player"); }
    static int sameSquare(lua_State* L) { return same(L, "Square"); }

    static void needsMatch(lua_State* L) {
        Mod* mod = of(L);
        if (mod->arguments_ && mod->game_.playing()) return;
        luaL_error(L, "%s", mod->notNow("no match is being played yet"));
    }

    // The game asks some rules before a match too, such as for the board that a menu shows. A handler that needs the
    // match then can't answer, which is no mistake of the mod's.
    const char* notNow(const char* why) {
        if (arguments_) notNow_ = why;
        return why;
    }

    // game.players, game.turn and so on.
    static int gameIndex(lua_State* L) {
        const char* field = luaL_checkstring(L, 2);
        if (std::string_view(field) == "memory") {
            pushThing(L, "Memory", -1);
            return 1;
        }
        needsMatch(L);
        Field value;
        if (!of(L)->game_.matchField(field, &value)) luaL_error(L, "game has no field '%s'", field);
        return pushField(L, value);
    }

    // game.random(high) or game.random(low, high): a whole number. The same question in the same turn draws the same
    // numbers, however often and on whichever PC it is asked.
    static int random(lua_State* L) {
        Mod* mod = of(L);
        step(L, false);
        const bool both = lua_gettop(L) > 1;
        const double low = both ? wholeNumber(L, 1) : 1, high = wholeNumber(L, both ? 2 : 1);
        if (low > high) luaL_error(L, "game.random needs the lower number first");
        const auto key = mod->arguments_ ? mod->game_.chance(*mod->arguments_) : std::nullopt;
        if (!key) luaL_error(L, "%s", mod->notNow("game.random only works during a match"));
        const auto range = static_cast<std::uint64_t>(high - low) + 1;     // at most 2^32
        lua_pushnumber(L, low + static_cast<double>((mod->question_(*key) >> 32) * range >> 32));
        return 1;
    }

    static double wholeNumber(lua_State* L, int at) {
        luaL_checktype(L, at, LUA_TNUMBER);     // no text that looks like one
        const double value = lua_tonumber(L, at);
        if (!(value >= -2147483648.0 && value <= 2147483647.0) || value != std::floor(value)) luaL_error(L, "expected a whole number");
        return value;
    }

    // game.memory and player.memory. -1 is the match's own.
    static std::uint32_t memoryKey(lua_State* L) {
        const int owner = *static_cast<int*>(luaL_checkudata(L, 1, "Memory"));
        std::size_t size = 0;
        const char* name = luaL_checklstring(L, 2, &size);
        if (size > 40) luaL_error(L, "a name in memory has at most 40 letters");
        needsMatch(L);
        step(L, false);
        Mixer mixer;
        mixer.add(std::string_view(of(L)->name));
        mix(mixer, static_cast<std::int32_t>(owner));
        mixer.add(std::string_view(name, size));
        const auto key = static_cast<std::uint32_t>(mixer.result());
        return key == 0 ? 1 : key;
    }
    static int recall(lua_State* L) {
        const std::uint32_t key = memoryKey(L);
        if (const auto value = of(L)->game_.recall(key)) lua_pushnumber(L, *value);
        else lua_pushnil(L);
        return 1;
    }
    static int remember(lua_State* L) {
        const std::uint32_t key = memoryKey(L);
        if (!of(L)->mayRemember_) luaL_error(L, "memory can't be changed in this event");
        std::optional<std::int32_t> value;
        if (!lua_isnil(L, 3)) value = static_cast<std::int32_t>(wholeNumber(L, 3));
        if (!of(L)->game_.remember(key, value)) luaL_error(L, "no room left in memory");
        return 0;
    }

    static void addType(lua_State* L, const char* type, lua_CFunction index, const char* other, lua_CFunction otherwise) {
        luaL_newmetatable(L, type);
        lua_pushcfunction(L, index, type);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, otherwise, type);
        lua_setfield(L, -2, other);
        lua_pushstring(L, "locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
        lua_pop(L, 1);
    }

    // print(...), with tabs between the values as in Lua. It gives the script nothing back.
    static int print(lua_State* L) {
        Mod* mod = of(L);
        if (!mod->print_ || !*mod->print_ || mod->printed_ > kPrintedLines) return 0;
        if (mod->printed_++ == kPrintedLines) {
            (*mod->print_)(mod->name, "(and more)");
            return 0;
        }
        std::string line;
        const int count = lua_gettop(L);
        for (int i = 1; i <= count && line.size() < kPrintedBytes; ++i) {
            std::size_t size = 0;
            const char* text = luaL_tolstring(L, i, &size);
            if (i > 1) line += '\t';
            line.append(text, std::min(size, kPrintedBytes));
            lua_pop(L, 1);
        }
        if (line.size() > kPrintedBytes) line.resize(kPrintedBytes);
        for (char& c : line)
            if (static_cast<unsigned char>(c) < 0x20 && c != '\t') c = ' ';
        (*mod->print_)(mod->name, line);
        return 0;
    }

    // Luau only counts steps in scripts. A library function that calls another one again and again, as
    // table.foreach(t, string.rep) and sorting with a metamethod do, would never be interrupted. So each call of a
    // library function is a step as well, and looks at the clock, because one call can take milliseconds.
    static int counted(lua_State* L) {
        step(L, true);
        const int arguments = lua_gettop(L);
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_insert(L, 1);
        lua_call(L, arguments, LUA_MULTRET);
        return lua_gettop(L);
    }

    // Comparing a text with a pattern or a separator can't be interrupted either, and the cost is the product of both
    // lengths.
    static int countedSearch(lua_State* L) {
        if (lua_isstring(L, 1) && lua_isstring(L, 2)) {
            std::size_t text = 0, pattern = 0;
            lua_tolstring(L, 1, &text);
            lua_tolstring(L, 2, &pattern);
            if (pattern > 1 && double(text) * double(pattern) > kMaxSearchCost)
                luaL_error(L, "search text too large");
        }
        return counted(L);
    }

    // What table.sort does without a function, but each comparison is a step.
    static int less(lua_State* L) {
        step(L, true);
        lua_pushboolean(L, lua_lessthan(L, 1, 2));
        return 1;
    }
    static int countedSort(lua_State* L) {
        if (lua_gettop(L) == 1 || (lua_gettop(L) > 1 && lua_isnil(L, 2))) {
            lua_settop(L, 1);
            lua_pushcfunction(L, less, "less");
        }
        return counted(L);
    }

    // Puts the counting ones in the place of the functions in the table at the top of the stack.
    static void countCalls(lua_State* L) {
        std::vector<std::string> names;
        for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1))
            if (lua_iscfunction(L, -1) && lua_type(L, -2) == LUA_TSTRING) names.emplace_back(lua_tostring(L, -2));
        for (const std::string& name : names) {
            const bool searches = name == "find" || name == "split" || name == "match" || name == "gmatch" || name == "gsub";
            lua_pushstring(L, name.c_str());
            const char* kept = lua_tostring(L, -1);  // lives as long as the table has it as a key
            lua_getfield(L, -2, kept);
            lua_pushcclosure(L, name == "sort" ? countedSort : searches ? countedSearch : counted, kept, 1);
            lua_settable(L, -3);
        }
    }

    void open() {
        L_ = lua_newstate(allocate, this);
        lua_State* L = L_;
        luaL_openlibs(L);

        // No clock, random numbers or inspection of the machine: any of them could
        // make two PCs disagree in an online match.
        for (const char* name : {"os", "debug", "getfenv", "setfenv", "gcinfo", "newproxy"}) {
            lua_pushnil(L);
            lua_setglobal(L, name);
        }
        lua_getglobal(L, "math");
        for (const char* name : {"random", "randomseed"}) {
            lua_pushnil(L);
            lua_setfield(L, -2, name);
        }
        lua_pop(L, 1);
        for (const char* library : {"string", "table", "buffer", "utf8"}) {
            lua_getglobal(L, library);
            countCalls(L);
            lua_pop(L, 1);
        }
        for (const char* name : {"tostring", "tonumber", "unpack", "select"}) {
            lua_getglobal(L, name);
            lua_pushcclosure(L, counted, name, 1);
            lua_setglobal(L, name);
        }
        lua_pushcfunction(L, print, "print");
        lua_setglobal(L, "print");

        addType(L, "Player", playerIndex, "__eq", samePlayer);
        addType(L, "Square", squareIndex, "__eq", sameSquare);
        addType(L, "Memory", recall, "__newindex", remember);

        lua_newtable(L);
        lua_pushcfunction(L, on, "on");
        lua_setfield(L, -2, "on");
        lua_pushcfunction(L, random, "random");
        lua_setfield(L, -2, "random");
        lua_pushcfunction(L, card, "card");
        lua_setfield(L, -2, "card");
        lua_pushcfunction(L, pay, "pay");
        lua_setfield(L, -2, "pay");
        lua_pushcfunction(L, give, "give");
        lua_setfield(L, -2, "give");
        lua_pushcfunction(L, ask, "ask");
        lua_setfield(L, -2, "ask");
        lua_pushcfunction(L, giveCard, "give_card");
        lua_setfield(L, -2, "give_card");
        lua_pushcfunction(L, voteInTeams, "team_vote");
        lua_setfield(L, -2, "team_vote");
        lua_newtable(L);
        lua_pushcfunction(L, gameIndex, "game");
        lua_setfield(L, -2, "__index");
        lua_pushstring(L, "locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
        lua_setmetatable(L, -2);
        lua_setglobal(L, "game");

        lua_callbacks(L)->userdata = this;
        lua_callbacks(L)->interrupt = interrupt;
        luaL_sandbox(L);
    }

    GameView& game_;
    const std::vector<std::string>& events_;
    const Limits limits_;
    const Print* const print_;
    int printed_ = 0;
    lua_State* L_ = nullptr;
    std::size_t used_ = 0;
    bool capped_ = false;
    bool loading_ = true;
    std::size_t registered_ = 0;
    std::uint32_t steps_ = 0;
    std::function<std::uint64_t(std::uint64_t)> question_;  // the next number of its chance, during an event
    const Arguments* arguments_ = nullptr;                  // the same
    std::uint32_t drawn_ = 0;
    std::string notNow_;                                    // why the event came too early for it, if it did
    bool mayRemember_ = false;
    Clock::time_point start_;
};

Host::Host(GameView& game, std::vector<std::string> events, Limits limits)
        : game_(game), events_(std::move(events)), limits_(limits) {}
Host::~Host() = default;

// Some editors put a mark in front of UTF-8 text.
static std::string withoutMark(const std::string& source) { return source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? source.substr(3) : source; }

bool Host::load(const std::string& name, const std::string& source) {
    std::string error = "file too large";
    if (source.size() <= limits_.sourceBytes) {
        auto mod = std::make_unique<Mod>(name, game_, events_, limits_, &print_);
        error = mod->load(withoutMark(source));
        if (error.empty()) {
            const auto old = std::find_if(mods_.begin(), mods_.end(), [&](const auto& other) { return other->name == name; });
            if (old != mods_.end()) *old = std::move(mod);
            else mods_.push_back(std::move(mod));
            return true;
        }
    }
    log_.push_back(name + ": refused: " + error);
    return false;
}

void Host::remove(const std::string& name) {
    mods_.erase(std::remove_if(mods_.begin(), mods_.end(), [&](const auto& mod) { return mod->name == name; }), mods_.end());
}

void Host::sort() {
    std::stable_sort(mods_.begin(), mods_.end(), [](const auto& a, const auto& b) { return a->name < b->name; });
}

std::string Host::check(const std::string& name, const std::string& source) {
    if (source.size() > limits_.sourceBytes) return "file too large";
    return Mod(name, game_, events_, limits_, nullptr).load(withoutMark(source));
}

std::vector<Host::Status> Host::mods() const {
    std::vector<Status> all;
    for (const auto& mod : mods_) all.push_back({mod->name, mod->active, mod->problem});
    return all;
}

std::uint32_t Host::switchedOff() const {
    std::uint32_t mods = 0;
    for (std::size_t i = 0; i < mods_.size() && i < 32; ++i)
        if (!mods_[i]->active) mods |= 1u << i;
    return mods;
}

void Host::switchOff(std::uint32_t mods) {
    for (std::size_t i = 0; i < mods_.size() && i < 32; ++i) {
        Mod& mod = *mods_[i];
        const bool on = (mods >> i & 1) == 0;
        if (mod.active == on) continue;
        mod.active = on;
        mod.problem = on ? "" : "it is off for the other players";
        log_.push_back(mod.name + (on ? ": switched on again, as for the other players" : ": switched off: " + mod.problem));
    }
}

template <class T, class Take>
T Host::run(const std::string& event, const Arguments& arguments, T value, Take take,
            std::vector<Change>* changes) {
    const bool mayRemember = std::find(remembering_.begin(), remembering_.end(), event) != remembering_.end();
    for (auto& mod : mods_) {
        const auto found = mod->handlers.find(event);
        if (!mod->active || found == mod->handlers.end()) continue;
        T answer = value;
        std::string label;
        mod->beginEvent(event, arguments, value, mayRemember);
        for (int handler : found->second) {
            const std::string error = mod->call(handler, arguments, &answer, take, &label);
            if (error.empty()) continue;
            answer = value;
            if (mod->cameTooEarly(error)) {
                if (mod->left.insert(event).second) log_.push_back(mod->name + ": " + event + " left as it is: " + error);
                break;
            }
            mod->active = false;
            mod->problem = error;
            log_.push_back(mod->name + ": switched off: " + error);
            break;
        }
        mod->endEvent();
        if (!mod->active) continue;
        if constexpr (std::is_same_v<T, std::int32_t>) {
            if (changes && answer != value) {
                if (label.empty()) label = plainText(mod->name.substr(0, mod->name.rfind(".luau")));
                changes->push_back({label, answer - value});
            }
        }
        value = answer;
    }
    return value;
}

std::int32_t Host::number(const std::string& event, int player, std::int32_t value,
                          std::int32_t low, std::int32_t high, std::vector<Change>* changes) {
    return number(event, Arguments{Player{player}}, value, low, high, changes);
}

std::int32_t Host::numberAt(const std::string& event, int player, int square, std::int32_t value,
                            std::int32_t low, std::int32_t high, std::vector<Change>* changes) {
    return number(event, Arguments{Player{player}, Square{square}}, value, low, high, changes);
}

std::int32_t Host::number(const std::string& event, const Arguments& arguments, std::int32_t value,
                          std::int32_t low, std::int32_t high, std::vector<Change>* changes) {
    return run(event, arguments, value, [=](lua_State* L, std::int32_t* out) -> std::string {
        if (lua_type(L, -1) != LUA_TNUMBER) return "must return a number";
        const double answer = std::floor(lua_tonumber(L, -1));
        if (!(answer >= low && answer <= high)) return "returned a number out of range";
        *out = static_cast<std::int32_t>(answer);
        return "";
    }, changes);
}

void Host::tell(const std::string& event, const Arguments& arguments, std::int32_t value) {
    run(event, arguments, value, [](lua_State*, std::int32_t*) { return std::string(); });
}

bool Host::flag(const std::string& event, int player, bool value) {
    return flag(event, Arguments{Player{player}}, value);
}

bool Host::flag(const std::string& event, const Arguments& arguments, bool value) {
    return run(event, arguments, value, [](lua_State* L, bool* out) -> std::string {
        if (!lua_isboolean(L, -1)) return "must return true or false";
        *out = lua_toboolean(L, -1) != 0;
        return "";
    });
}

std::string Host::text(const std::string& event, const Arguments& arguments,
                       const std::string& value, std::size_t size) {
    return run(event, arguments, value, [=](lua_State* L, std::string* out) -> std::string {
        if (lua_type(L, -1) != LUA_TSTRING) return "must return text";
        std::size_t length = 0;
        const char* answer = lua_tolstring(L, -1, &length);
        if (length > size) return "returned a text that is too long";
        if (std::string_view(answer, length).find('\0') != std::string_view::npos) return "returned a text with a zero byte";
        out->assign(answer, length);
        return "";
    });
}

std::string Host::choice(const std::string& event, const Arguments& arguments,
                         const std::string& value, const std::vector<std::string>& choices) {
    return run(event, arguments, value, [&](lua_State* L, std::string* out) -> std::string {
        if (lua_type(L, -1) != LUA_TSTRING) return "must return text";
        std::size_t length = 0;
        const char* answer = lua_tolstring(L, -1, &length);
        const auto found = std::find(choices.begin(), choices.end(), std::string_view(answer, length));
        if (found == choices.end()) return "returned an unknown name";
        *out = *found;
        return "";
    });
}

Host::Mod* Host::cardOwner(int card) const {
    for (auto mod = mods_.rbegin(); mod != mods_.rend(); ++mod)
        if ((*mod)->active && (*mod)->cards.count(card) != 0) return mod->get();
    return nullptr;
}

std::optional<TeamVote> Host::teamVote() const {
    for (auto mod = mods_.rbegin(); mod != mods_.rend(); ++mod)
        if ((*mod)->active && (*mod)->vote) return (*mod)->vote;
    return std::nullopt;
}

const std::string* Host::cardText(int card) const {
    const Mod* mod = cardOwner(card);
    return mod ? &mod->cards.at(card).text : nullptr;
}

bool Host::playCard(int card, int player) {
    Mod* mod = cardOwner(card);
    if (!mod) return false;
    // The card's number is the value, so that game.random differs from card to card. play gets it after the player.
    const Arguments arguments{Player{player}};
    std::int32_t number = card;
    std::string label;
    mod->beginEvent("card", arguments, number, true);
    const std::string error = mod->call(mod->cards.at(card).play, arguments, &number, [](lua_State*, std::int32_t*) { return std::string(); }, &label);
    mod->endEvent();
    if (!error.empty()) {
        mod->active = false;
        mod->problem = error;
        log_.push_back(mod->name + ": switched off: " + error);
    }
    return true;
}

bool Host::handles(const std::string& event) const {
    return std::any_of(mods_.begin(), mods_.end(), [&](const auto& mod) { return mod->active && mod->handlers.count(event) != 0; });
}

}  // namespace scripting
