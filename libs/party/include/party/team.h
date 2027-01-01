// Who decides when several people share one place. People are numbered from 0, in the order in which they came.
#pragma once

#include <cstdint>
#include <vector>

namespace party {

enum class Deciding {
    Turns,     // one person for a whole turn, then the next
    First,     // whoever answers first
    Captain,   // always the same person
};

class Team {
public:
    static constexpr int kEverybody = -1, kNobody = -2;

    Deciding how() const { return how_; }
    Deciding next() const { return next_; }    // from the team's next turn on
    int captain() const { return captain_; }

    // Counts from the team's next turn, so that nobody loses a turn that has begun. Before the first one it counts at once.
    void choose(Deciding how);
    void promote(int person) { captain_ = person; }

    void matchBegins();
    // `here` says for each person whether their phone is there now.
    void turnBegins(const std::vector<bool>& here);
    // Whose answer counts now: a person, kEverybody, or kNobody when no phone is there. Somebody else decides for a person who is away.
    int decider(const std::vector<bool>& here) const;
    // Who decides in the turn after this one, in the same way.
    int after(const std::vector<bool>& here) const;
    // A person is gone for good, and those behind move up.
    void left(int person);

private:
    Deciding how_ = Deciding::Turns, next_ = Deciding::Turns;
    int at_ = 0, captain_ = 0;
    bool playing_ = false;    // the team had a turn in this match
};

// A team that votes on each decision.
struct Vote {
    int pick = 0;
    int amount = 0;    // where the choice is a number
};
// What the most want. Chance decides between choices that are level. Of their amounts the middle one counts, so that one person can't
// pull it far. There has to be a vote.
Vote mostWanted(const std::vector<Vote>& votes, std::uint32_t chance);
// How many teams there should be when the next person comes, of `most`: two at first, and another one once everybody has company. `people`
// are the teams that are there.
int openTeams(const std::vector<int>& people, int most);
// Which team gets the next person: one with the fewest people, by chance if there are several. -1 is a team that can't take anybody; if
// none can, so is the answer.
int smallestTeam(const std::vector<int>& people, std::uint32_t chance);

} // namespace party
