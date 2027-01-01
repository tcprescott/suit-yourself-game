// What the list of replays shows about a match log.
#include "fs_replay_about.h"

#include <cstdio>

namespace {
int g_failed = 0;
void Check(bool right, int line) {
    if (!right) std::printf("line %d\n", line), ++g_failed;
}
#define CHECK(what) Check(what, __LINE__)
} // namespace

int main() {
    const std::string first = R"({"frame":1,"event":"start","version":1,"time":1798796125,"board":3,"board_name":"Robbin' \"Hood\" Ruins","rules":"easy","target":18000,)"
                              R"("mods":[{"name":"a","hash":"b","on":true}],"players":["Ann","B\\o \"x\"","","Élan"],"squares":[{"name":"Bank"}],"standings":[{"player":1,"net_worth":1500}]})";
    const std::string end = R"(net_worth":7}]})" "\n"
                            R"({"frame":2,"event":"turn","turn":41,"player":4,"random":[1,2,3,4],"standings":[{"player":1,"net_worth":1}]})" "\n"
                            R"({"frame":3,"event":"turn","turn":42,"player":1,"random":[1,2,3,4],"standings":[{"player":1,"net_worth":1}]})" "\n"
                            R"({"frame":9,"event":"end","mode":5,"standings":[{"player":1,"level":1,"net_worth":18450},{"player":2,"net_worth":-20},{"player":3,"net_worth":0},{"player":4,"net_worth":9}]})" "\n";
    const Replay::About about = Replay::AboutLog(first, end);
    CHECK(about.board == "Robbin' \"Hood\" Ruins");
    CHECK(about.time == 1798796125 && about.easy && about.target == 18000 && about.turns == 42);
    CHECK(about.names == (std::array<std::string, 4>{"Ann", "B\\o \"x\"", "", "Élan"}));
    CHECK(about.worth == (std::array<int, 4>{18450, -20, 0, 9}));

    // Broken and cut logs give what they have, at every length.
    for (size_t length = 0; length < first.size(); ++length) Replay::AboutLog(std::string(first, 0, length), std::string(end, 0, length % end.size()));
    for (size_t from = 0; from < end.size(); ++from) Replay::AboutLog("", std::string(end, from));
    const Replay::About nothing = Replay::AboutLog("", "");
    CHECK(nothing.board.empty() && nothing.time == 0 && nothing.turns == 0 && nothing.names[3].empty());
    std::printf(g_failed == 0 ? "passed\n" : "failed\n");
    return g_failed == 0 ? 0 : 1;
}
