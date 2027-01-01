#include "netplay/server.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <map>
#include <random>
#include <unordered_map>
#include <vector>

#include "netplay/protocol.h"
#include "socket.h"
#include "websocket.h"
#include "words.h"

namespace netplay {
namespace {

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Ms = std::chrono::milliseconds;

struct Room;

struct Connection {
    net::Socket socket = net::kNone;
    std::string network;
    Bytes head;
    ws::Reassembler in{true};
    Bytes out;
    size_t outStart = 0;
    Time opened, lastHeard, closeBy, budgetAt;
    double budget = 0, messages = 0;
    bool upgraded = false;
    bool phone = false;
    bool crowd = false;         // A phone in a room that takes hundreds.
    bool watcher = false;
    bool asking = false;        // To watch. Hears nothing before the host says yes.
    bool reader = false;        // Of the public list. It is in no room.
    uint32_t build = 0;
    bool closing = false;       // Send what is queued, then hang up.
    bool finished = false;      // Everything is sent; wait for the other side to hang up.
    bool dead = false;
    std::string name;
    std::string code;  // The one a watcher asked for.
    std::string key;   // A guest's own secret, to come back with.
    Room* room = nullptr;
    uint8_t id = 0;
};

struct Room {
    std::string code;
    uint32_t build = 0;
    uint8_t maxPlayers = 0;
    bool locked = false;
    std::string key;       // Empty, or the host can come back with it.
    bool waiting = false;  // For the host, until waitUntil.
    bool phonesOnly = false;
    uint8_t features = 0;  // Those that the host's game knows too.
    double budget = 0;     // Bytes to the phones of a crowd; negative: too many.
    Time budgetAt;
    bool crowd() const { return (features & kFeatureCrowd) != 0; }
    Watching watching = Watching::Nobody;
    std::string watchCode;  // Empty until the host wants one.
    Time waitUntil;
    Time openedAt;
    Time startedAt;        // The match, if it has begun: only for the log.
    int played = 0, left = 0;
    uint64_t messages = 0, bytes = 0;  // Bytes are those sent on.
    bool wantsList = false;  // The host wants it in the public list, with this:
    Listing listing;
    std::string network;     // Of the host.
    std::string listId;
    Time listedAt;
    std::vector<std::string> banned;  // Networks.
    // If players can come back: the room's ID, by what each guest is known, and who is away.
    std::string id;
    std::string oldCode;       // Somebody else had it when the room came back after a restart.
    bool stays = false;        // It came back here while this server was finishing already.
    bool rebuilt = false;      // After a restart, and the host hasn't said yet who may watch.
    std::array<std::string, kMaxPlayers> seatIds, names, networks;
    std::array<bool, kMaxPlayers> away{};
    std::array<Time, kMaxPlayers> awayUntil{};
    std::array<Connection*, kMaxPlayers> players{};
    std::array<Connection*, kMaxPhones> phones{};
    std::array<Connection*, kMaxWatchers> watchers{};
};

// Takes as long for a wrong key as for the right one.
bool isSame(const std::string& a, const std::string& b) {
    unsigned different = a.size() != b.size();
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) different |= static_cast<unsigned char>(a[i] ^ b[i]);
    return different == 0;
}

}  // namespace

struct Server::Impl {
    ServerConfig config;
    net::Socket listener = net::kNone;
    std::vector<std::unique_ptr<Connection>> connections;
    std::map<std::string, std::unique_ptr<Room>> rooms;
    std::map<std::string, Room*> watchCodes;
    using Tries = std::unordered_map<std::string, std::deque<Time>>;    // In the last minute, by network.
    Tries wrongCodes, made, joined, crowds, returned, rebuilt;
    std::map<std::string, Time> closed;  // IDs of rooms, so that nobody waits for them in vain.
    std::random_device random;
    bool finishing = false, toldAboutProxy = false;
    Time listedAt;         // When readers last heard.
    bool listChanged = false;
    Time now;

    void log(const std::string& text) { if (config.log) config.log(text); }

    void flush(Connection& c) {
        while (!c.dead && c.outStart < c.out.size()) {
            size_t sent = 0;
            const net::Io r = net::transmit(c.socket, c.out.data() + c.outStart, c.out.size() - c.outStart, sent);
            if (r == net::Io::Closed) c.dead = true;
            if (r != net::Io::Done) break;
            c.outStart += sent;
        }
        if (c.outStart == c.out.size()) {
            c.out.clear();
            c.outStart = 0;
            if (c.closing && !c.finished && !c.dead) {
                net::shutdownWrite(c.socket);
                c.finished = true;
            }
        } else if (c.outStart > 64 * 1024) {
            c.out.erase(c.out.begin(), c.out.begin() + static_cast<std::ptrdiff_t>(c.outStart));
            c.outStart = 0;
        }
    }

    void send(Connection& c, ws::Opcode opcode, const Bytes& message) {
        if (c.dead || c.closing) return;
        if (c.out.size() - c.outStart + message.size() > config.maxQueuedBytes) {
            c.dead = true;  // Too far behind to catch up.
            return;
        }
        ws::append(c.out, opcode, message.data(), message.size(), false);
        flush(c);
    }
    void send(Connection& c, Writer& w) { send(c, ws::Binary, w.finish()); }
    void send(Connection& c, Writer&& w) { send(c, w); }

    // Says why, then hangs up. A browser only sees the closing code.
    void refuse(Connection& c, ErrorCode error, uint32_t hostBuild = 0) {
        if (c.dead || c.closing) return;
        if (c.upgraded) {
            if (!c.phone) send(c, Writer(Msg::Error).u8(static_cast<uint8_t>(error)).u32(hostBuild));
            ws::appendClose(c.out, static_cast<uint16_t>(4000 + static_cast<int>(error)), false);
        } else {
            static const std::string kNo = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
            c.out.insert(c.out.end(), kNo.begin(), kNo.end());
        }
        c.closing = true;
        c.closeBy = now + Ms(2000);
        leaveRoom(c, error == ErrorCode::TimedOut || error == ErrorCode::TooMuchData ? Why::Lost : Why::Refused);
        flush(c);
    }
    enum class Why { Lost, Refused, Goodbye };

