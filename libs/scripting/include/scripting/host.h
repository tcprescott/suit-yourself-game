// Runs mods written in Luau. Each mod gets its own sandboxed virtual machine.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace scripting {

struct Limits {
    std::size_t memoryBytes = 16u << 20;  // per mod
    std::size_t sourceBytes = 256u << 10;
    // Loop turns and calls. These stop a script at the same point on every PC.
    std::uint32_t loadSteps = 1000000;
    std::uint32_t eventSteps = 100000;
    // Backstop for slow library calls. This depends on the speed of the PC, so
    // online play must not let one player's copy stop a mod on its own.
    double wallMilliseconds = 250;
};

// What a handler is told before the value it may change.
struct Player { int index; };
struct Square { int index; };
using Argument = std::variant<Player, Square, double, std::string>;
using Arguments = std::vector<Argument>;

// What a field of a player, a square or the match holds. Empty is nil in the script, and a list is a table from 1.
using Field = std::variant<std::monostate, double, std::string, bool, Player, Square, std::vector<double>,
                           std::vector<Player>, std::vector<Square>>;

// What a mod asks the audience: people with a phone who don't play. See recomp/docs/modding/audience.md.
struct Question {
    std::string name;    // by which the mod knows the answer
    std::string text;
    std::vector<std::variant<std::string, Player>> choices;
    int turns = 0;       // how many turns there are to vote; 0: until the turn comes round to the same player
};

// A mod has teams with phones vote on each decision. See recomp/docs/chaos-vote.md.
struct TeamVote {
    int teams = 2;       // people who join are spread over this many
    int seconds = 10;    // that the others have after a team's first vote
    bool operator==(const TeamVote& other) const { return teams == other.teams && seconds == other.seconds; }
};

// The only way a script can see the game.
class GameView {
  public:
    virtual ~GameView() = default;
    // These return false if there is no such player, square or field.
    virtual bool playerField(int player, const std::string& name, Field* out) = 0;
    virtual bool squareField(int, const std::string&, Field*) { return false; }

    // Whether a match is being played. Everything below is only asked during one, apart from `chance`.
    virtual bool playing() { return false; }
    // game.NAME in a script.
    virtual bool matchField(const std::string&, Field*) { return false; }
    // What game.random depends on besides the question: the same on every PC, and another one each turn. Nothing when
    // there is no chance now.
    virtual std::optional<std::uint64_t> chance(const Arguments&) { return std::nullopt; }
    // A number that a mod keeps for the match, under a key made from the names. The game has to keep it wherever it
    // keeps the match. `remember` returns false when there is no room; no value forgets the number.
    virtual std::optional<std::int32_t> recall(std::uint32_t) { return std::nullopt; }
    virtual bool remember(std::uint32_t, std::optional<std::int32_t>) { return false; }
    // Adds to a player's cash, or takes from it. The host has made sure that they have it, with playerField("cash").
    // Returns false where cash can't be moved.
    virtual bool addCash(int, std::int32_t) { return false; }
    // Asks the audience. False when another question is open already, or there is no room to keep this one.
    virtual bool ask(const Question&) { return false; }
    // Has a player get a venture card where they stop next. False when they are out, or wait for another one already.
    virtual bool giveCard(int, int) { return false; }
};

constexpr int kVentureCards = 128;              // numbered from 1
constexpr std::int32_t kMostCash = 999999;      // that a player can have
constexpr std::size_t kLongestCard = 200;       // bytes of a card's words
// Of a question to the audience; the texts in bytes.
constexpr std::size_t kLongestQuestionName = 24, kLongestQuestion = 100, kLongestChoice = 32, kMostChoices = 4;
constexpr int kMostVotingTurns = 40;
constexpr int kMostTeams = 4, kLeastVoteSeconds = 3, kMostVoteSeconds = 60;    // of a TeamVote

// What one mod changed about a number, for screens that show how it adds up.
struct Change {
    std::string label;  // the mod's text, or its name without ".luau"
    std::int32_t amount;
};

