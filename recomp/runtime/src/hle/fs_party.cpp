// Party mode; see fs_party.h. The phones are strangers' when someone streams a match, so a phone can only press the
// buttons of its own controller and pick from the choices offered to it. Everything else it says is ignored.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include "abi_bridge.h"
#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_match_log.h"
#include "fs_online.h"
#include "fs_online_match.h"
#include "fs_online_timer.h"
#include "fs_party.h"
#include "fs_party_join.h"
#include "fs_party_setup.h"
#include "fs_player_list.h"
#include "fs_privacy.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "netplay/client.h"
#include "party/message.h"
#include "party/name.h"
#include "runtime_log.h"

namespace FsParty {
namespace {

using party::quote;

constexpr int kSeats = 4;
constexpr uint32_t kHumanInput = 0x80453C18;    // vtable of Game::GameInputHuman
constexpr uint32_t kProgress = 0x80817708;      // Game::GameProgress::Get()
constexpr int kAwayFrames = 60 * 20;            // then another phone may take the seat

// ---- phones and seats ----

struct Seat {
    std::u16string name;      // typed on the phone and checked; empty: called like the character
    std::string key;          // a secret of the page that holds it; empty: free
    int phone = -1;           // the relay's number for it, or -1 while it is away
    uint32_t lost = 0;        // the frame in which it went
    std::deque<uint32_t> taps;
    int hold = 0;             // frames left of the tap being pressed, then of the gap after it
    std::string told;         // the last "me" it got
    std::string shown;        // the last "setup" it got
    std::string clock;        // the last "clock" it got
    int character = -1;       // chosen on the phone; -1: any
    size_t pictures = 0;      // how many of the pictures it got
    size_t boards = 0;        // how many of the messages with custom boards it got
    int boardsVersion = 0;    // of which list
};

struct Choice {
    std::string label, detail;
    bool on = true;
    std::string art;    // the name of a picture, see ArtOfSquare
    int who = -1;       // the player who has it already
};

// What a phone is asked.
struct Ask {
    int id = 0;               // 0: nothing is asked
    uint32_t screen = 0;      // which kind, by its procVirtualKey
    int mode = -1;
    std::string body;
    size_t choices = 0;
    uint32_t seen = 0;        // the last frame in which the screen still waited
    uint32_t fresh = 0;       // the frame since which it reads like this; 0 once the phone shows it
    uint32_t answered = 0;    // the frame in which the answer was given; 0: not yet
    int pick = -1, amount = 0;
};

// Screens without choices of their own; see Answer.
struct Unknown {
    uint32_t since = 0, frame = 0;
    uint32_t known = 0;    // the last frame in which a screen with choices waited
};

constexpr size_t kNameRoom = 17;    // letters, in the game's memory

// The room that the phones join. The game can stand still for a minute while it loads, and the relay would take it for
// gone, so a thread of its own keeps the connection alive. The game takes the messages when it is ready for them.
class Connection {
public:
    // With the key and the code of an earlier room, it comes back to that one; see "A host that comes back" in
    // libs/netplay/docs/PROTOCOL.md.
    Connection(const std::string& server, const std::string& key, const std::string& code)
        : client_(Settings()), fits_(client_.create(server, "Party", FsOnline::Build(), 2, key, code)) {
        poller_ = std::thread([this] {
            std::unique_lock lock(lock_);
            while (!stopped_.wait_for(lock, std::chrono::milliseconds(100), [this] { return stop_; })) {
                send();
                client_.poll();
            }
        });
    }
    ~Connection() {
        {
            const std::lock_guard lock(lock_);
            stop_ = true;
        }
        stopped_.notify_all();
        poller_.join();
    }
    bool fits() const { return fits_; }    // whether the server's address can be right
    std::string code() {                   // empty: not connected
        const std::lock_guard lock(lock_);
        return client_.inRoom() ? client_.roomCode() : std::string();
    }
    bool next(netplay::Event& event) {
        const std::lock_guard lock(lock_);
        client_.poll();
        return client_.nextEvent(event);
    }
    // The relay closes a room whose game sends more than 100 messages a second, and phones can cause messages. So what
    // is too much waits here, in its order, and who sends things that can wait asks busy() first.
    void tell(int phone, std::string text) {
        const std::lock_guard lock(lock_);
        if (waiting_.size() < 400) waiting_.emplace_back(phone, std::move(text));
        send();
    }
    // `spare` is how many messages must still be possible at once.
    bool busy(double spare) {
        const std::lock_guard lock(lock_);
        send();
        return !waiting_.empty() || messages_ < spare;
    }
    void remove(uint8_t player) {
        const std::lock_guard lock(lock_);
        client_.removePlayer(player);
    }

private:
    // Phones wait meanwhile, so a dead connection should be noticed soon. The relay answers pings without any cost.
    static netplay::ClientConfig Settings() {
        netplay::ClientConfig settings = FsOnline::ClientSettings();
        settings.pingEveryMs = 5'000;
        settings.silenceTimeoutMs = 15'000;
        return settings;
    }
    void send() {
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - counted_).count();
        counted_ = now;
        messages_ = std::min(messages_ + seconds * 60, 120.0);
        bytes_ = std::min(bytes_ + seconds * 150'000, 300'000.0);
        for (; !waiting_.empty() && messages_ >= 1 && bytes_ > 0; waiting_.pop_front()) {
            const auto& [phone, text] = waiting_.front();
            client_.sendToPhone(static_cast<uint8_t>(phone), text);
            messages_ -= 1;
            bytes_ -= static_cast<double>(text.size());
        }
    }