    // The host leaving ends the match for everyone, as in the original game.
    // If it has a key and didn't say goodbye, its phones can wait for it. In a match everybody can, if the game knows how.
    void leaveRoom(Connection& c, Why why = Why::Lost) {
        Room* room = c.room;
        if (!room) return;
        listChanged = true;
        c.room = nullptr;
        if (c.phone) {
            room->phones[c.id] = nullptr;
            if (room->players[kHostId]) send(*room->players[kHostId], Writer(Msg::PhoneLeft).u8(c.id));
            return;
        }
        if (c.watcher) {
            room->watchers[c.id] = nullptr;
            if (room->players[kHostId]) send(*room->players[kHostId], Writer(Msg::WatcherLeft).u8(c.id));
            return;
        }
        room->players[c.id] = nullptr;
        if (room->locked && why == Why::Lost && !room->seatIds[c.id].empty()) return goAway(*room, c.id);
        if (c.id != kHostId) return loseSeat(*room, c.id);
        endMatch(*room);
        if (room->key.empty() || !room->id.empty() || why == Why::Goodbye || (finishing && !hasPhones(*room))) return close(*room);
        room->waiting = room->phonesOnly = true;
        room->waitUntil = now + Ms(config.waitForHostMs);
        sendAway(room->players, ErrorCode::HostLeft);
        sendAway(room->watchers, ErrorCode::HostLeft);
        sendAway(room->phones, ErrorCode::HostAway);
    }

    // The seat waits for its player.
    void goAway(Room& room, uint8_t id) {
        room.players[id] = nullptr;
        room.away[id] = true;
        room.awayUntil[id] = now + Ms(config.waitForPlayerMs);
        if (id == kHostId) {  // Who watches has to get the match from the host again anyway.
            sendAway(room.watchers, ErrorCode::HostAway);
            sendAway(room.phones, ErrorCode::HostAway);
        }
        tellAll(room, Writer(Msg::PlayerAway).u8(id), nullptr, true);
    }
    void loseSeat(Room& room, uint8_t id) {
        room.away[id] = false;
        room.seatIds[id].clear();
        room.names[id].clear();
        room.networks[id].clear();
        tellAll(room, Writer(Msg::PlayerLeft).u8(id));
        ++room.left;
    }

    // The players and whoever watches them, except one.
    size_t tellAll(const Room& room, Writer w, const Connection* except = nullptr, bool onlyReturning = false) {
        const Bytes message = w.finish();
        const auto players = room.players;
        const auto watchers = room.watchers;
        size_t told = 0;
        const auto hears = [&](const Connection* p) { return p && p != except && (!onlyReturning || !p->key.empty()); };
        for (Connection* p : players) if (hears(p)) { send(*p, ws::Binary, message); ++told; }
        for (Connection* p : watchers) if (hears(p) && !p->asking) { send(*p, ws::Binary, message); ++told; }
        return told;
    }

    static bool hasPhones(const Room& room) { return std::any_of(room.phones.begin(), room.phones.end(), [](const Connection* p) { return p; }); }

    // Counts only.
    void startMatch(Room& room) {
        room.startedAt = now;
        room.left = 0;
        room.messages = room.bytes = 0;
        room.played = static_cast<int>(kMaxPlayers) - static_cast<int>(std::count(room.players.begin(), room.players.end(), nullptr));
    }
    void endMatch(Room& room) {
        if (room.startedAt == Time{}) return;
        const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(now - room.startedAt).count();
        log("match over: players " + std::to_string(room.played) + ", minutes " + std::to_string(minutes) + ", left early " + std::to_string(room.left) +
            ", messages " + std::to_string(room.messages) + ", kB sent on " + std::to_string(room.bytes / 1000));
        room.startedAt = Time{};
    }

    template <size_t N> void sendAway(std::array<Connection*, N>& members, ErrorCode why) {
        const auto all = std::exchange(members, {});
        for (Connection* p : all) if (p) p->room = nullptr;
        for (Connection* p : all) if (p) refuse(*p, why);
    }