class Host {
  public:
    // `events` lists the names that scripts may pass to game.on.
    Host(GameView& game, std::vector<std::string> events, Limits limits = {});
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // The events in which mods may change what they keep for the match, and move cash: those that every PC in an online match asks
    // exactly once. None by default.
    void letRemember(std::vector<std::string> events) { remembering_ = std::move(events); }

    // Loads one mod from source text. Returns false and logs why if it is refused. If a mod of this name is there
    // already, the new version takes its place and starts afresh, or the old one stays if the new one is refused.
    // This and the other functions that change the list may not be called while an event runs.
    bool load(const std::string& name, const std::string& source);
    void remove(const std::string& name);
    // Has the mods run in the order of their names.
    void sort();
    // Loads a mod only to see whether it would be refused. Returns why, or nothing.
    std::string check(const std::string& name, const std::string& source);

    // Receives what scripts print, one line at a time. Without it, print does nothing. It must not call the host.
    using Print = std::function<void(const std::string& name, const std::string& line)>;
    void onPrint(Print print) { print_ = std::move(print); }

    // Runs an event through every mod in load order. Each handler gets the
    // previous answer, and returning nothing keeps it. A mod that fails is
    // switched off and everything it answered for this event is dropped.
    // `changes` receives what each mod added or took away. A handler can return a
    // text after the number to label it; it is cut to 20 characters.
    std::int32_t number(const std::string& event, int player, std::int32_t value,
                                            std::int32_t low, std::int32_t high,
                                            std::vector<Change>* changes = nullptr);
    bool flag(const std::string& event, int player, bool value);
    // The same for an event on a square: handlers get (player, square, value).
    std::int32_t numberAt(const std::string& event, int player, int square, std::int32_t value,
                          std::int32_t low, std::int32_t high,
                          std::vector<Change>* changes = nullptr);
    // The same with any arguments: handlers get them in order, and then the value.
    std::int32_t number(const std::string& event, const Arguments& arguments, std::int32_t value,
                        std::int32_t low, std::int32_t high,
                        std::vector<Change>* changes = nullptr);
    bool flag(const std::string& event, const Arguments& arguments, bool value);
    // Text of at most `size` bytes without zeros. Bytes that are not UTF-8 are possible.
    std::string text(const std::string& event, const Arguments& arguments,
                     const std::string& value, std::size_t size);
    // One of `choices`.
    std::string choice(const std::string& event, const Arguments& arguments,
                       const std::string& value, const std::vector<std::string>& choices);

    // Tells the mods that something happened. `value` goes last, as always, but answers don't count.
    void tell(const std::string& event, const Arguments& arguments, std::int32_t value);

    // What a mod wrote on this venture card in place of the game's words, or null. If several mods made the card, the
    // last one counts.
    const std::string* cardText(int card) const;
    // Plays the card as that mod made it. Every PC in an online match has to do it exactly once. Returns false if no
    // mod made the card.
    bool playCard(int card, int player);

    // Whether teams vote now, and how. If several mods say so, the last one counts.
    std::optional<TeamVote> teamVote() const;

    // Whether any mod that is still on handles the event. Saves working out the arguments.
    bool handles(const std::string& event) const;

    // Every mod that loaded, in load order.
    struct Status {
        std::string name;
        bool active;
        std::string problem;  // why it was switched off
    };
    std::vector<Status> mods() const;

    // Which mods are switched off, as bits in load order, for the first 32. An online match sends them with its state, so
    // that a mod which failed on one PC only is on or off everywhere again.
    std::uint32_t switchedOff() const;
    void switchOff(std::uint32_t mods);

    // Why each mod was refused or switched off.
    const std::vector<std::string>& log() const { return log_; }

  private:
    class Mod;
    Mod* cardOwner(int card) const;
    template <class T, class Take>
    T run(const std::string& event, const Arguments& arguments, T value, Take take,
          std::vector<Change>* changes = nullptr);

    GameView& game_;
    std::vector<std::string> events_, remembering_;
    Limits limits_;
    std::vector<std::unique_ptr<Mod>> mods_;
    std::vector<std::string> log_;
    Print print_;
};

}  // namespace scripting