    std::mutex lock_;
    std::deque<std::pair<int, std::string>> waiting_;
    std::chrono::steady_clock::time_point counted_ = std::chrono::steady_clock::now();
    double messages_ = 60, bytes_ = 150'000;    // that may still go out now
    std::condition_variable stopped_;
    netplay::Client client_;
    bool fits_ = false, stop_ = false;
    std::thread poller_;
};

std::unique_ptr<Connection> g_room;    // while party mode is on
std::string g_problem;
uint32_t g_retry = 0;             // the frame in which to connect again; 0: not needed
int g_tries = 0;                  // since the connection was lost
std::string g_key, g_code;        // the secret that gives this game its room back, and that room
std::set<int> g_phones;           // everyone who is connected, with a seat or without
std::set<int> g_seatsDue;         // the phones that shall hear about the seats
std::map<int, int> g_sits;        // how often each of them took a seat
bool g_newPhones = true;          // whether a phone that had no seat yet can take one
std::array<Seat, kSeats> g_seats;
std::array<Unknown, kSeats> g_unknown;
std::array<Ask, kSeats> g_asks;    // in an auction everybody is asked at once
int g_lastId = 0;
uint32_t g_frame = 1;
int g_waitingFor = -1;            // the controller the match waited for in the last frame
uint32_t g_waitingSince = 0;

// What the game's own menu says, noted as it is filled in.
struct {
    uint32_t menu = 0;
    int opened = 0;
    std::string title, text;
    std::array<std::string, 10> lines;
} g_menu;

// The way to the stop that was picked.
struct {
    std::vector<int> squares;    // from the one the player stands on
    size_t at = 0;
    bool active = false;
} g_way;
uint32_t g_arrived = 0;    // the frame of the last step of a way, to answer "Stop here?"

// Screens that wait at the same time as the one with the OK button: an amount and the list of districts.
struct Part {
    uint32_t screen = 0, frame = 0;
} g_number, g_districts;

// An answer that takes the game a few frames: first it goes to the item, then it presses OK.
struct {
    uint32_t screen = 0;    // 0: none
    int seat = -1, value = 0;
    uint32_t until = 0;
} g_doing;

// "Roll" in the turn's menu on a phone also throws the die, after a short look at it.
struct {
    int seat = -1;
    uint32_t chosen = 0, seen = 0;    // frames; seen is when the die was there first
} g_roll;
constexpr uint32_t kLookAtDie = 20;

// The last thing that was said, for screens that only wait for OK.
std::string g_said;

int ReadInt(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }

Seat* SeatOf(int phone) {
    const auto found = std::ranges::find(g_seats, phone, &Seat::phone);
    return phone >= 0 && found != g_seats.end() ? &*found : nullptr;
}

void Tell(int phone, const std::string& text) {
    if (g_room && phone >= 0) g_room->tell(phone, text);
}

// 0x84 bytes for each player: the name in UTF-16 at 4, who plays at 0x54 (1: the computer), the controller at 0x60.
uint32_t PlayerInfo(int player) {
    const uint32_t settings = Memory::Read32(0x8081727Cu);
    return settings == 0 ? 0 : settings + 0x218u + static_cast<uint32_t>(player) * 0x84u;
}

bool InMatch() {
    const uint32_t progress = Memory::Read32(kProgress);
    return progress != 0 && ReadInt(progress + 0x38) >= 0 && ReadInt(FsGuest::kPlaceNum) > 0;
}

int PlayerOf(int seat) {
    if (!InMatch()) return -1;
    for (int player = 0; player < 4; ++player) {
        const uint32_t info = PlayerInfo(player);
        if (info != 0 && ReadInt(info + 0x54) != 1 && ReadInt(info + 0x60) == seat) return player;
    }
    return -1;
}

std::string Utf8(const std::u16string& text) {
    std::string out;
    for (const char16_t c : text) {    // names have nothing above U+07FF
        if (c < 0x80) out += static_cast<char>(c);
        else (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

std::u16string ShownName(int player) {
    std::u16string name;
    for (uint32_t at = PlayerInfo(player) + 4; name.size() < kNameRoom; at += 2) {
        const uint16_t c = Memory::Read16(at);
        if (c == 0) break;
        name += static_cast<char16_t>(c);
    }
    return name;
}

// The game keeps each player's name with the match's settings, and reads it there whenever it shows it. Choosing a
// character writes that character's name over it, so it is put back whenever it differs.
void WriteNames(CpuContext* ctx) {
    if (InMatch() && !FsPartyJoin::WithFriends()) return;    // somebody plays alone while a room is open
    for (int i = 0; i < kSeats; ++i) {
        const std::u16string& name = g_seats[i].name;
        const int player = name.empty() ? -1 : PlayerOf(i);
        if (player < 0) continue;
        bool twice = false;    // another player's character may be called the same
        for (int other = 0; other < 4; ++other) twice |= other != player && party::sameName(ShownName(other), name);
        if (twice || ShownName(player) == name) continue;
        const uint32_t at = PlayerInfo(player) + 4;
        if (Memory::Read16(at) == 0) continue;    // no character yet
        for (size_t c = 0; c <= name.size(); ++c) Memory::Write16(at + static_cast<uint32_t>(c) * 2, c < name.size() ? name[c] : 0);
        FsPlayerList::Rename(ctx, player, Utf8(name));
    }
}

// Whether a phone can take it. During a match that is only a person's.
bool IsFree(int i) {
    const Seat& seat = g_seats[static_cast<size_t>(i)];
    return !FsPartyJoin::Holds(i) && (!InMatch() || PlayerOf(i) >= 0) && (seat.key.empty() || (seat.phone < 0 && g_frame - seat.lost > kAwayFrames));
}

void SendSeats(int phone) {
    std::string out = "{\"t\":\"seats\",\"seats\":[";
    for (int i = 0; i < kSeats; ++i) {
        const Seat& seat = g_seats[i];
        const bool free = g_newPhones && IsFree(i);
        const int player = PlayerOf(i);
        out += (i ? "," : "") + std::string("{\"seat\":") + std::to_string(i + 1) + ",\"free\":" + (free ? "true" : "false") +
               ",\"name\":" + quote(!seat.name.empty() ? Utf8(seat.name) : player < 0 ? "" : MatchLog::PlayerName(player)) + '}';
    }
    Tell(phone, out + "],\"shut\":" + (g_newPhones ? "0}" : "1}"));
}

// About once a second at most, however often the seats change.
void TellSeats(int phone) { if (phone >= 0) g_seatsDue.insert(phone); }
void SendDueSeats() {
    static auto last = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (g_seatsDue.empty() || now - last < std::chrono::seconds(1)) return;
    last = now;
    for (const int phone : std::exchange(g_seatsDue, {})) if (g_phones.contains(phone) && SeatOf(phone) == nullptr) SendSeats(phone);
}

void TellAllSeats() {
    for (const int phone : g_phones)
        if (SeatOf(phone) == nullptr) TellSeats(phone);
}

void Sit(int phone, const party::Message& message) {
    const int wanted = message.number("seat") - 1;
    const std::string key = message.text("key");
    if (key.size() < 16 || key.size() > 64 || SeatOf(phone) != nullptr || g_sits[phone] >= 10) return;
    // The page checks the name too, but anyone can send anything. Without a name the player is called like the character.
    const party::Name name = party::checkName(message.text("name"));
    const bool taken = !name.text.empty() && std::ranges::any_of(g_seats, [&](const Seat& seat) { return seat.key != key && party::sameName(seat.name, name.text); });
    const bool known = std::ranges::find(g_seats, key, &Seat::key) != g_seats.end();
    if (!known && !g_newPhones) return TellSeats(phone);
    if (!known && (taken || name.problem == party::NameProblem::Long || name.problem == party::NameProblem::Letter))
        return Tell(phone, taken ? "{\"t\":\"name\",\"problem\":\"taken\"}" : "{\"t\":\"name\",\"problem\":\"wrong\"}");
    // A page that comes back gets its seat again, whatever it asks for. The old connection may not have ended yet.
    for (int i = 0; i < kSeats; ++i) {
        Seat& seat = g_seats[i];
        const bool back = seat.key == key;
        if (!back && !(i == wanted && IsFree(i) && std::ranges::find(g_seats, key, &Seat::key) == g_seats.end())) continue;
        if (seat.phone >= 0) Tell(seat.phone, "{\"t\":\"gone\"}");    // the page is open twice
        ++g_sits[phone];
        const int character = back ? seat.character : -1;
        seat = {.name = taken || name.text.empty() ? seat.name : name.text};
        seat.key = key;
        seat.phone = phone;
        seat.character = character;
        if (message.number("art") == 1) seat.pictures = Art().size();    // a page that only lost its connection has them still
        Tell(phone, "{\"t\":\"seated\",\"seat\":" + std::to_string(i + 1) + '}');
        g_asks[static_cast<size_t>(i)] = {};    // asked again, as the new page doesn't know
        RT_LOG(RT_TAG_RUNTIME) << "Party mode: a phone plays with controller " << i + 1 << std::endl;
        TellAllSeats();
        return;
    }
    TellSeats(phone);
}

// Who sets up the match: the first player with a phone.
int Lead() {
    const auto found = std::ranges::find_if(g_seats, [](const Seat& seat) { return seat.phone >= 0; });
    return found == g_seats.end() ? -1 : static_cast<int>(found - g_seats.begin());
}

FsPartySetup::Players SetupPlayers() {
    FsPartySetup::Players players;
    const std::array<bool, kSeats> here = FsPartyJoin::Here();
    for (size_t i = 0; i < players.size(); ++i) {
        const Seat& seat = g_seats[i];
        players[i] = {(!seat.key.empty() && seat.phone >= 0) || here[i], Utf8(seat.name), seat.character};
    }
    return players;
}

void Heard(int phone, const std::string& text) {
    const auto message = party::readMessage(text);
    if (!message) return;
    const std::string kind = message->text("t");
    if (kind == "sit") return Sit(phone, *message);
    Seat* seat = SeatOf(phone);
    if (seat == nullptr) return;
    const int number = static_cast<int>(seat - g_seats.data());
    // The page shows that the game got a tap, and connects again when this doesn't come.
    if (const int n = message->number("n"); n >= 0) Tell(phone, "{\"t\":\"got\",\"n\":" + std::to_string(n) + '}');
    if (kind == "pick") {
        // Only the choice this player is being asked about now, once.
        const int pick = message->number("pick");
        Ask& ask = g_asks[static_cast<size_t>(number)];
        if (ask.id != 0 && message->number("id") == ask.id && ask.answered == 0 && ask.pick < 0 && pick >= 0 && static_cast<size_t>(pick) < ask.choices) {
            ask.pick = pick;
            ask.amount = message->number("amount", 0);
        }
    } else if (kind == "tap") {
        if (InMatch() && g_waitingFor >= 0 && g_waitingFor != number) return;    // somebody else is playing
        static constexpr std::array<std::pair<const char*, uint32_t>, 10> kButtons = {{{"up", 0x8}, {"down", 0x4}, {"left", 0x1}, {"right", 0x2},
            {"a", FsInput::kA}, {"b", FsInput::kB}, {"1", FsInput::kOne}, {"2", FsInput::kTwo}, {"plus", FsInput::kPlus}, {"minus", FsInput::kMinus}}};
        const std::string name = message->text("k");
        for (const auto& [known, button] : kButtons)
            if (name == known && seat->taps.size() < 4) seat->taps.push_back(button);
        // With friends / Play alone wants two at once.
        if (name == "friends" && seat->taps.size() < 4) seat->taps.push_back(FsInput::kOne | FsInput::kB);
    } else if (kind == "set") {
        const std::string what = message->text("what");
        const int value = message->number("value");
        seat->shown.clear();    // the page shows the choice already, so it must hear when it wasn't taken
        const bool taken = value >= 0 && std::ranges::any_of(g_seats, [&](const Seat& other) { return &other != seat && other.character == value; });
        if (what != "character") {
            if (number == Lead()) FsPartySetup::Set(what, value);
        } else if (!taken && (value == -1 || FsPartySetup::Playable(value))) {
            seat->character = value;
        }
    } else if (kind == "begin" && number == Lead()) {
        seat->shown.clear();
        FsPartySetup::Begin();
    } else if (kind == "start" && number == Lead()) {
        FsPartySetup::Start();
    } else if (kind == "leave") {
        const Seat old = std::exchange(*seat, {});
        TellSeats(old.phone);
        TellAllSeats();
    }
}

// ---- what a player owns ----

// The color a player has in this match, as #rrggbb. fs_results_page.cpp reads it the same way.
std::string ColorOf(int player) {
    const uint32_t info = PlayerInfo(player);
    const uint32_t color = info == 0 ? 0 : Memory::Read32(info + 0x6C);
    char text[8];
    std::snprintf(text, sizeof text, "#%06x", Memory::Read32(0x80417720u + 72 + (color < 16 ? color : 0) * 4) >> 8);
    return text;
}

std::string Mine(int player) {
    const uint32_t at = FsGuest::kPlayers + static_cast<uint32_t>(player) * FsGuest::kPlayerSize;
    const int current = ReadInt(FsGuest::kCurrentPlayer);
    std::string out = "{\"t\":\"me\",\"name\":" + quote(MatchLog::PlayerName(player)) + ",\"turn\":" + quote(MatchLog::PlayerName(current)) +
                      ",\"mine\":" + (current == player ? "true" : "false");
    const auto add = [&](const char* name, int value) { out += std::string(",\"") + name + "\":" + std::to_string(value); };
    add("player", player + 1);
    if (const uint32_t info = PlayerInfo(player); info != 0) add("character", Memory::Read8(info + 0x40));
    add("cash", ReadInt(at + 0x408));
    add("worth", ReadInt(at + 0x4B0));
    add("target", ReadInt(FsGuest::kBoard + 0x540C));
    add("level", ReadInt(at + 0x400) + 1);
    out += ",\"suits\":[";
    for (uint32_t i = 0; i < 5; ++i) out += (i ? "," : "") + std::to_string(Memory::Read8(at + 0x444 + i));
    out += "],\"shops\":[";
    const int squares = std::clamp(ReadInt(FsGuest::kPlaceNum), 0, static_cast<int>(FsGuest::kPlaceCount));
    const uint32_t districts = FsGuest::kBoard + 0x2A00;
    bool first = true;
    for (int i = 0; i < squares; ++i) {
        const uint32_t place = FsGuest::kPlaces + static_cast<uint32_t>(i) * FsGuest::kPlaceSize;
        if (ReadInt(place + 0x20) != player) continue;
        out += std::string(first ? "" : ",") + "{\"name\":" + quote(MatchLog::NameOfSquare(i)) + ",\"value\":" + std::to_string(ReadInt(place + 0x2C)) +
               ",\"price\":" + std::to_string(ReadInt(place + 0x40)) + ",\"district\":" + std::to_string(static_cast<int8_t>(Memory::Read8(place + 0x18))) + '}';
        first = false;
    }
    out += "],\"stocks\":[";
    first = true;
    for (int d = 0; d < std::clamp(ReadInt(FsGuest::kBoard + 0x5420), 0, 12); ++d) {
        const int count = ReadInt(at + 0x414 + static_cast<uint32_t>(d) * 4);
        if (count == 0) continue;
        out += std::string(first ? "" : ",") + "{\"district\":" + std::to_string(d) + ",\"name\":" + quote(MatchLog::NameOfDistrict(d)) +
               ",\"count\":" + std::to_string(count) + ",\"price\":" + std::to_string(ReadInt(districts + static_cast<uint32_t>(d) * 0x78 + 0x68)) + '}';
        first = false;
    }
    return out + "]}";
}

// ---- the choices of each screen ----

// One of the game's std::strings, without its marks.
std::string GameText(uint32_t at) {
    const uint32_t head = Memory::Read32(at);
    const bool heap = head >> 31 != 0;
    const uint32_t size = heap ? Memory::Read32(at + 4) : head >> 24;
    const uint32_t from = heap ? Memory::Read32(at + 8) : at + 1;
    std::string out;
    bool mark = false;
    // Marks look like <n> or {{X}}, and the sign for gold is drawn in place of a letter.
    const auto says = [&](uint32_t i, std::string_view what) {
        for (uint32_t k = 0; k < what.size(); ++k)
            if (i + k >= size || static_cast<char>(Memory::Read8(from + i + k)) != what[k]) return false;
        return true;
    };
    for (uint32_t i = 0; i < std::min(size, 1000u); ++i) {
        const char c = static_cast<char>(Memory::Read8(from + i));
        if (says(i, "{{")) {
            while (i + 1 < size && !says(i, "}}")) ++i;
            ++i;
            continue;
        }
        if (says(i, "\xE3\x81\x85")) {
            out += 'g';
            i += 2;
            continue;
        }
        // The six sides of a die are drawn in place of the letters from U+3046 on.
        if (says(i, "\xE3\x81") && i + 2 < size && Memory::Read8(from + i + 2) >= 0x86 && Memory::Read8(from + i + 2) <= 0x8B) {
            out += static_cast<char>('1' + Memory::Read8(from + i + 2) - 0x86);
            i += 2;
            continue;
        }
        if (c == '<') {
            mark = true;
            if (Memory::Read8(from + i + 1) == 'n' && Memory::Read8(from + i + 2) == '>') out += ' ';
        } else if (c == '>' && mark) {
            mark = false;
        } else if (!mark) {
            out += c == '\n' ? ' ' : c;
        }
    }
    return out;
}

struct Offer {
    std::string kind, title, text;
    std::vector<Choice> choices;
    std::string more;    // further fields
};

std::string Body(const Offer& offer) {
    std::string out = ",\"kind\":" + quote(offer.kind) + ",\"title\":" + quote(offer.title) + ",\"text\":" + quote(offer.text) + offer.more + ",\"choices\":[";
    for (const Choice& c : offer.choices)
        out += (&c == offer.choices.data() ? "" : ",") + std::string("{\"label\":") + quote(c.label) + ",\"detail\":" + quote(c.detail) + ",\"on\":" + (c.on ? "true" : "false") + (c.art.empty() ? "" : ",\"art\":" + quote(c.art)) + (c.who < 0 ? "" : ",\"who\":" + std::to_string(c.who)) + '}';
    return out + "]}";
}

void Ok(CpuContext* ctx, uint32_t ui, int value) { FsGuest::Call(ctx, 0x80096F10, {ui, static_cast<uint32_t>(value)}); }        // SetProcOK
void Cancel(CpuContext* ctx, uint32_t ui, int value) { FsGuest::Call(ctx, 0x80096F90, {ui, static_cast<uint32_t>(value)}); }    // SetProcCancelKey

// Squares that lead on without taking a step off the die: lifts, cannons and the like.
bool IsPath(int square) {
    const uint8_t type = Memory::Read8(FsGuest::kPlaces + static_cast<uint32_t>(square) * FsGuest::kPlaceSize + FsGuest::kPlaceType);
    return type == 0x22 || (type >= 0x1C && type <= 0x1F);
}
constexpr uint8_t kLift = 0x20;    // where one starts
uint8_t TypeOf(int square) { return Memory::Read8(FsGuest::kPlaces + static_cast<uint32_t>(square) * FsGuest::kPlaceSize + FsGuest::kPlaceType); }

// The bank and the suits count even when a player only passes them.
bool CountsOnTheWay(int square) {
    const uint8_t type = TypeOf(square);
    return type >= 1 && type <= 10;
}

struct Stop {
    std::vector<int> squares;
    std::set<int> passed;
};

struct Stops {
    int here = -1, last = -1, steps = -1;
    std::vector<Stop> list;
} g_stops;

void FindStops(CpuContext* ctx, int here, int last, int steps) {
    if (g_stops.here == here && g_stops.last == last && g_stops.steps == steps) return;
    g_stops = {here, last, steps, {}};
    const FsGuest::Stack stack(ctx, 0x20);
    std::vector<int> way{here};
    int looked = 0;
    const std::function<void(int, int, int)> go = [&](int square, int from, int left) {
        if (left == 0 ? !IsPath(square) : TypeOf(square) == kLift && way.size() > 1) {    // a lift ends the walk
            Stop stop{way, {}};
            for (size_t i = 1; i + 1 < way.size(); ++i)
                if (CountsOnTheWay(way[i])) stop.passed.insert(way[i]);
            // Two ways to the same place differ only by what they pass. Keep the shorter list of steps of equal ones.
            for (const Stop& other : g_stops.list)
                if (other.squares.back() == square && std::ranges::includes(other.passed, stop.passed)) return;
            std::erase_if(g_stops.list, [&](const Stop& other) { return other.squares.back() == square && std::ranges::includes(stop.passed, other.passed); });
            g_stops.list.push_back(std::move(stop));
            return;
        }
        if (++looked > 4000 || way.size() > 40) return;
        const uint32_t out = stack.at(0);
        const int count = static_cast<int>(FsGuest::Call(ctx, 0x8008FF50,    // Gm_Place::GetNextPlace
            {FsGuest::kPlaces + static_cast<uint32_t>(square) * FsGuest::kPlaceSize, out, static_cast<uint32_t>(from), 0}));
        std::array<int, 4> next{};
        for (int i = 0; i < std::clamp(count, 0, 4); ++i) next[i] = ReadInt(out + static_cast<uint32_t>(i) * 4);
        for (int i = 0; i < std::clamp(count, 0, 4); ++i) {
            if (next[i] < 0 || next[i] >= static_cast<int>(FsGuest::kPlaceCount)) continue;
            const int cost = IsPath(next[i]) ? 0 : 1;
            if (cost > left) continue;
            way.push_back(next[i]);
            go(next[i], square, left - cost);
            way.pop_back();
        }
    };
    go(here, last, steps);
}

std::string Describe(int square, int player) {
    const uint32_t place = FsGuest::kPlaces + static_cast<uint32_t>(square) * FsGuest::kPlaceSize;
    if (TypeOf(square) == kLift) return "Ride to another part of the board";
    if (!FsGuest::IsShop(TypeOf(square))) return {};
    const int owner = ReadInt(place + 0x20);
    if (owner < 0) return "For sale, " + std::to_string(ReadInt(place + 0x2C)) + "g";
    if (owner == player) return "Your shop";
    return "Pay " + std::to_string(ReadInt(place + 0x40)) + "g to " + MatchLog::PlayerName(owner);
}

constexpr uint32_t kMenuWindow = 0x801EBC6C, kWalk = 0x8018F280, kDice = 0x800EB068, kOkOnly = 0x800972BC, kOkCancel = 0x8009734C,
                   kMessage = 0x8018A32C, kDialog = 0x801F1014, kStock = 0x80115208, kDeal = 0x80131A30, kNumber = 0x80104C10, kDistricts = 0x80111ADC,
                   kMap = 0x800E88BC, kCards = 0x800D4D80, kMembers = 0x8015E554, kBuild = 0x8015C55C, kBid = 0x8012EDE8, kStatus = 0x8011F394, kNothing = 0x80097298,
                   kStandings = 0x801DEF54, kTotals = 0x801DC1A0, kGoal = 0x801E4B28, kAssets = 0x801DA0AC, kPrizes = 0x801D8330, kAreaSlot = 0x8017EC70, kPositions = 0x80160090,
                   kArcadeOk = 0x800C9C84, kBlocks = 0x800F3DFC, kSlimes = 0x80152370, kDarts = 0x8013E17C;
// In these two the game takes the commands of the arcade games, see Game::GameInputHuman::getInputProc.
bool IsArcade(int mode) { return mode == 0x7B || mode == 0x7C; }
constexpr int kTurnMenu = 4, kStopHere = 9;    // Game::EN_PROGRESS_MODE while the game asks "Stop here?"

bool IsOpen(const Part& part) { return part.screen != 0 && g_frame - part.frame <= 2; }

// What may be typed. The stockbroker's own limit is only in the words: "You can buy up to 99 stocks."
std::pair<int, int> Limits() {
    const int least = std::max(ReadInt(g_number.screen + 0x64), 0);
    int most = std::max(ReadInt(g_number.screen + 0x60), least);
    constexpr std::string_view kUpTo = "up to ";
    if (const size_t at = g_menu.text.find(kUpTo); at != std::string::npos) {
        int limit = 0;
        for (size_t i = at + kUpTo.size(); i < g_menu.text.size() && limit < 10'000'000; ++i) {
            if (g_menu.text[i] >= '0' && g_menu.text[i] <= '9') limit = limit * 10 + (g_menu.text[i] - '0');
            else if (g_menu.text[i] != ',') break;
        }
        if (limit > 0) most = std::clamp(limit, least, most);
    }
    return {least, most};
}

int NumberIn(uint32_t screen) {
    int value = 0;
    for (int i = std::clamp(ReadInt(screen + 0x5C), 0, 8); i-- > 0;) value = value * 10 + Memory::Read8(screen + 0x68 + static_cast<uint32_t>(i));
    return value;
}

// The squares that the player may choose on the board, and whether that is a choice at all.
std::vector<int> SquaresToPick(CpuContext* ctx, uint32_t ui, bool& looking) {
    const uint32_t proc = Memory::Read32(ui + 0x40), map = Memory::Read32(Memory::Read32(kProgress) + 0x284);
    std::vector<int> squares;
    int all = 0;
    for (int i = 0; i < std::clamp(ReadInt(FsGuest::kPlaceNum), 0, static_cast<int>(FsGuest::kPlaceCount)); ++i) {
        const uint8_t type = TypeOf(i);
        if (type >= 0x1C && type <= 0x22) continue;    // paths
        ++all;
        const uint32_t tile = FsGuest::Call(ctx, 0x8007C598, {map, static_cast<uint32_t>(i)});                       // GameTileMap::GetTile
        if (tile != 0 && FsGuest::Call(ctx, 0x800E8D78, {proc, tile, 0}) != 0) squares.push_back(i);                // checkPlaceFlag
    }
    looking = squares.empty() || static_cast<int>(squares.size()) == all;
    return squares;
}

// What a screen offers. Kind "buttons" when only the buttons of a controller fit it.
Offer OfferOf(CpuContext* ctx, uint32_t ui, uint32_t screen) {
    const uint32_t owner = Memory::Read32(ui + 0x40);
    const Offer buttons{"buttons", {}, {}, {}, {}};
    const int player = ReadInt(FsGuest::kCurrentPlayer);
    switch (screen) {
    case kMenuWindow: {
        if (owner != g_menu.menu) return buttons;
        Offer offer{"menu", g_menu.title, g_menu.text, {}, {}};
        // On the big screen the shop is beside the question.
        constexpr std::string_view kBuyThis = "Buy this shop";
        const uint32_t progress = Memory::Read32(kProgress), piece = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
        const uint32_t tile = piece == 0 ? 0 : Memory::Read32(piece + 0x188);
        if (const int here = tile == 0 ? -1 : ReadInt(tile + 0x70); offer.text.starts_with(kBuyThis) && here >= 0 && FsGuest::IsShop(TypeOf(here))) {
            const int value = ReadInt(FsGuest::kPlaces + static_cast<uint32_t>(here) * FsGuest::kPlaceSize + 0x2C);
            offer.text.replace(0, kBuyThis.size(), "Buy " + MatchLog::NameOfSquare(here) + (offer.text == "Buy this shop?" ? " for " + std::to_string(value) + "g" : ""));
        }
        const int count = std::clamp(ReadInt(owner + 0x178), 0, 10);
        // Only what OK looks at. The bits at 0x184 are lines that up and down step over, and with Easy Rules the only
        // line of "You'll need to sell a shop" is one of them.
        for (int i = 0; i < count; ++i) offer.choices.push_back({g_menu.lines[i], {}, Memory::Read8(owner + 0x118 + static_cast<uint32_t>(i)) != 0});
        if (count == 0) return buttons;
        if ((Memory::Read32(owner + 0x170) & 0x1000) != 0) offer.choices.push_back({"Back", {}, true});
        return offer;
    }
    case kDice: {
        Offer offer{"dice", {}, {}, {{"Roll the die", {}, true}}, {}};
        if (ReadInt(owner + 0x20) != -1) offer.choices.push_back({"Back", {}, true});
        return offer;
    }
    case kWalk: {
        const uint32_t progress = Memory::Read32(kProgress);
        const int steps = ReadInt(progress + 0x418);
        const uint32_t piece = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
        const uint32_t tile = Memory::Read32(piece + 0x188), last = Memory::Read32(piece + 0x19C);
        if (tile == 0 || steps <= 0) return buttons;
        const int here = ReadInt(tile + 0x70);
        FindStops(ctx, here, last == 0 ? here : ReadInt(last + 0x70), steps);
        if (g_stops.list.empty() || g_stops.list.size() > 40) return buttons;
        Offer offer{"walk", {}, {}, {}, ",\"steps\":" + std::to_string(steps)};
        for (const Stop& stop : g_stops.list) {
            Choice choice{MatchLog::NameOfSquare(stop.squares.back()), Describe(stop.squares.back(), player), true, ArtOfSquare(stop.squares.back())};
            std::set<std::string> passed;
            for (const int square : stop.passed) passed.insert(MatchLog::NameOfSquare(square));
            for (const std::string& name : passed) choice.detail += (choice.detail.empty() ? "Past " : name == *passed.begin() ? ". Past " : ", ") + name;
            offer.choices.push_back(std::move(choice));
        }
        return offer;
    }
    case kMap: {
        bool looking = false;
        const std::vector<int> squares = SquaresToPick(ctx, ui, looking);
        Offer offer{looking ? "look" : "squares", {}, g_menu.text, {}, {}};
        if (!looking)
            for (const int square : squares) offer.choices.push_back({MatchLog::NameOfSquare(square), Describe(square, player), true, ArtOfSquare(square)});
        offer.choices.push_back({"Back", {}, true});
        return offer;
    }
    case kCards: {
        const int wide = std::clamp(ReadInt(owner + 0x148), 1, 8), high = std::clamp(ReadInt(owner + 0x14C), 1, 8);
        if (ReadInt(owner + 0x160) < 0) return buttons;
        Offer offer{"cards", {}, {}, {}, ",\"wide\":" + std::to_string(wide) + ",\"players\":["};
        for (int i = 0; i < 4; ++i) {
            const uint32_t info = PlayerInfo(i);
            offer.more += std::string(i ? "," : "") + "{\"name\":" + quote(MatchLog::PlayerName(i)) + ",\"character\":" +
                          std::to_string(info == 0 ? -1 : static_cast<int>(Memory::Read8(info + 0x40))) + ",\"color\":" + quote(ColorOf(i)) + '}';
        }
        offer.more += ']';
        const uint32_t board = FsGuest::Call(ctx, 0x800D4A50, {FsGuest::kBoard});    // GetChanceBoardConst
        for (int i = 0; i < wide * high; ++i) {
            const int taken = static_cast<int8_t>(FsGuest::Call(ctx, 0x8009C438, {board, static_cast<uint32_t>(i % wide), static_cast<uint32_t>(i / wide)}));    // GetChanceOwner
            offer.choices.push_back({std::to_string(i + 1), taken >= 0 && taken < 4 ? MatchLog::PlayerName(taken) : "", taken < 0, {}, taken < 4 ? taken : -1});
        }
        return offer;
    }
    case kMembers: {
        Offer offer{"menu", {}, g_menu.text, {}, {}};
        for (uint32_t i = 0; i < 3; ++i) {
            const int other = ReadInt(owner + 0x3C + i * 4);
            offer.choices.push_back({other >= 0 && other < 4 ? MatchLog::PlayerName(other) : "", {}, other >= 0 && other < 4});
        }
        return offer;
    }
    case kBuild: {
        Offer offer{"menu", {}, "What do you want to build?", {}, {}};
        for (int i = 0; i < 7; ++i) offer.choices.push_back({MatchLog::NameOfType(0x31 + i), {}, ReadInt(owner + 0x70 + static_cast<uint32_t>(i) * 4) == 1, "shop"});
        offer.choices.push_back({"Back", {}, true});
        return offer;
    }
    case kPositions: {
        Offer offer{"menu", {}, g_menu.text, {}, {}};
        for (uint32_t i = 0; i < static_cast<uint32_t>(std::clamp(ReadInt(owner + 0x5C), 0, 3)); ++i) {
            const int other = ReadInt(owner + 0x4C + i * 4);
            offer.choices.push_back({other >= 0 && other < 4 ? MatchLog::PlayerName(other) : "Player " + std::to_string(i + 1), {}, true});
        }
        return offer.choices.empty() ? buttons : offer;
    }
    // A pad has only the buttons that the moment needs, and they can be pressed again and again: first the one to the
    // left and the one to the right, where there are any.
    case kStandings:
    case kTotals: return {"pad", {}, {}, {{"Previous", {}, true}, {"Next", {}, true}, {"Back", {}, true}}, {}};
    case kBlocks: return {"pad", "Memory Block", {}, {{"Left", {}, true}, {"Right", {}, true}, {"Hit the block", {}, true}}, {}};
    case kSlimes: return {"pad", "Slurpodrome", {}, {{"Left", {}, true}, {"Right", {}, true}, {"Choose this one", {}, true}}, {}};
    case kDarts: return {"pad", "Dart of Gold", {}, {{"Throw", {}, true}}, {}};
    case kArcadeOk: return {"pad", {}, {}, {{"OK", {}, true}}, {}};
    case kGoal:
    case kAssets:
    case kPrizes:
    case kAreaSlot: return {"ok", {}, {}, {{"Continue", {}, true}}, {}};
    case kBid:
        if (ReadInt(owner + Memory::Read32(ui + 0x44) * 8 + 0x98) < 0) return buttons;
        return {"bid", {}, g_said, {{"Bid", {}, true}}, {}};
    case kStock:
    case kDeal:
    case kOkOnly:
    case kOkCancel:
    case kMessage:
    case kDialog: {
        if (IsOpen(g_number)) {
            if (OnlineMatch::Playing()) return buttons;    // the others only learn of an amount by the steps up and down
            const auto [least, most] = Limits();
            return {"number", g_menu.title, g_menu.text, {{"OK", {}, true}, {"Back", {}, true}}, ",\"min\":" + std::to_string(least) + ",\"max\":" + std::to_string(most)};
        }
        if (IsOpen(g_districts) && Memory::Read32(g_districts.screen + 0xAFC) == 0) {
            Offer offer{"menu", g_menu.title, g_menu.text, {}, {}};
            for (int i = 0; i < std::clamp(ReadInt(g_districts.screen + 0xAF4), 0, 12); ++i) {
                const int price = ReadInt(FsGuest::kBoard + 0x2A00 + static_cast<uint32_t>(i) * 0x78 + 0x68);
                const int own = ReadInt(FsGuest::kPlayers + static_cast<uint32_t>(player) * FsGuest::kPlayerSize + 0x414 + static_cast<uint32_t>(i) * 4);
                offer.choices.push_back({MatchLog::NameOfDistrict(i), std::to_string(price) + "g each, you have " + std::to_string(own), true});
            }
            offer.choices.push_back({"Back", {}, true});
            return offer;
        }
        Offer offer{"ok", {}, g_said, {{"Continue", {}, true}}, {}};
        if (screen != kOkOnly && screen != kMessage) offer.choices.push_back({"Back", {}, true});
        return offer;
    }
    default: return buttons;
    }
}

bool TakeStep(CpuContext* ctx, uint32_t ui) {
    if (!g_way.active) return false;
    const uint32_t progress = Memory::Read32(kProgress);
    const uint32_t piece = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
    const uint32_t tile = Memory::Read32(piece + 0x188);
    const int here = tile == 0 ? -1 : ReadInt(tile + 0x70);
    if (g_way.at + 1 < g_way.squares.size() && here == g_way.squares[g_way.at + 1]) ++g_way.at;
    if (g_way.at + 1 >= g_way.squares.size() || here != g_way.squares[g_way.at]) {
        g_way = {};
        return false;
    }
    if (g_way.at + 2 == g_way.squares.size()) g_arrived = g_frame;    // the last step
    Ok(ctx, ui, g_way.squares[g_way.at + 1]);
    return true;
}

// Goes on with an answer that takes a few frames. True when it dealt with this one.
bool GoOn(CpuContext* ctx, uint32_t ui, uint32_t screen) {
    if (g_frame > g_doing.until) g_doing = {};
    if (g_doing.screen == 0) return false;
    const uint32_t owner = Memory::Read32(ui + 0x40), item = static_cast<uint32_t>(g_doing.value);
    const auto select = [&](int a) { FsGuest::Call(ctx, 0x80096E88, {ui, static_cast<uint32_t>(a), 0}); };    // SetProcSelect
    const auto done = [&](int answer) {
        g_doing = {};
        Ok(ctx, ui, answer);
        return true;
    };
    if (screen == kDistricts && g_doing.screen == kDistricts) {
        if (ReadInt(owner + 0xAF0) == g_doing.value) return false;    // the other screen has the OK
        select(g_doing.value);
        return true;
    }
    const bool ok = screen == kStock || screen == kDeal || screen == kOkOnly || screen == kOkCancel;
    if (g_doing.screen == kDistricts && ok && IsOpen(g_districts)) return ReadInt(g_districts.screen + 0xAF0) == g_doing.value && done(0);
    if (g_doing.screen == kNumber && ok && IsOpen(g_number)) return NumberIn(g_number.screen) == g_doing.value && done(0);
    if (screen != g_doing.screen) return false;
    int selected = 0;
    switch (screen) {
    case kDice: Ok(ctx, ui, 0); return true;
    case kMap: {
        const uint32_t progress = Memory::Read32(kProgress), cursor = Memory::Read32(progress + 0x2FC);
        const uint32_t tile = FsGuest::Call(ctx, 0x8007C598, {Memory::Read32(progress + 0x284), item});
        if (tile == Memory::Read32(cursor + 0x30)) return done(g_doing.value);
        FsGuest::Call(ctx, 0x80097014, {ui, 0x0D, item, 1});    // SetProcAct: go to this square
        FsGuest::Call(ctx, 0x80099CE8, {cursor, tile, 1});      // TileCursorUI::SetTile
        return true;
    }
    case kCards: selected = ReadInt(owner + 0x160); break;
    case kMembers: selected = ReadInt(owner + 0x48); break;
    case kPositions: selected = ReadInt(owner + 0x58); break;
    case kBuild: selected = ReadInt(owner + 0x58); break;
    default: return false;
    }
    if (selected == g_doing.value) return done(screen == kBuild ? 0 : selected);
    select(screen != kBuild ? g_doing.value : g_doing.value > selected ? 1 : -1);
    return true;
}

void Give(CpuContext* ctx, uint32_t ui, uint32_t screen, int seat, const Ask& ask, size_t choices) {
    const uint32_t owner = Memory::Read32(ui + 0x40);
    const int pick = ask.pick;
    const bool last = static_cast<size_t>(pick) + 1 == choices;    // "Back", where there is one
    const auto start = [&](uint32_t what, int value, uint32_t frames) {
        g_doing = {what, seat, value, g_frame + frames};
        GoOn(ctx, ui, screen);
    };
    switch (screen) {
    case kMenuWindow:
        if (pick == std::clamp(ReadInt(owner + 0x178), 0, 10)) return Cancel(ctx, ui, -1);
        if (pick == 0 && ReadInt(Memory::Read32(kProgress) + 0x38) == kTurnMenu) g_roll = {seat, g_frame};
        return Ok(ctx, ui, ReadInt(owner + 0x124 + static_cast<uint32_t>(pick) * 4));
    case kWalk:
        g_way = {g_stops.list[static_cast<size_t>(pick)].squares, 0, true};
        TakeStep(ctx, ui);
        return;
    case kDice: return pick == 0 ? start(kDice, 0, 60) : Cancel(ctx, ui, 0);    // it is lifted first and thrown then
    case kMap: {
        if (last) return Cancel(ctx, ui, -1);
        bool looking = false;
        const std::vector<int> squares = SquaresToPick(ctx, ui, looking);
        if (static_cast<size_t>(pick) < squares.size()) start(kMap, squares[static_cast<size_t>(pick)], 60);
        return;
    }
    case kCards:
    case kPositions:
    case kMembers: return start(screen, pick, 60);
    case kStandings:
    case kTotals:
        if (last) return Cancel(ctx, ui, 0);
        FsGuest::Call(ctx, 0x80096E88, {ui, static_cast<uint32_t>(pick), 0});    // SetProcSelect
        return;
    // The arcade games have commands of their own: 0x11 goes some steps to the side, 0x12 is OK.
    case kBlocks:
    case kSlimes:
    case kDarts:
    case kArcadeOk: FsGuest::Call(ctx, 0x80097014, {ui, last ? 0x12u : 0x11u, last ? 0u : pick == 0 ? 0xFFFFFFFFu : 1u, 0}); return;    // SetProcAct
    case kBuild: return last ? Cancel(ctx, ui, 0) : start(kBuild, pick, 120);
    case kStock:
    case kDeal:
    case kOkOnly:
    case kOkCancel:
        if (IsOpen(g_number) && pick == 0) {
            const auto [least, most] = Limits();
            return start(kNumber, std::clamp(ask.amount, least, most), 60);
        }
        if (!IsOpen(g_number) && IsOpen(g_districts) && !last) return start(kDistricts, pick, 60);
        if (IsOpen(g_number) || IsOpen(g_districts)) return Cancel(ctx, ui, 0);
        [[fallthrough]];
    default: return pick == 0 ? Ok(ctx, ui, 0) : Cancel(ctx, ui, 0);
    }
}

void StopAsking(int seat) {
    Ask& ask = g_asks[static_cast<size_t>(seat)];
    if (ask.id != 0) Tell(g_seats[static_cast<size_t>(seat)].phone, "{\"t\":\"wait\"}");
    if (!g_said.empty() && ask.body.find(quote(g_said)) != std::string::npos) g_said.clear();    // read
    ask = {};
}

bool Away(const Seat& seat) { return !seat.key.empty() && seat.phone < 0; }

void Close() {
    g_room.reset();
    g_phones.clear();
    g_sits.clear();
    g_newPhones = true;
    g_seats = {};
    g_asks = {};
    g_way = {};
    g_doing = {};
    g_roll = {};
    g_retry = 0;
    g_tries = 0;
    g_code.clear();
}

std::string NewKey() {
    std::random_device random;
    std::string key;
    while (key.size() < 32) key += "0123456789abcdef"[random() & 15];
    return key;
}

// Phones keep their seats when the connection to the relay breaks. The relay keeps the room for a while, and the pages
// come back by themselves. When it has forgotten the room, there is a new one, and people type its code.
void Open() {
    g_retry = 0;
    g_phones.clear();
    g_sits.clear();
    const std::string server = FsOnline::Connect();
    g_room.reset();
    if (g_code.empty()) g_key = NewKey();
    g_room = std::make_unique<Connection>(server, g_key, g_code);
    if (!g_room->fits()) g_problem = server.empty() ? "There is no server for party mode yet." : "The server's address is not right.";
}

// Why there is no room now, for the player.
std::string WhyClosed(netplay::ErrorCode error) {
    using netplay::ErrorCode;
    if (error == ErrorCode::NoSuchRoom) return "The old room is gone. Opening a new one.";
    if (error == ErrorCode::TooManyTries) return "Too many tries in a short time. Trying again soon.";
    const std::string why = FsOnline::Describe(error);
    // Trying again doesn't cure these, though it still happens.
    return error == ErrorCode::NotSecure || error == ErrorCode::WrongVersion ? why : why + " Trying again.";
}

void Listen() {
    netplay::Event event;
    while (g_room && g_room->next(event)) {
        using Type = netplay::Event::Type;
        switch (event.type) {
        case Type::RoomJoined:
            g_problem.clear();
            g_tries = 0;
            RT_LOG(RT_TAG_RUNTIME) << "Party mode: " << (event.text == g_code ? "back in room " : "room ") << event.text << std::endl;
            g_code = event.text;
            break;
        case Type::PlayerJoined: g_room->remove(event.player); break;    // a room for phones only
        case Type::PhoneJoined:
            g_phones.insert(event.player);
            TellSeats(event.player);
            break;
        case Type::PhoneLeft:
            g_phones.erase(event.player);
            g_sits.erase(event.player);
            if (Seat* seat = SeatOf(event.player); seat != nullptr) {
                seat->phone = -1;
                seat->lost = g_frame;
                seat->taps.clear();
                TellAllSeats();
            }
            break;
        case Type::PhoneText: Heard(event.player, event.text); break;
        case Type::Closed:
            if (std::string why = WhyClosed(event.error); g_tries == 0 || why != g_problem) {    // not for every try
                RT_LOG(RT_TAG_RUNTIME) << "Party mode: " << why << (event.text.empty() ? "" : " (" + event.text + ')') << std::endl;
                g_problem = std::move(why);
            }
            if (event.error == netplay::ErrorCode::NoSuchRoom) g_code.clear();    // it waited too long, or never does
            // At once at first, then slower: the relay takes 10 tries a minute.
            g_retry = g_frame + (g_tries == 0 ? 30 : g_tries < 3 ? 240 : 600);
            ++g_tries;
            for (Seat& seat : g_seats) {
                seat.phone = -1;
                seat.lost = g_frame;
            }
            break;
        default: break;
        }
    }
    if (g_retry != 0 && g_frame > g_retry) Open();
}

} // namespace

void EveryFrame(CpuContext* ctx) {
    ++g_frame;
    static const bool test = std::getenv("FS_TEST_PARTY") != nullptr;    // on from the start, for the test scripts
    if (test && !g_room) Open();
    const bool toggles = FsInput::TakePhoneCode();
    if (!g_room) return;
    Listen();
    const FsPartySetup::Players players = SetupPlayers();
    FsPartySetup::EveryFrame(ctx, players);
    for (int i = 0; i < kSeats; ++i)
        if (g_asks[i].id != 0 && g_frame - g_asks[i].seen > 15) StopAsking(i);
    if (g_waitingFor >= 0 && g_frame - g_waitingSince > 2) g_waitingFor = -1;
    SendDueSeats();
    if (!InMatch()) g_stops = {};    // the next board has other squares
    static bool wasInMatch = false;
    if (InMatch() != std::exchange(wasInMatch, InMatch())) ShowCode(false);
    else if (toggles && InMatch() && FsPartyJoin::WithFriends()) ShowCode(!ShowsCode());
    static bool played = false;      // since the menus were there
    played = InMatch() || (played && Memory::Read32(0x80817DC4u) == 0);
    if (g_frame % 6 != 0) return;
    WriteNames(ctx);
    for (int i = 0; i < kSeats; ++i) {
        Seat& seat = g_seats[i];
        if (seat.phone < 0 || g_room->busy(20)) continue;
        // Slowly, because a room only takes so many messages from the game.
        if (seat.pictures < Art().size() && !g_room->busy(60)) {
            for (int two = 0; two < 2 && seat.pictures < Art().size(); ++two) Tell(seat.phone, Art()[seat.pictures++]);
            if (seat.pictures == Art().size()) Tell(seat.phone, "{\"t\":\"art\"}");
        }
        if (std::string setup = "{\"t\":\"setup\"" + FsPartySetup::Describe(i, i == Lead(), players) + '}'; setup != seat.shown) {
            Tell(seat.phone, setup);
            seat.shown = std::move(setup);
        }
        int version = 0;
        const std::vector<std::string>& boards = FsPartySetup::CustomBoardNames(&version);
        if (seat.boardsVersion != version) seat.boards = 0, seat.boardsVersion = version;
        if (i == Lead() && seat.boards < boards.size() && FsPartySetup::Now() == FsPartySetup::Stage::Menus) Tell(seat.phone, boards[seat.boards++]);
        const int player = PlayerOf(i);
        // Outside a match player 1 goes through the menus, but with friends everybody chooses their own character.
        const uint32_t menus = Memory::Read32(0x80817DC4u);
        const bool choosing = menus != 0 && ReadInt(menus + 0x2A8) == 36;
        std::string mine = player >= 0 ? Mine(player) : choosing ? "{\"t\":\"me\",\"choosing\":true}" : menus == 0 ? played ? "{\"t\":\"me\",\"over\":true}" : "{\"t\":\"me\",\"loading\":true}" : "{\"t\":\"me\"}";
        if (mine != seat.told) {
            Tell(seat.phone, mine);
            seat.told = std::move(mine);
        }
        // The page counts by itself, so it only hears when the clock starts, stands still or is another one.
        const auto clock = OnlineTimer::Now();
        std::string about = !clock ? "" : ",\"name\":" + quote(clock->name) + ",\"mine\":" + (clock->seat == player ? "true" : "false") + ",\"runs\":" +
                                              (clock->runs ? "true" : "false") + ",\"up\":" + (clock->up ? "true" : "false") + ",\"extra\":" + std::to_string(clock->extra);
        if (about == seat.clock) continue;
        Tell(seat.phone, "{\"t\":\"clock\"" + about + (clock ? ",\"left\":" + std::to_string(static_cast<int>(clock->left * 10)) : "") + '}');
        seat.clock = std::move(about);
    }
}

bool On() { return static_cast<bool>(g_room); }
bool PhonePlays(int player) {
    for (int i = 0; g_room && i < kSeats; ++i)
        if (g_seats[i].phone >= 0 && PlayerOf(i) == player) return true;
    return false;
}
bool Holds(int controller) { return g_room && !g_seats[controller].key.empty(); }

uint32_t Buttons(int controller) {
    constexpr int kPressed = 4, kGap = 3;
    Seat& seat = g_seats[controller];
    if (controller == 0 && FsPartySetup::PressesA()) return FsInput::kA;
    if (seat.taps.empty()) return 0;
    if (seat.hold == 0) seat.hold = kPressed + kGap;
    const uint32_t button = seat.hold > kGap ? seat.taps.front() : 0;
    if (--seat.hold == 0) seat.taps.pop_front();
    return button;
}

int Orphan() { return g_room && g_waitingFor >= 0 && Away(g_seats[g_waitingFor]) ? g_waitingFor : -1; }

bool Answer(CpuContext* ctx, uint32_t ui) {
    if (!g_room) return false;
    const uint32_t input = Memory::Read32(ui + 4);
    if (input == 0 || Memory::Read32(input) != kHumanInput) return false;
    const int seat = ReadInt(input + 0x2C);
    if (seat < 0 || seat >= kSeats || g_seats[seat].key.empty()) return false;
    g_waitingFor = seat;
    g_waitingSince = g_frame;
    if (g_seats[seat].phone < 0) return false;

    const FsGuest::Stack stack(ctx, 0x20);
    uint32_t screen = Memory::Read32(Memory::Read32(ui) + 0x10);
    const int mode = ReadInt(Memory::Read32(kProgress) + 0x38);
    if (screen == kOkOnly && IsArcade(mode)) screen = kArcadeOk;    // Round the Blocks waits for the arcade's OK there
    if (screen == kNumber || screen == kDistricts) (screen == kNumber ? g_number : g_districts) = {Memory::Read32(ui + 0x40), g_frame};
    if (g_doing.seat == seat && GoOn(ctx, ui, screen)) return true;
    if (screen == kNumber || screen == kDistricts) return false;    // asked together with the OK button
    if (screen == kStatus || screen == kNothing) return false;      // the players' boxes, which are always there; no input
    if (screen == kWalk && TakeStep(ctx, ui)) return true;
    if (screen == kDice && g_roll.seat == seat && g_frame - g_roll.chosen < 600) {
        if (g_roll.seen == 0) g_roll.seen = g_frame;
        if (g_frame - g_roll.seen < kLookAtDie) return false;
        g_roll = {};
        g_doing = {kDice, seat, 0, g_frame + 60};
        return GoOn(ctx, ui, screen);
    }
    const Offer offer = OfferOf(ctx, ui, screen);
    if (screen == kMenuWindow && mode == kStopHere && g_arrived != 0 && g_frame - g_arrived < 300 && offer.choices.size() >= 2) {
        Ok(ctx, ui, ReadInt(Memory::Read32(ui + 0x40) + 0x124));    // the player chose this stop on the phone already
        return true;
    }
    Ask& ask = g_asks[static_cast<size_t>(seat)];
    // Several screens can wait in the same frame. The one that is asked about goes first while it is there, and the
    // buttons of a controller are only shown once nothing else has waited for a moment.
    const bool other = ask.id != 0 && ask.screen != screen && g_frame - ask.seen <= 2;
    Unknown& unknown = g_unknown[static_cast<size_t>(seat)];
    if (offer.kind == "buttons") {
        if (g_frame - unknown.frame > 5) unknown.since = g_frame;
        unknown.frame = g_frame;
        const bool shown = ask.id != 0 && ask.choices == 0;
        if (shown) ask.seen = g_frame;
        if (!shown && (other || g_frame - unknown.since < 60 || g_frame - unknown.known < 60)) return false;
        if (!shown) RT_LOG(RT_TAG_RUNTIME) << "Party mode: only buttons fit screen " << std::hex << screen << std::dec << ", mode " << mode << std::endl;
    } else if (other && ask.choices != 0 && ask.answered == 0) {
        return false;
    } else {
        unknown.known = g_frame;
    }
    std::string body = Body(offer);
    if (screen == kMenuWindow) body.insert(0, ",\"n\":" + std::to_string(g_menu.opened));
    // Once answered, a screen may still wait a little until it closes. If it goes on, perhaps because it was still
    // opening and didn't take the answer, ask again.
    const bool same = ask.id != 0 && ask.screen == screen && ask.body == body && (ask.mode == mode || ask.answered != 0);
    if (!same || (ask.answered != 0 && g_frame - ask.answered > 40)) {
        ask = {++g_lastId, screen, mode, std::move(body), offer.choices.size()};
        ask.fresh = g_frame;
    }
    // Screens fill themselves in over a few frames, and some are gone again at once.
    if (ask.fresh != 0 && g_frame - ask.fresh >= 8) {
        ask.fresh = 0;
        Tell(g_seats[seat].phone, "{\"t\":\"ask\",\"id\":" + std::to_string(ask.id) + ask.body);
    }
    ask.seen = g_frame;
    if (ask.pick < 0 || ask.answered != 0) return false;
    ask.answered = g_frame;
    if (!offer.choices[static_cast<size_t>(ask.pick)].on) return false;
    if (offer.kind == "ok") g_said.clear();
    Give(ctx, ui, screen, seat, ask, offer.choices.size());
    if (offer.kind == "pad") ask.pick = -1, ask.answered = 0;    // ready for the next press
    return true;
}

void BeforeNumber(uint32_t screen) {
    if (g_doing.screen != kNumber || !IsOpen(g_number) || screen != g_number.screen) return;
    int value = g_doing.value;
    for (int i = 0; i < std::clamp(ReadInt(screen + 0x5C), 0, 8); ++i, value /= 10) Memory::Write8(screen + 0x68 + static_cast<uint32_t>(i), static_cast<uint8_t>(value % 10));
}

void OpenRoom() { if (!g_room) Open(); }
void CloseRoom() { if (g_room) Close(); }
void SeatsChanged() { TellAllSeats(); }
void LetNewPhones(bool join) {
    g_newPhones = join;
    TellAllSeats();
    FsGameMenu::Refresh();
}
void RemovePhone(int controller) {
    using FsGameMenu::Words;
    if (!Holds(controller)) return;
    const std::string name = Look().places[static_cast<size_t>(controller)].name;
    const int phone = std::exchange(g_seats[controller], {}).phone;
    Tell(phone, "{\"t\":\"gone\"}");
    LetNewPhones(false);
    if (InMatch()) ShowLine(name, Words("The phone was removed. The keyboard plays now.", "Le téléphone a été retiré. Le clavier joue maintenant.", "Se quitó el móvil. Ahora juega el teclado."));
}

Room Look() {
    Room room;
    if (g_room) room.code = g_room->code();
    room.problem = g_problem;
    room.shut = !g_newPhones;
    room.match = InMatch();
    room.arcade = room.match && IsArcade(ReadInt(Memory::Read32(kProgress) + 0x38));
    room.address = FsOnline::Server();
    if (room.address.starts_with("ws")) room.address.replace(0, 2, "http");    // wss://… is https://…
    while (room.address.ends_with('/')) room.address.pop_back();
    for (size_t i = 0; i < g_seats.size(); ++i) {
        const Seat& seat = g_seats[i];
        room.places[i] = {!seat.key.empty(), Away(seat), seat.name.empty() ? "Player " + std::to_string(i + 1) : Utf8(seat.name)};
    }
    return room;
}

void DrawSettings() {
    bool on = g_room != nullptr;
    if (!FsPrivacy::Accepted() && !g_room) return FsPrivacy::DrawAgreement();
    if (ImGui::Checkbox("Play from phones", &on)) on ? Open() : Close();
    if (!g_room) return ImGui::TextUnformatted("Each phone replaces a controller.");
    const std::string code = g_room->code();
    if (code.empty()) return ImGui::TextWrapped("%s", g_problem.empty() ? "Connecting" : g_problem.c_str());
    ImGui::Text("Room code: %s", code.c_str());
    if (bool shows = ShowsCode(); InMatch() && ImGui::Checkbox("Show the code in the game", &shows)) ShowCode(shows);
    if (bool join = g_newPhones; ImGui::Checkbox("New phones can join", &join)) LetNewPhones(join);
    ImGui::Separator();
    for (int i = 0; i < kSeats; ++i) {
        Seat& seat = g_seats[i];
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        const bool held = seat.key.empty() && FsPartyJoin::Holds(i);
        ImGui::Text("Player %d: %s", i + 1, held ? "the keyboard or a controller" : seat.key.empty() ? "no phone" : seat.phone < 0 ? "the phone is away; the keyboard plays for it" : "a phone");
        if (!seat.key.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) RemovePhone(i);
        }
        if (held) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Give to a phone")) FsPartyJoin::Free(i);
        }
        ImGui::PopID();
    }
}

void MenuOpens(const CpuContext* ctx) {
    if (!g_room) return;
    g_menu.menu = ctx->gpr[3];
    ++g_menu.opened;
    g_menu.title = GameText(ctx->gpr[6]);
    if (g_menu.title.starts_with("SYSTEM_MSG")) g_menu.title.clear();    // the name of a text that the game leaves out
    g_menu.text = GameText(ctx->gpr[7]);
    g_menu.lines = {};
}

void MenuGetsLine(const CpuContext* ctx) {
    if (g_room && ctx->gpr[3] == g_menu.menu && ctx->gpr[4] < 10) g_menu.lines[ctx->gpr[4]] = GameText(ctx->gpr[6]);
}

// Game::MessageWindowUI::open(text)
extern "C" void FS_PartyMessage(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8018B5F0u);
    if (g_room && Memory::Read32(0x80817DC4u) == 0)    // not in the menus
        g_said = GameText(ctx->gpr[4]);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018B5F0, FS_PartyMessage, "FS_PartyMessage");

// Game::NpcMessageUI::NpcBalloon::SetText(line, environment): what a character says
extern "C" void FS_PartyBalloon(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80127754u);
    if (g_room && Memory::Read32(ctx->gpr[3] + 0x64) != 0) {
        const uint32_t balloon = ctx->gpr[3], line = ctx->gpr[4], environment = ctx->gpr[5];
        {
            const FsGuest::Stack stack(ctx, 0x80);
            for (uint32_t i = 0; i < 0x80; i += 4) Memory::Write32(stack.at(i), 0);
            const uint32_t text = balloon + 0x68 + line * 0xC, out = stack.at(0);
            const uint32_t from = Memory::Read32(text) >> 31 != 0 ? Memory::Read32(text + 8) : text + 1;
            FsGuest::Call(ctx, 0x80111298, {out, stack.at(0x10), from, 0, 0, environment});    // uitext::insert_tag_string
            g_said = GameText(out);
            if (Memory::Read32(out) >> 31 != 0) FsGuest::Delete(ctx, Memory::Read32(out + 8));
        }
        ctx->gpr[3] = balloon;
        ctx->gpr[4] = line;
        ctx->gpr[5] = environment;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0127754, FS_PartyBalloon, "FS_PartyBalloon");

} // namespace FsParty