    void close(Room& room, ErrorCode why = ErrorCode::HostLeft) {
        const auto kept = std::move(rooms.at(room.code));
        rooms.erase(kept->code);
        watchCodes.erase(kept->watchCode);
        if (!kept->id.empty() && why != ErrorCode::HostAway && closed.size() < 10'000) closed[kept->id] = now;
        endMatch(*kept);
        sendAway(kept->players, why);
        sendAway(kept->watchers, why);
        sendAway(kept->phones, why);
        log("room closed, " + std::to_string(rooms.size()) + " open");
    }

    // The old connection may not have ended yet, for all we know.
    void comeBack(Connection& c, Room& room, bool tellFeatures) {
        if (Connection* old = std::exchange(room.players[kHostId], nullptr)) {
            old->room = nullptr;
            refuse(*old, ErrorCode::TimedOut);
        }
        sendAway(room.players, ErrorCode::HostLeft);
        sendAway(room.watchers, ErrorCode::HostLeft);
        room.waiting = room.locked = false;
        room.watching = Watching::Nobody;
        room.phonesOnly = true;
        enter(c, room, kHostId);
        if (tellFeatures) send(c, Writer(Msg::Features).u8(room.features));
        for (Connection* p : room.phones) if (p) send(c, Writer(Msg::PhoneJoined).u8(p->id));
    }

    static uint8_t bits(const std::array<bool, kMaxPlayers>& who) {
        uint8_t all = 0;
        for (size_t i = 0; i < who.size(); ++i) all = static_cast<uint8_t>(all | who[i] << i);
        return all;
    }
    Room* roomById(const std::string& id) {
        const auto it = std::find_if(rooms.begin(), rooms.end(), [&](const auto& r) { return r.second->id == id; });
        return it == rooms.end() ? nullptr : it->second.get();
    }
    // GET /v2/return/ID?seat=1&code=ABC234. The host, whose key belongs to the ID, also says what the room was like, in case
    // this server has restarted and doesn't know it any more.
    void onReturn(Connection& c, const std::string& where, const ws::Head& head, uint32_t build) {
        const size_t query = where.find('?');
        const std::string id = where.substr(8, query == std::string::npos ? query : query - 8), &key = head.get("x-room-key");
        std::map<std::string, std::string> say;
        for (size_t at = query; at != std::string::npos;) {
            const size_t end = where.find('&', at + 1), is = where.find('=', at);
            if (is == std::string::npos || is > end) return refuse(c, ErrorCode::BadMessage);
            say[where.substr(at + 1, is - at - 1)] = where.substr(is + 1, end == std::string::npos ? end : end - is - 1);
            at = end;
        }
        const auto number = [&](const char* name, unsigned long most) -> int {
            const auto it = say.find(name);
            if (it == say.end() || it->second.empty() || it->second.size() > 5 || it->second.find_first_not_of("0123456789") != std::string::npos) return -1;
            const unsigned long n = std::stoul(it->second);
            return n > most ? -1 : static_cast<int>(n);
        };
        const int seat = number("seat", kMaxPlayers - 1);
        if (!isRoomId(id) || !isRoomKey(key) || seat < 0) return refuse(c, ErrorCode::BadMessage);
        if (!oneMore(returned, c.network, config.returnsPerMinute)) return refuse(c, ErrorCode::TooManyTries);
        const std::string mine = idOf(key);
        if (seat == kHostId && !isSame(mine, id)) return refuse(c, ErrorCode::SeatGone);
        Room* room = roomById(id);
        if (!room) {
            if (closed.count(id)) return refuse(c, ErrorCode::NoSuchRoom);
            if (seat != kHostId) return refuse(c, ErrorCode::HostAway);
            if (rooms.size() >= config.maxRooms) return refuse(c, ErrorCode::ServerFull);  // Also while it finishes: this match has begun.
            if (!oneMore(rebuilt, c.network, config.roomsPerMinute * 2)) return refuse(c, ErrorCode::TooManyTries);
            const int most = number("max", kMaxPlayers), age = number("age", 99'999), features = number("features", 255);
            if (most < 2 || age < 0 || features < 0 || (features & kFeatureReturn) == 0 || !isCode(say["code"]) || (!say["watch"].empty() && !isCode(say["watch"])))
                return refuse(c, ErrorCode::BadMessage);
            if (std::chrono::minutes(age) >= Ms(config.longestRoomMs)) return refuse(c, ErrorCode::NoSuchRoom);
            auto made = std::make_unique<Room>();
            made->maxPlayers = static_cast<uint8_t>(most);
            // Only who comes back with a guest's key gets a seat, so the host can't be fooled, and neither can the server.
            const std::string& seats = head.get("x-room-seats");  // 1:ID:Ben,2:ID:Anna
            for (size_t at = 0; at < seats.size();) {
                const size_t end = std::min(seats.find(',', at), seats.size());
                const std::string one = seats.substr(at, end - at);
                const int guest = one.empty() ? 0 : one[0] - '0';
                std::string name;
                if (one.size() < 68 || one[1] != ':' || one[66] != ':' || guest < 1 || guest >= most || !made->seatIds[static_cast<size_t>(guest)].empty() ||
                    !isRoomId(one.substr(2, 64)) || !ws::unescape(one.substr(67), name) || !isValidName(name)) return refuse(c, ErrorCode::BadMessage);
                made->seatIds[static_cast<size_t>(guest)] = one.substr(2, 64);
                made->names[static_cast<size_t>(guest)] = name;
                at = end + 1;
            }
            made->code = say["code"];
            if (rooms.count(made->code) || watchCodes.count(made->code)) made->oldCode = std::exchange(made->code, newCode());
            made->build = build;
            made->key = key;
            made->id = made->seatIds[kHostId] = id;
            made->network = c.network;
            made->openedAt = now - std::chrono::minutes(age);
            made->features = static_cast<uint8_t>(features & kServerFeatures);
            made->locked = made->rebuilt = true;
            made->stays = finishing;
            room = made.get();
            rooms.emplace(room->code, std::move(made));
            if (const std::string& watch = say["watch"]; !watch.empty() && !rooms.count(watch) && !watchCodes.count(watch)) watchCodes[room->watchCode = watch] = room;
            startMatch(*room);
            room->played = 1;
            for (size_t i = 0; i < kMaxPlayers; ++i) {
                if (room->seatIds[i].empty()) continue;
                room->away[i] = true;
                room->awayUntil[i] = now + Ms(config.waitForPlayerMs);
                if (i != kHostId) ++room->played;
            }
            log("room is back after a restart, " + std::to_string(rooms.size()) + " open");
        }
        if (room->build != build) return refuse(c, ErrorCode::DifferentGame, room->build);
        const auto at = static_cast<uint8_t>(seat);
        if (room->seatIds[at].empty() || !isSame(room->seatIds[at], mine)) return refuse(c, ErrorCode::SeatGone);
        if (Connection* old = room->players[at]) {  // It may not have ended yet, for all we know.
            old->room = nullptr;
            goAway(*room, at);
            refuse(*old, ErrorCode::TimedOut);
        }
        room->away[at] = false;
        room->players[at] = &c;
        room->names[at] = c.name;
        room->networks[at] = c.network;
        c.room = room;
        c.id = at;
        std::array<bool, kMaxPlayers> here{};
        for (size_t i = 0; i < here.size(); ++i) here[i] = room->players[i] != nullptr;
        const std::string& asked = say["code"];  // Who came from the public list doesn't know the code, and isn't told.
        const bool knows = at == kHostId || (!asked.empty() && (asked == room->code || asked == room->oldCode));
        send(c, Writer(Msg::Returned).str(knows ? room->code : std::string()).u8(at).u8(room->maxPlayers).u8(bits(here)).u8(bits(room->away)));
        tellAll(*room, Writer(Msg::PlayerBack).u8(at), &c, true);
        if (at != kHostId) return;
        send(c, Writer(Msg::Features).u8(room->features));
        for (Connection* p : room->phones) if (p) send(c, Writer(Msg::PhoneJoined).u8(p->id));
    }

    static bool isShown(const Room& room) {
        return room.wantsList && !room.locked && !room.waiting && !room.phonesOnly && room.players[kHostId] &&
               std::count(room.players.begin(), room.players.end(), nullptr) > static_cast<std::ptrdiff_t>(kMaxPlayers - room.maxPlayers);
    }
    // Everybody at one home, or everybody that one customer of a provider can pretend to be.
    static std::string wide(const std::string& network) { return network.substr(0, 6); }
    template <class All, class Get> static bool isCrowded(const All& all, const std::string& network, int most, Get&& get) {
        if (most <= 0) return false;
        int same = 0, around = 0;
        for (const auto& one : all) {
            const std::string* other = get(one);
            if (!other) continue;
            same += *other == network;
            around += wide(*other) == wide(network);
        }
        return same >= most || around >= most * 4;
    }
    ListState mayList(const Room& room) const {
        const Listing& l = room.listing;
        for (const std::string* text : {&l.title, &l.description, &l.board})  // A custom board's name can have any number in it.
            if (isOffensive(*text) || hasOddCharacters(*text) || hasContact(*text, text != &l.board)) return ListState::BadWords;
        const auto listed = [&](const auto& r) { return r.second->wantsList && r.second.get() != &room ? &r.second->network : nullptr; };
        if (static_cast<size_t>(std::count_if(rooms.begin(), rooms.end(), [&](const auto& r) { return listed(r) != nullptr; })) >= kMaxListedRooms) return ListState::ListFull;
        return isCrowded(rooms, room.network, config.listedPerNetwork, listed) ? ListState::TooManyRooms : ListState::On;
    }
    static std::string shownName(const std::string& name) { return isOffensive(name) || hasOddCharacters(name) || hasContact(name) ? "Player" : name; }
    void sendList(Connection& c) {
        std::vector<const Room*> shown;
        uint8_t older = 0, newer = 0;
        for (const auto& [code, room] : rooms) {
            if (!isShown(*room)) continue;
            if (room->build != c.build) ++(room->build < c.build ? older : newer);
            else if (shown.size() < kMaxListedRooms) shown.push_back(room.get());
        }
        std::sort(shown.begin(), shown.end(), [](const Room* a, const Room* b) { return a->listedAt > b->listedAt; });
        Writer w(Msg::RoomList);
        w.u8(older).u8(newer).u8(static_cast<uint8_t>(shown.size()));
        for (const Room* room : shown) {
            const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(now - room->listedAt).count();
            const Listing& l = room->listing;
            w.str(room->listId).u8(0).u8(static_cast<uint8_t>(kMaxPlayers - std::count(room->players.begin(), room->players.end(), nullptr)));
            w.u8(room->maxPlayers).u16(static_cast<uint16_t>(std::min<long long>(minutes, 0xFFFF))).str(l.title).str(l.description);
            w.u8(static_cast<uint8_t>(l.boardKind)).str(l.board).u8(l.mods).u16(l.seconds);
            for (const Connection* p : room->players) if (p) w.str(shownName(p->name));
        }
        send(c, w);
    }

    std::string newCode() {
        std::uniform_int_distribution<size_t> pick(0, std::char_traits<char>::length(kCodeAlphabet) - 1);
        for (;;) {
            std::string code;
            for (size_t i = 0; i < kCodeLength; ++i) code.push_back(kCodeAlphabet[pick(random)]);
            if (!rooms.count(code) && !watchCodes.count(code)) return code;
        }
    }

    bool triedTooOften(const std::string& network) { return tooOften(wrongCodes, network, config.wrongCodesPerMinute); }
    // Counts this one too, unless there is no limit.
    bool oneMore(Tries& tries, const std::string& network, int most) {
        if (most <= 0) return true;
        if (tooOften(tries, network, most)) return false;
        tries[network].push_back(now);
        return true;
    }
    bool tooOften(Tries& tries, const std::string& network, int most) {
        auto it = tries.find(network);
        if (it == tries.end()) return false;
        while (!it->second.empty() && now - it->second.front() > Ms(60'000)) it->second.pop_front();
        if (it->second.empty()) {
            tries.erase(it);
            return false;
        }
        return it->second.size() >= static_cast<size_t>(most);
    }

    void enter(Connection& c, Room& room, uint8_t id, bool fromList = false) {
        c.room = &room;
        c.id = id;
        if (!c.watcher) listChanged = true;
        (c.watcher ? room.watchers[id] : room.players[id]) = &c;
        if (!c.watcher) {
            room.names[id] = c.name;
            room.networks[id] = c.network;
            if (!room.id.empty()) room.seatIds[id] = id == kHostId ? room.id : c.key.empty() ? std::string() : idOf(c.key);
        }
        if (c.watcher && room.watching == Watching::Ask) {
            c.asking = true;
            send(c, Writer(Msg::WaitForHost));
            if (room.players[kHostId]) send(*room.players[kHostId], Writer(Msg::WatcherAsks).u8(id).str(c.name));
            return;
        }
        tellWhoIsHere(c, room, fromList);
    }
    void tellWhoIsHere(Connection& c, Room& room, bool fromList = false) {
        const uint8_t id = c.id;
        uint8_t others = 0;
        const auto isOther = [&](uint8_t i) { return (room.players[i] && room.players[i] != &c) || room.away[i]; };
        for (uint8_t i = 0; i < kMaxPlayers; ++i) others = static_cast<uint8_t>(others + isOther(i));
        Writer w(Msg::RoomJoined);
        w.str(c.watcher ? c.code : fromList ? std::string() : room.code).u8(id).u8(room.maxPlayers).u8(others);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) if (isOther(i)) w.u8(i).str(room.names[i]);
        send(c, w);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) if (room.away[i] && !c.key.empty()) send(c, Writer(Msg::PlayerAway).u8(i));
        if (!room.id.empty() && !c.key.empty() && (c.watcher || id != kHostId)) send(c, Writer(Msg::RoomId).raw(fromHex(room.id).data(), 32));
        if (!c.watcher) tellAll(room, Writer(Msg::PlayerJoined).u8(id).str(c.name), &c);
        else if (room.players[kHostId]) send(*room.players[kHostId], Writer(Msg::WatcherJoined).u8(id).str(c.name));
        if (!c.watcher && id != kHostId && !room.seatIds[id].empty() && room.players[kHostId])
            send(*room.players[kHostId], Writer(Msg::SeatKey).u8(id).raw(fromHex(room.seatIds[id]).data(), 32));
    }
    static Bytes fromHex(const std::string& text) {
        const auto digit = [](char d) { return static_cast<uint8_t>(d <= '9' ? d - '0' : d - 'a' + 10); };
        Bytes out;
        for (size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(static_cast<uint8_t>(digit(text[i]) << 4 | digit(text[i + 1])));
        return out;
    }

    size_t connectionsFrom(const std::string& network) const {
        return static_cast<size_t>(std::count_if(connections.begin(), connections.end(), [&](const auto& c) { return !c->crowd && c->network == network; }));
    }
    size_t crowdFrom(const std::string& network) const {
        return static_cast<size_t>(std::count_if(connections.begin(), connections.end(), [&](const auto& c) { return c->crowd && !c->closing && c->network == network; }));
    }
    // What a host says to many phones becomes many times as much.
    bool mayTell(Room& room, size_t bytes) {
        if (!room.crowd()) return true;
        const double burst = static_cast<double>(config.crowdBurstBytes);
        if (room.budgetAt == Time{}) room.budget = burst;
        else room.budget = std::min(burst, room.budget + std::chrono::duration<double>(now - room.budgetAt).count() * static_cast<double>(config.crowdBytesPerSecond));
        room.budgetAt = now;
        room.budget -= static_cast<double>(bytes);
        return room.budget >= 0;
    }

    // A browser asks for the page, or for something else.
    void answerBrowser(Connection& c, const std::string& status, const WebFile* file) {
        const std::string head = "HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " + std::to_string(file ? file->data.size() : 0) +
            (file ? "\r\nContent-Type: " + file->type + "\r\nCache-Control: no-cache" : std::string()) +
            "\r\nContent-Security-Policy: default-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"
            "\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n\r\n";
        c.out.insert(c.out.end(), head.begin(), head.end());
        if (file) c.out.insert(c.out.end(), file->data.begin(), file->data.end());
        c.closing = true;
        c.closeBy = now + Ms(30'000);  // The page is small, but so may be the connection.
        flush(c);
    }

    static bool readFeatures(const std::string& digits, int& features) {
        if (digits.empty() || digits.size() > 3 || digits.find_first_not_of("0123456789") != std::string::npos) return false;
        features = std::stoi(digits) & kServerFeatures;
        return true;
    }

    // Something like: GET /v2/join/ABC234 HTTP/1.1
    void onRequest(Connection& c, const ws::Head& head) {
        const size_t a = head.first.find(' '), b = head.first.find(' ', a + 1);
        const std::string path = b == std::string::npos ? std::string() : head.first.substr(a + 1, b - a - 1);
        if (!config.behindProxy && !toldAboutProxy && !head.get("x-forwarded-for").empty()) {
            toldAboutProxy = true;
            log("There seems to be a web server in front of this one. Then --behind-proxy is needed, or all players count as one.");
        }
        if (config.behindProxy) {
            const std::string& all = head.get("x-forwarded-for");  // The last one is what the server in front saw itself.
            const std::string from = net::networkOf(all.substr(all.find_last_of(", ") + 1));
            if (!from.empty()) c.network = from;
            if (connectionsFrom(c.network) > config.maxConnectionsPerNetwork) return answerBrowser(c, "429 Too Many Requests", nullptr);
        }
        if (head.first.rfind("GET ", 0) != 0) return refuse(c, ErrorCode::BadMessage);
        if (!ws::contains(head.get("upgrade"), "websocket")) {
            if (config.files.empty()) return refuse(c, ErrorCode::BadMessage);
            const std::string wanted = path.substr(0, path.find('?'));
            const auto file = std::find_if(config.files.begin(), config.files.end(), [&](const WebFile& f) { return f.path == wanted; });
            return file == config.files.end() ? answerBrowser(c, "404 Not Found", nullptr) : answerBrowser(c, "200 OK", &*file);
        }
        if (head.get("sec-websocket-key").empty()) return refuse(c, ErrorCode::BadMessage);
        // A browser says which site a page is from. Only our own page may connect, and only as a phone.
        if (const std::string& origin = head.get("origin"); !origin.empty()) {
            const size_t host = origin.find("://");
            const bool phone = path.rfind("/v" + std::to_string(kProtocolVersion) + "/phone/", 0) == 0;
            if (!phone || host == std::string::npos || origin.substr(host + 3) != head.get("host")) return answerBrowser(c, "403 Forbidden", nullptr);
        }
        const std::string answer = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                                   ws::answerTo(head.get("sec-websocket-key")) + "\r\n\r\n";
        c.out.insert(c.out.end(), answer.begin(), answer.end());
        c.upgraded = true;

        const std::string version = "/v" + std::to_string(kProtocolVersion);
        if (path.rfind(version + "/", 0) != 0)
            return refuse(c, path.rfind("/v", 0) == 0 ? ErrorCode::WrongVersion : ErrorCode::BadMessage);
        const std::string where = path.substr(version.size());
        if (where == "/rooms") {
            if (!config.list) return refuse(c, ErrorCode::BadMessage);  // As from a relay that has no list.
            if (!oneMore(joined, c.network, config.joinsPerMinute)) return refuse(c, ErrorCode::TooManyTries);
            const std::string& digits = head.get("x-game-build");
            if (digits.empty() || digits.size() > 10 || digits.find_first_not_of("0123456789") != std::string::npos || std::stoull(digits) > UINT32_MAX) return refuse(c, ErrorCode::BadMessage);
            const auto readers = [](const auto& r) { return r->reader && !r->closing ? &r->network : nullptr; };
            if (isCrowded(connections, c.network, config.readersPerNetwork, readers)) return refuse(c, ErrorCode::TooManyTries);
            c.reader = true;
            c.build = static_cast<uint32_t>(std::stoull(digits));
            return sendList(c);
        }
        c.phone = where.rfind("/phone/", 0) == 0;
        c.watcher = where.rfind("/watch/", 0) == 0;
        uint32_t build = 0;
        if (!c.phone) {
            const std::string& digits = head.get("x-game-build");
            if (!ws::unescape(head.get("x-player-name"), c.name) || !isValidName(c.name) || digits.empty() || digits.size() > 10 ||
                digits.find_first_not_of("0123456789") != std::string::npos || std::stoull(digits) > UINT32_MAX)
                return refuse(c, ErrorCode::BadMessage);
            build = static_cast<uint32_t>(std::stoull(digits));
            c.build = build;
            if (isRoomKey(head.get("x-room-key"))) c.key = head.get("x-room-key");
        }
        if (where.rfind("/return/", 0) == 0) return onReturn(c, where, head, build);
        if (where.rfind("/create?max=", 0) == 0) {
            const std::string& key = head.get("x-room-key");
            const std::string rest = where.substr(std::min<size_t>(where.size(), 13));
            if (where.size() < 13 || where[12] < '2' || where[12] > '0' + static_cast<int>(kMaxPlayers) || (!key.empty() && !isRoomKey(key)))
                return refuse(c, ErrorCode::BadMessage);
            if (!oneMore(made, c.network, config.roomsPerMinute)) return refuse(c, ErrorCode::TooManyTries);
            int features = -1;
            std::string wanted;
            if (rest.rfind("&features=", 0) == 0) {
                const std::string digits = rest.substr(10);
                if (!readFeatures(digits, features)) return refuse(c, ErrorCode::BadMessage);
            } else if (!rest.empty()) {
                if (rest.rfind("&code=", 0) != 0) return refuse(c, ErrorCode::BadMessage);
                const std::string code = normalizeCode(rest.substr(6));
                // In a header, because an older server would take it for a part of the code.
                if (const std::string& asked = head.get("x-room-features"); !asked.empty() && !readFeatures(asked, features)) return refuse(c, ErrorCode::BadMessage);
                const auto it = rooms.find(code);
                if (it != rooms.end() && !key.empty() && it->second->id.empty() && isSame(it->second->key, key)) return comeBack(c, *it->second, features >= 0);
                if (triedTooOften(c.network)) return refuse(c, ErrorCode::TooManyTries);
                if (it != rooms.end() || watchCodes.count(code) || key.empty() || !isCode(code)) {
                    wrongCodes[c.network].push_back(now);
                    return refuse(c, ErrorCode::NoSuchRoom);
                }
                wanted = code;  // We have restarted, or the room has waited for too long. Its phones know the code.
            }
            if (finishing || rooms.size() >= config.maxRooms) return refuse(c, ErrorCode::ServerFull);
            auto room = std::make_unique<Room>();
            room->code = wanted.empty() ? newCode() : wanted;
            room->phonesOnly = !wanted.empty();
            room->build = build;
            room->maxPlayers = static_cast<uint8_t>(where[12] - '0');
            room->key = key;
            room->network = c.network;
            room->openedAt = now;
            Room& ref = *room;
            rooms.emplace(ref.code, std::move(room));
            ref.features = static_cast<uint8_t>(std::max(features, 0) & (key.empty() ? ~kFeatureReturn : 0xFF));
            if ((ref.features & kFeatureReturn) != 0) ref.id = idOf(key);
            enter(c, ref, kHostId);
            if (features >= 0) send(c, Writer(Msg::Features).u8(ref.features));
            return log("room opened, " + std::to_string(rooms.size()) + " open");
        }
        const bool listed = where.rfind("/listed/", 0) == 0;
        if (!c.phone && !c.watcher && !listed && where.rfind("/join/", 0) != 0) return refuse(c, ErrorCode::BadMessage);
        if (const std::string& id = head.get("x-room"); c.watcher && !id.empty()) {
            // Comes back. This says nothing about codes to somebody who only guesses.
            if (!isRoomId(id)) return refuse(c, ErrorCode::BadMessage);
            if (!oneMore(returned, c.network, config.returnsPerMinute)) return refuse(c, ErrorCode::TooManyTries);
            Room* room = roomById(id);
            if (!room) return refuse(c, closed.count(id) ? ErrorCode::NoSuchRoom : ErrorCode::HostAway);
            if (!room->players[kHostId] || room->rebuilt) return refuse(c, ErrorCode::HostAway);
            const std::string code = normalizeCode(where.substr(7));
            const bool own = !room->watchCode.empty() && code == room->watchCode;
            if (!own && code != room->code && (room->oldCode.empty() || code != room->oldCode)) return refuse(c, ErrorCode::NoSuchRoom);
            return watch(c, *room, code, own, build);
        }
        if (triedTooOften(c.network)) return refuse(c, ErrorCode::TooManyTries);
        const std::string asked = where.substr(where.rfind('/') + 1);
        const std::string code = normalizeCode(asked);
        const auto own = c.watcher ? watchCodes.find(code) : watchCodes.end();
        const auto it = !listed ? rooms.find(own != watchCodes.end() ? own->second->code : code) : std::find_if(rooms.begin(), rooms.end(), [&](const auto& r) {
            return r.second->wantsList && r.second->listId == asked;
        });
        c.crowd = c.phone && it != rooms.end() && it->second->crowd();
        if (c.crowd ? !oneMore(crowds, c.network, config.crowdJoinsPerMinute) || crowdFrom(c.network) > config.maxCrowdPerNetwork : !oneMore(joined, c.network, config.joinsPerMinute))
            return refuse(c, ErrorCode::TooManyTries);
        if (it == rooms.end() && listed) return refuse(c, ErrorCode::NotListed);
        if (it == rooms.end()) {
            wrongCodes[c.network].push_back(now);
            return refuse(c, ErrorCode::NoSuchRoom);
        }
        Room& room = *it->second;
        if (c.watcher && !room.phonesOnly) return watch(c, room, code, own != watchCodes.end(), build);
        if (std::count(room.banned.begin(), room.banned.end(), c.network)) return refuse(c, ErrorCode::Removed);
        if (c.phone) {
            for (uint8_t id = 0; id < (room.crowd() ? kMaxPhones : kFewPhones); ++id)
                if (!room.phones[id]) {
                    c.room = &room;
                    c.id = id;
                    room.phones[id] = &c;
                    if (room.players[kHostId]) send(*room.players[kHostId], Writer(Msg::PhoneJoined).u8(id));
                    return;
                }
            return refuse(c, ErrorCode::RoomFull);
        }
        if (room.build != build) return refuse(c, ErrorCode::DifferentGame, room.build);
        if (room.locked || room.phonesOnly) return refuse(c, ErrorCode::RoomIsLocked);
        for (uint8_t id = 0; id < room.maxPlayers; ++id)
            if (!room.players[id]) return enter(c, room, id, listed);
        refuse(c, ErrorCode::RoomFull);
    }

    void watch(Connection& c, Room& room, const std::string& code, bool own, uint32_t build) {
        if (std::count(room.banned.begin(), room.banned.end(), c.network)) return refuse(c, ErrorCode::Removed);
        if (room.build != build) return refuse(c, ErrorCode::DifferentGame, room.build);
        if (!room.players[kHostId]) return refuse(c, ErrorCode::HostAway);
        if (room.watching == Watching::Nobody || (room.watching == Watching::OwnCode) != own) return refuse(c, ErrorCode::NoWatchers);
        c.code = code;
        for (uint8_t id = 0; id < kMaxWatchers; ++id)
            if (!room.watchers[id]) return enter(c, room, id);
        refuse(c, ErrorCode::RoomFull);
    }

    bool onMessage(Connection& c, const Bytes& message) {
        if (c.watcher) return false;
        Room& room = *c.room;
        Reader r(message.data(), message.size());
        const Msg type = static_cast<Msg>(r.u8());
        const auto players = room.players;
        if (type == Msg::Data) {
            const uint8_t to = r.u8();
            const Bytes data = r.rest();
            if (!r.ok() || data.size() > kMaxData || (to != kEveryone && to >= kMaxPlayers)) return false;
            if (c.id != kHostId && to != kEveryone) return false;  // Or it could tell each player something else.
            ++room.messages;
            size_t told = 0;
            if (to == kEveryone) told = tellAll(room, Writer(Msg::Data).u8(c.id).raw(data.data(), data.size()), &c);
            else if (players[to] && players[to] != &c) {
                send(*players[to], Writer(Msg::Data).u8(c.id).raw(data.data(), data.size()));
                told = 1;
            }
            room.bytes += told * data.size();
            return true;
        }
        if (c.id != kHostId) return false;
        switch (type) {
            case Msg::LockRoom:
                if (!isValidName(r.str(), kMaxBoardName) || !r.done()) return false;
                if (!room.locked) tellAll(room, Writer(Msg::RoomLocked));
                if (!room.locked) startMatch(room);
                room.locked = listChanged = true;
                return true;
            case Msg::UnlockRoom:
                if (!r.done()) return false;
                for (uint8_t id = 0; id < kMaxPlayers; ++id) if (room.away[id]) loseSeat(room, id);
                if (room.locked) tellAll(room, Writer(Msg::RoomUnlocked));
                room.locked = false;
                endMatch(room);
                listChanged = true;
                return true;
            case Msg::RemovePlayer: {
                const uint8_t id = r.u8();
                if (!r.done() || id == kHostId || id >= kMaxPlayers) return false;
                if (players[id]) refuse(*players[id], ErrorCode::Removed);
                else if (room.away[id]) loseSeat(room, id);
                return true;
            }
            case Msg::BanPlayer: {
                const uint8_t id = r.u8();
                if (!r.done() || id == kHostId || id >= kMaxPlayers) return false;
                if (!room.networks[id].empty()) room.banned.push_back(room.networks[id]);
                if (!players[id]) {
                    if (room.away[id]) loseSeat(room, id);
                    return true;
                }
                refuse(*players[id], ErrorCode::Removed);
                return true;
            }
            case Msg::ListRoom: {
                const uint8_t on = r.u8();
                Listing l;
                if (on == 1) {
                    l.title = r.str();
                    l.description = r.str();
                    l.boardKind = static_cast<BoardKind>(r.u8());
                    l.board = r.str();
                    l.mods = r.u8();
                    l.seconds = r.u16();
                }
                if (!r.done() || on > 1 || (on == 1 && !isValidListing(l))) return false;
                const bool was = room.wantsList;
                const Listing before = std::exchange(room.listing, std::move(l));
                const ListState answer = on != 1 || !config.list || finishing ? ListState::Off : mayList(room);
                if (answer == ListState::BadWords && was) room.listing = before;  // What others see stays as it was.
                room.wantsList = answer == ListState::On || (answer == ListState::BadWords && was);
                if (room.wantsList && !was) {
                    room.listId = newCode() + newCode();
                    room.listedAt = now;
                }
                listChanged = true;
                send(c, Writer(Msg::Listed).u8(static_cast<uint8_t>(answer)));
                return true;
            }
            case Msg::ToPhone: {
                const uint8_t to = r.u8();
                const Bytes text = r.rest();
                if (!r.ok() || text.size() > kMaxToPhone || (to != kEveryone && to >= kMaxPhones)) return false;
                const auto phones = room.phones;
                if (!mayTell(room, text.size() * (to == kEveryone ? static_cast<size_t>(std::count_if(phones.begin(), phones.end(), [](const Connection* p) { return p; })) : 1))) {
                    refuse(c, ErrorCode::TooMuchData);
                    return true;
                }
                for (Connection* p : phones) if (p && (to == kEveryone || to == p->id)) send(*p, ws::Text, text);
                return true;
            }
            case Msg::ToPhones: {
                if (!room.crowd()) return false;
                const auto phones = room.phones;
                while (!r.done()) {
                    Bytes to(r.u8()), text;
                    if (to.empty()) return false;
                    r.raw(to.data(), to.size());
                    if (const uint16_t size = r.u16(); size <= kMaxToPhone) text.resize(size);
                    else return false;
                    r.raw(text.data(), text.size());
                    if (!r.ok() || std::any_of(to.begin(), to.end(), [](uint8_t id) { return id >= kMaxPhones; })) return false;
                    if (!mayTell(room, to.size() * text.size())) {
                        refuse(c, ErrorCode::TooMuchData);
                        return true;
                    }
                    for (const uint8_t id : to) if (phones[id]) send(*phones[id], ws::Text, text);
                }
                return true;
            }
            case Msg::AllowWatchers: {
                const uint8_t allow = r.u8();
                if (!r.done() || allow > static_cast<uint8_t>(Watching::Ask)) return false;
                room.watching = static_cast<Watching>(allow);
                room.rebuilt = false;
                if (room.watching == Watching::OwnCode) {
                    if (room.watchCode.empty()) watchCodes[room.watchCode = newCode()] = &room;
                    send(c, Writer(Msg::WatchCode).str(room.watchCode));
                }
                const auto watchers = room.watchers;
                if (room.watching == Watching::Nobody) for (Connection* p : watchers) if (p) refuse(*p, ErrorCode::NoWatchers);
                return true;
            }
            case Msg::LetWatcherIn: {
                const uint8_t id = r.u8();
                if (!r.done() || id >= kMaxWatchers) return false;
                if (room.watchers[id] && std::exchange(room.watchers[id]->asking, false)) tellWhoIsHere(*room.watchers[id], room);
                return true;
            }
            case Msg::RemoveWatcher: {
                const uint8_t id = r.u8();
                if (!r.done() || id >= kMaxWatchers) return false;
                if (room.watchers[id]) refuse(*room.watchers[id], ErrorCode::Removed);
                return true;
            }
            case Msg::ToWatcher: {
                const uint8_t id = r.u8();
                const Bytes data = r.rest();
                if (!r.ok() || data.size() > kMaxData || id >= kMaxWatchers) return false;
                if (room.watchers[id] && !room.watchers[id]->asking) send(*room.watchers[id], Writer(Msg::Data).u8(c.id).raw(data.data(), data.size()));
                return true;
            }
            default: return false;
        }
    }

    void handle(Connection& c, const ws::Message& m) {
        if (m.opcode == ws::Ping) return send(c, ws::Pong, m.data);
        if (m.opcode == ws::Pong) return;
        if (m.opcode == ws::Close) {
            leaveRoom(c, m.data.size() >= 2 && (m.data[0] << 8 | m.data[1]) == 1000 ? Why::Goodbye : Why::Lost);
            ws::appendClose(c.out, 1000, false);
            c.closing = true;
            c.closeBy = now + Ms(2000);
            return flush(c);
        }
        if (c.reader) return refuse(c, ErrorCode::BadMessage);
        if (--c.messages < 0) return refuse(c, ErrorCode::TooMuchData);
        if (!c.phone) {
            if (m.opcode != ws::Binary || !onMessage(c, m.data)) refuse(c, ErrorCode::BadMessage);
        } else if (m.opcode != ws::Text || m.data.size() > kMaxFromPhone || !isValidText(std::string(m.data.begin(), m.data.end()))) {
            refuse(c, ErrorCode::BadMessage);
        } else if (Connection* host = c.room->players[kHostId]) {
            send(*host, Writer(Msg::FromPhone).u8(c.id).raw(m.data.data(), m.data.size()));
        }
    }

    void read(Connection& c) {
        uint8_t buffer[16 * 1024];
        // A few reads a round, so one busy player can't hold up the rest.
        for (int i = 0; i < 4 && !c.dead; ++i) {
            size_t got = 0;
            const net::Io r = net::receive(c.socket, buffer, sizeof(buffer), got);
            if (r == net::Io::WouldBlock) return;
            if (r == net::Io::Closed) { c.dead = true; return; }
            if (c.closing) continue;
            c.lastHeard = now;
            const double seconds = std::chrono::duration<double>(now - c.budgetAt).count();
            c.budgetAt = now;
            c.budget = std::min(c.budget + seconds * static_cast<double>(config.bytesPerSecond), static_cast<double>(config.burstBytes));
            const double rate = c.phone ? config.phoneMessagesPerSecond : config.messagesPerSecond;
            c.messages = std::min(c.messages + seconds * rate, rate * 4);
            c.budget -= static_cast<double>(got);
            if (c.budget < 0) { refuse(c, ErrorCode::TooMuchData); continue; }
            Bytes data(buffer, buffer + got);
            if (!c.upgraded) {
                c.head.insert(c.head.end(), data.begin(), data.end());
                ws::Head head;
                const ws::Result result = ws::takeHead(c.head, head);
                if (result == ws::Result::NeedMore) continue;
                if (result == ws::Result::Broken) { refuse(c, ErrorCode::BadMessage); continue; }
                onRequest(c, head);
                data = std::move(c.head);
                c.messages = (c.phone ? config.phoneMessagesPerSecond : config.messagesPerSecond) * 4;
            }
            c.in.append(data.data(), data.size());
            ws::Message m;
            while (!c.dead && !c.closing) {
                const auto result = c.in.next(m);
                if (result == ws::Result::NeedMore) break;
                if (result == ws::Result::Broken) { refuse(c, ErrorCode::BadMessage); break; }
                handle(c, m);
            }
        }
    }

    void acceptAll() {
        for (int i = 0; i < 32; ++i) {
            std::string network;
            const net::Socket s = net::acceptOne(listener, network);
            if (s == net::kNone) return;
            if (connections.size() >= config.maxConnections ||
                (!config.behindProxy && connectionsFrom(network) >= config.maxConnectionsPerNetwork)) {
                net::closeSocket(s);
                continue;
            }
            auto c = std::make_unique<Connection>();
            c->socket = s;
            c->network = std::move(network);
            c->opened = c->lastHeard = c->budgetAt = now;
            c->budget = static_cast<double>(config.burstBytes);
            connections.push_back(std::move(c));
        }
    }

    void sweep() {
        for (auto& c : connections) {
            if (c->dead) continue;
            if (c->closing) {
                if (now >= c->closeBy) c->dead = true;
            } else if ((!c->upgraded && now - c->opened > Ms(config.requestTimeoutMs)) ||
                       (!c->phone && now - c->lastHeard > Ms(config.silenceTimeoutMs))) {
                refuse(*c, ErrorCode::TimedOut);
            }
        }
        // Telling others that a player left can reveal another dead connection.
        for (bool again = true; again;) {
            again = false;
            for (auto& c : connections)
                if (c->dead && c->room) { leaveRoom(*c); again = true; }
        }
        for (auto it = rooms.begin(); it != rooms.end();) {
            Room& room = *it++->second;
            for (uint8_t id = 1; id < kMaxPlayers; ++id) if (room.away[id] && now >= room.awayUntil[id]) loseSeat(room, id);
            // While this server finishes, there may be a new one in its place, and whoever lost the connection arrives there.
            // So the others go there too, and the host makes the room again.
            const auto isElsewhere = [&](uint8_t id) { return room.away[id] && now >= room.awayUntil[id] - Ms(config.waitForPlayerMs) + Ms(config.moveAfterMs); };
            if (finishing && !room.stays && (isElsewhere(0) || isElsewhere(1) || isElsewhere(2) || isElsewhere(3))) {
                log("a match goes on elsewhere");
                close(room, ErrorCode::HostAway);
                continue;
            }
            if (room.away[kHostId] && now >= room.awayUntil[kHostId]) close(room);
            else if (room.waiting && now >= room.waitUntil) close(room);
            else if (now - room.openedAt >= Ms(config.longestRoomMs)) close(room, ErrorCode::TimedOut);
            else if (finishing && (room.waiting ? !hasPhones(room) : !room.locked && !room.phonesOnly)) close(room, ErrorCode::ServerFull);
        }
        // Fewer times when there are many to tell, or one host could keep the list sending.
        if (listChanged && now - listedAt >= Ms(config.listEveryMs)) {
            listChanged = false;
            listedAt = now;
            for (auto& c : connections) if (c->reader) sendList(*c);
        }
        for (auto& c : connections) if (c->dead) net::closeSocket(c->socket);
        connections.erase(std::remove_if(connections.begin(), connections.end(),
                                         [](const auto& c) { return c->dead; }),
                          connections.end());
        for (auto it = closed.begin(); it != closed.end();) it = now - it->second > Ms(config.waitForHostMs) ? closed.erase(it) : std::next(it);
        for (Tries* tries : {&wrongCodes, &made, &joined, &crowds, &returned, &rebuilt})
            for (auto it = tries->begin(); it != tries->end();)
                it = now - it->second.back() > Ms(60'000) ? tries->erase(it) : std::next(it);
    }
};

Server::Server(ServerConfig config) : impl_(std::make_unique<Impl>()) { impl_->config = std::move(config); }

Server::~Server() {
    for (auto& c : impl_->connections) net::closeSocket(c->socket);
    net::closeSocket(impl_->listener);
}

std::string Server::start() {
    std::string error;
    if (impl_->listener == net::kNone)
        impl_->listener = net::listenOn(impl_->config.bindAddress, impl_->config.port, error);
    return error;
}

uint16_t Server::port() const { return impl_->listener == net::kNone ? uint16_t{0} : net::localPort(impl_->listener); }
std::string localAddress() { return net::localAddress(); }
size_t Server::connectionCount() const { return impl_->connections.size(); }
size_t Server::roomCount() const { return impl_->rooms.size(); }

void Server::poll(int timeoutMs) {
    Impl& s = *impl_;
    if (s.listener == net::kNone) return;
    std::vector<net::PollFd> fds(s.connections.size() + 1);
    fds[0].fd = s.listener;
    fds[0].events = POLLIN;
    for (size_t i = 0; i < s.connections.size(); ++i) {
        const Connection& c = *s.connections[i];
        fds[i + 1].fd = c.socket;
        fds[i + 1].events = static_cast<short>(POLLIN | (c.out.empty() ? 0 : POLLOUT));
    }
    const int ready = net::pollAll(fds, timeoutMs);
    s.now = Clock::now();
    if (ready > 0) {
        for (size_t i = 1; i < fds.size(); ++i) {
            Connection& c = *s.connections[i - 1];
            if (fds[i].revents & POLLOUT) s.flush(c);
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) s.read(c);
            if (fds[i].revents & POLLNVAL) c.dead = true;
        }
        if (fds[0].revents & POLLIN) s.acceptAll();
    }
    s.sweep();
}

void Server::finishUp() {
    Impl& s = *impl_;
    s.now = Clock::now();
    s.finishing = s.listChanged = true;
    s.sweep();
}

void Server::run(const std::atomic<bool>& stop) {
    while (!stop) poll(250);
}

}  // namespace netplay
