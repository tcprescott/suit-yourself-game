// What the games of a room tell each other, in order and exactly once, also when connections break in between.
//
// Every message to all is numbered, and whoever sent it keeps it until everybody has said that they got it. When somebody
// comes back (Client::comeBack), each game says how far it got with each player, and the others send the rest again.
// A server that restarts can have passed a message on to one player and not to another, and this evens that out.
//
// When a player is gone for good, the host's copy counts: it says how many messages there were from them, and passes on
// what somebody lacks. Whoever got more than the host has to drop that.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>

#include "netplay/protocol.h"

namespace netplay {

class Delivery {
public:
    using Clock = std::chrono::steady_clock;
    // The first byte of the messages it makes. What it carries can begin with anything but kGone.
    static constexpr uint8_t kNumbered = 110;  // u32 number, the message
    static constexpr uint8_t kHave = 111;      // u8 whether to send the rest again, u32 the sender's next number, 4 u32: the next expected from each player
    static constexpr uint8_t kFor = 112;       // from the host: u8 a player who is gone, u32 number, what they had sent
    static constexpr uint8_t kGone = 113;      // carried, from the host: u8 player, u32 first number that it can pass on, u32 how many there were
    static bool owns(const Bytes& data) { return !data.empty() && data[0] >= kNumbered && data[0] <= kFor; }

    struct Arrived {
        uint8_t from = 0;
        Bytes message;
        uint32_t number = 0;   // of this message, or how many there were
        bool gone = false;     // Not a message: all that counts from this player has arrived, and nothing will follow.
        bool extra = false;    // With gone: some with that number or a higher one have arrived here, and don't count.
    };

    // In a new room. kEveryone for somebody who watches, who sends nothing.
    void begin(uint8_t self);
    void joined(uint8_t player);
    void left(uint8_t player);      // Between matches, when nobody needs what they said.
    void gone(uint8_t player);      // On the host, in a match. Everybody gets an Arrived for it, the host too.
    void matchStarts();             // Before the first message of the match.
    void cameBack();                // This player, or another one.

    void send(Bytes message);       // To everybody.
    // False for what no working game sends.
    bool receive(uint8_t from, const Bytes& data, Clock::time_point now = Clock::now());
    bool next(Arrived& out);
    // Sends what is due. Whoever watches doesn't need it. `out` returns false when there is no connection.
    void poll(const std::function<bool(uint8_t to, const Bytes&)>& out, Clock::time_point now = Clock::now());

    // How far this copy is with everybody, itself too, for somebody who starts to watch, and there.
    using Numbers = std::array<uint32_t, kMaxPlayers>;
    Numbers numbers() const;
    bool startAt(const Numbers& numbers);  // False when something between that and the first that came here is missing.
    // Whether something is known to be missing from somebody.
    bool lacks() const;
    size_t kept() const;            // Messages, for tests.

private:
    static constexpr uint32_t kUnknown = 0xFFFF'FFFF;
    struct Log {
        std::deque<Bytes> messages;
        uint32_t first = 0;         // The number of the first of them.
        size_t bytes = 0;
        uint32_t end() const { return first + static_cast<uint32_t>(messages.size()); }
        void add(Bytes message);
        void drop(uint32_t before);
    };
    struct Other {
        bool here = false, isGone = false, ended = false, gap = false;
        uint32_t next = kUnknown, since = kUnknown, end = 0;    // since: the first that this copy counts
        Numbers have{kUnknown, kUnknown, kUnknown, kUnknown};  // What they said.
        Log log;                                               // On the host: what they sent.
        Clock::time_point served;                              // When they last got something again.
    };
    struct Forward { uint8_t to, whose; uint32_t number; };

    bool accept(uint8_t from, uint32_t number, Bytes message);
    void settle(uint8_t player);
    void trim();

    uint8_t self_ = kEveryone;
    std::array<Other, kMaxPlayers> others_;
    Log log_;
    uint32_t cursor_ = 0, start_ = 0;  // The next to send, and where the match began.
    std::deque<Arrived> arrived_;
    std::deque<Forward> forwards_;
    bool tell_ = false, ask_ = false;
    Clock::time_point told_, asked_, polled_;
    double bytes_ = 0, count_ = 0;     // That may go out now.
};

}  // namespace netplay
