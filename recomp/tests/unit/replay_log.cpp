// What the match log keeps of an online match, when it is written, and how it is read again for a replay.
// With: recomp/runtime/src/hle/fs_shared_log.cpp recomp/runtime/src/hle/fs_recording.cpp recomp/runtime/src/hle/fs_audience_vote.cpp
#include <cstdio>
#include <sstream>
#include <string>

#include "fs_recording.h"

namespace {
int g_failed = 0;
#define CHECK(what) ((what) ? void() : (void)(++g_failed, std::printf("line %d: %s\n", __LINE__, #what)))

std::string Start(const std::string& more, bool othersPlay) {
    std::string settings(Replay::kMatchSettingsSize * 2, '0');
    if (othersPlay) settings[(4 + 3) * 2 + 1] = settings[(4 + 0x5C + 3) * 2 + 1] = '1';    // the first seat is used, and played elsewhere
    return R"({"frame":1,"event":"start","from_the_beginning":true)" + more + R"(,"trade_offers":1,"seed":[1,2,3,4],"settings":")" + settings + "\"}";
}

struct Log {
    std::string text = Start(",\"shared_draws\":true", true) + "\n";
    int frame = 1;
    SharedLog::Recorder recorder{[this](const std::string& json) { line(json); }};
    void line(const std::string& json) { text += "{\"frame\":" + std::to_string(frame) + "," + json + "}\n"; }
    void decides(int mode, int player) {
        char data[49];
        std::snprintf(data, sizeof data, "%04x00000a%02x%036d", static_cast<unsigned>(mode), static_cast<unsigned>(player), 0);
        ++frame;
        line("\"event\":\"decision\",\"player\":" + std::to_string(player + 1) + ",\"data\":\"" + data + "\",\"random\":[9,9,9,9]");
    }
    bool has(const std::string& what) const { return text.find(what) != std::string::npos; }
    Replay::Recording read(std::string* problem = nullptr) const {
        std::istringstream in(text);
        Replay::Recording out{};
        const std::string wrong = Replay::Read(in, out);
        if (problem != nullptr) *problem = wrong;
        else CHECK(wrong.empty());
        return out;
    }
};

void WhatCanBePlayed() {
    CHECK(Replay::WhyNot(Start("", false)).empty());                               // on one computer
    CHECK(!Replay::WhyNot(Start("", true)).empty());                               // online, before the log kept the draws
    CHECK(Replay::WhyNot(Start(",\"shared_draws\":true", true)).empty());
    CHECK(!Replay::WhyNot(Start(",\"shared_draws\":false", false)).empty());       // the replay of one
}

void HeldBackUntilItTellsNothing() {
    Log log;
    log.recorder.random(1, 26, {11, 12, 13, 14});
    CHECK(!log.has("shared_random"));
    log.recorder.random(2, SharedLog::kAfterDecision, {21, 22, 23, 24});
    CHECK(log.has("[11,12,13,14]") && !log.has("[21,22,23,24]"));
    log.recorder.random(2, SharedLog::kAfterDecision, {31, 32, 33, 34});    // a die's own draw came after it
    log.recorder.end();
    CHECK(!log.has("[21,22,23,24]") && log.has("[31,32,33,34]"));

    SharedLog::Hash layout{}, choice{};
    layout[0] = 0xAB;
    choice[31] = 0xCD;
    log.recorder.arcadeOpens(layout);
    log.recorder.arcadeChoice(choice);
    CHECK(!log.has("shared_arcade"));
    log.recorder.arcadeEnds();
    log.recorder.arcadeEnds();
    log.recorder.card(128);
    log.recorder.bid(2, 450);
    log.recorder.bid(SharedLog::kAuctionOver, 0);
    log.decides(3, 0);

    const auto read = log.read();
    CHECK(read.shared->random.size() == 2);
    CHECK((read.shared->random.at({1, 26}) == SharedLog::RandomState{11, 12, 13, 14}));
    CHECK((read.shared->random.at({2, SharedLog::kAfterDecision}) == SharedLog::RandomState{31, 32, 33, 34}));
    CHECK(read.shared->arcades.size() == 1 && read.shared->arcades[0].layout == layout && read.shared->arcades[0].choice == choice);
    CHECK(read.shared->cards == std::vector<uint8_t>{128});
    CHECK(read.shared->bids.size() == 2 && read.shared->bids[0].bidder == 2 && read.shared->bids[0].price == 450);
    CHECK(read.shared->bids[1].bidder == SharedLog::kAuctionOver);
}

void ATurnThatIsPlayedAgain() {
    Log log;
    log.recorder.turn(0);
    log.decides(3, 0);
    log.recorder.random(1, SharedLog::kAfterDecision, {1, 1, 1, 1});
    log.recorder.card(5);
    log.recorder.turn(1);
    for (int i = 0; i < 2; ++i) {
        log.decides(3, 1);
        log.recorder.random(2, SharedLog::kAfterDecision, {2, 2, 2, 2});
        log.decides(4, 1);
        log.recorder.random(3, SharedLog::kAfterDecision, {3, 3, 3, 3});
        log.recorder.card(7);
        log.line(R"("event":"audience","question":1,"votes_1":)" + std::to_string(i) + R"(,"votes_2":0,"votes_3":0,"votes_4":0)");
        if (i == 0) log.line("\"event\":\"concede\",\"player\":2");
        if (i == 0) log.recorder.back(1);
        // The same numbers come again, so those of the last decision aren't shown for it.
        if (i == 0) CHECK(!log.has("[3,3,3,3]"));
    }
    log.recorder.end();
    const auto read = log.read();
    CHECK(read.decisions.size() == 3 && Replay::Mode(read.decisions[2]) == 4);
    CHECK((read.shared->cards == std::vector<uint8_t>{5, 7}));
    CHECK(read.shared->random.size() == 3);
    CHECK(read.audience.size() == 1 && read.audience[0].first == 1 && read.audience[0].second[0] == 1);
    CHECK(read.conceded.size() == 1 && read.conceded[0].first == 1 && read.conceded[0].second == 1);

    // A turn that this log never had, after the connection was gone: the replay ends before it.
    log.recorder.back(40);
    log.decides(3, 2);
    CHECK(log.read().decisions.size() == 3);
}

void WhatCannotBeRight() {
    Log log;
    log.decides(3, 0);
    for (const char* line : {R"("event":"shared_card","card":0)", R"("event":"shared_card","card":300)", R"("event":"shared_card")",
                             R"("event":"shared_bid","bidder":3,"price":1)", R"("event":"shared_bid","bidder":0,"price":-5)",
                             R"("event":"shared_arcade","layout":"12")", R"("event":"shared_random","decisions":-1,"mode":1,"random":[1,2,3,4])",
                             R"("event":"shared_random","decisions":1,"mode":1,"random":[1,2])"})
        log.line(line);
    const auto read = log.read();
    CHECK(read.shared->cards.empty() && read.shared->bids.empty() && read.shared->arcades.empty() && read.shared->random.empty());
    std::string problem;
    Log{}.read(&problem);
    CHECK(!problem.empty());    // no decisions
}
} // namespace

int main() {
    WhatCanBePlayed();
    HeldBackUntilItTellsNothing();
    ATurnThatIsPlayedAgain();
    WhatCannotBeRight();
    return g_failed == 0 ? 0 : 1;
}
