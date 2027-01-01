#include "party/team.h"

#include <algorithm>
#include <iterator>
#include <map>

namespace party {
namespace {

// The first person who is there, from this one on.
int from(const std::vector<bool>& here, int person) {
    const int all = static_cast<int>(here.size());
    for (int i = 0; i < all; ++i)
        if (const int one = (person + i) % all; here[static_cast<std::size_t>(one)]) return one;
    return Team::kNobody;
}

} // namespace

void Team::choose(Deciding how) {
    next_ = how;
    if (!playing_) how_ = how;
}

void Team::matchBegins() {
    playing_ = false;
    at_ = 0;
    how_ = next_;
}

void Team::turnBegins(const std::vector<bool>& here) {
    how_ = next_;
    const int next = playing_ ? from(here, at_ + 1) : from(here, at_);
    if (next != kNobody) at_ = next;
    playing_ = true;
}

int Team::decider(const std::vector<bool>& here) const {
    const int one = from(here, how_ == Deciding::Captain ? captain_ : at_);
    return one == kNobody || how_ != Deciding::First ? one : kEverybody;
}

int Team::after(const std::vector<bool>& here) const {
    const int one = from(here, next_ == Deciding::Captain ? captain_ : playing_ ? at_ + 1 : at_);
    return one == kNobody || next_ != Deciding::First ? one : kEverybody;
}

void Team::left(int person) {
    if (person < at_) --at_;
    if (person < captain_) --captain_;
    else if (person == captain_) captain_ = 0;
}

Vote mostWanted(const std::vector<Vote>& votes, std::uint32_t chance) {
    std::map<int, std::vector<int>> wanted;    // the amounts, by choice
    for (const Vote& vote : votes) wanted[vote.pick].push_back(vote.amount);
    std::size_t most = 0;
    for (const auto& [pick, amounts] : wanted) most = std::max(most, amounts.size());
    for (auto one = wanted.begin(); one != wanted.end();) one = one->second.size() < most ? wanted.erase(one) : std::next(one);
    auto& [pick, amounts] = *std::next(wanted.begin(), static_cast<std::ptrdiff_t>(chance % wanted.size()));
    const auto middle = amounts.begin() + static_cast<std::ptrdiff_t>((amounts.size() - 1) / 2);
    std::nth_element(amounts.begin(), middle, amounts.end());
    return {pick, *middle};
}

int openTeams(const std::vector<int>& people, int most) {
    const int there = static_cast<int>(people.size());
    const bool company = std::all_of(people.begin(), people.end(), [](int size) { return size >= 2; });
    return std::min(std::max(company ? there + 1 : there, 2), std::max(most, there));
}

int smallestTeam(const std::vector<int>& people, std::uint32_t chance) {
    std::vector<int> smallest;
    for (int i = 0; i < static_cast<int>(people.size()); ++i) {
        const int size = people[static_cast<std::size_t>(i)];
        if (size < 0) continue;
        if (!smallest.empty() && size < people[static_cast<std::size_t>(smallest.front())]) smallest.clear();
        if (smallest.empty() || size == people[static_cast<std::size_t>(smallest.front())]) smallest.push_back(i);
    }
    return smallest.empty() ? -1 : smallest[chance % smallest.size()];
}

} // namespace party
