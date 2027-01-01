// The question that a mod asks the audience: kept as numbers and read again, the count, and the line in the match log.
// With: recomp/runtime/src/hle/fs_audience_vote.cpp
#include <cstdio>
#include <string>

#include "fs_audience_vote.h"

static int failures = 0;
static void check(bool good, const char* what) {
    if (!good) ++failures, std::printf("failed: %s\n", what);
}

int main() {
    using namespace FsAudience;
    using scripting::Player;
    const Kept kept{7, 31, true, {"who", "Who gets a card?", {Player{2}, std::string("Nob\xC3\xB6""dy"), Player{0}}, 4}};
    const std::vector<uint32_t> words = Pack(kept);
    const auto back = Unpack(words);
    check(back && back->number == 7 && back->closes == 31 && back->due && back->question.name == "who" && back->question.text == "Who gets a card?", "a question comes back");
    check(back && back->question.choices.size() == 3 && std::get<Player>(back->question.choices[0]).index == 2 && std::get<std::string>(back->question.choices[1]) == "Nob\xC3\xB6""dy" &&
              std::get<Player>(back->question.choices[2]).index == 0, "its choices too");
    const std::string longest(scripting::kLongestChoice, 'x');
    const Kept big{0xFFFFFFFF, 1, false, {std::string(scripting::kLongestQuestionName, 'n'), std::string(scripting::kLongestQuestion, 'q'), {longest, longest, longest, longest}, 1}};
    check(Unpack(Pack(big)) && Pack(big).size() <= 70, "the longest question takes at most 70 numbers");

    // Whatever a hostile host sends, it is a good question or none. The sanitizers watch.
    for (std::size_t i = 0; i < words.size(); ++i) check(!Unpack({words.begin(), words.begin() + static_cast<std::ptrdiff_t>(i)}), "a part is refused");
    for (std::size_t word = 0; word < words.size(); ++word)
        for (int bit = 0; bit < 32; ++bit) {
            auto changed = words;
            changed[word] ^= 1u << bit;
            if (const auto read = Unpack(changed))
                for (const auto& choice : read->question.choices) check(!std::holds_alternative<Player>(choice) || std::get<Player>(choice).index < 4, "no player but the four");
        }
    check(!Unpack({1, 2, 0, 0xFFFFFFFF}) && !Unpack({1, 2, 0, 0}) && !Unpack({}), "nonsense is refused");

    const std::vector<bool> all{true, true, true};
    check(Winner({1, 5, 2, 0}, all, 0) == 1, "most votes win");
    check(Winner({5, 5, 2, 0}, all, 0) == 0 && Winner({5, 5, 2, 0}, all, 1) == 1 && Winner({5, 5, 2, 0}, all, 2) == 0, "chance decides a tie");
    check(Winner({}, all, 2) == 2 && Winner({0, 0, 0, 9}, all, 0) == 0, "chance decides without votes, and only among the choices");
    check(Winner({5, 1, 0, 0}, {false, true, true}, 0) == 1, "a player who is out can't win");
    check(Winner({5, 1, 0, 0}, {false, false, false}, 0) == 0 && Winner({}, {}, 3) == 0, "there is always an answer");

    const auto logged = FromLog(R"({"frame":12,"event":"audience","question":3,"votes_1":1,"votes_2":0,"votes_3":65535,"votes_4":4,"changes":[{"player":1,"cash":[1,2]}]})");
    check(logged && logged->first == 3 && logged->second == Votes{1, 0, 65535, 4}, "a line of the log is read");
    for (const char* bad : {"", R"({"event":"audience"})", R"({"event":"audience","question":3,"votes_1":1,"votes_2":2})", R"({"event":"audience","question":3,"votes_1":1,"votes_2":2,"votes_3":99999,"votes_4":1})",
                            R"({"event":"audience","question":-3,"votes_1":1,"votes_2":2,"votes_3":9,"votes_4":1})", R"({"event":"land","question":3,"votes_1":1,"votes_2":2,"votes_3":9,"votes_4":1})"})
        check(!FromLog(bad), "a broken line is refused");
    std::puts(failures ? "audience vote: failed" : "audience vote: all passed");
    return failures != 0;
}
