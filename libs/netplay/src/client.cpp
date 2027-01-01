#include "netplay/client.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <deque>
#include <future>
#include <thread>

#include "socket.h"
#include "tls.h"
#include "websocket.h"

namespace netplay {
namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;
enum class State { Idle, Resolving, Connecting, Securing, Upgrading, Joining, InRoom, Browsing };

struct Url {
    bool secure = false;
    std::string host, path;
    uint16_t port = 0;
};

bool parse(const std::string& text, Url& out) {
    if (text.rfind("wss://", 0) == 0) out.secure = true;
    else if (text.rfind("ws://", 0) != 0) return false;
    const size_t from = out.secure ? 6 : 5;
    const size_t slash = std::min(text.find('/', from), text.size());
    std::string where = text.substr(from, slash - from);
    out.path = text.substr(slash);
    while (!out.path.empty() && out.path.back() == '/') out.path.pop_back();
    out.port = out.secure ? 443 : 80;
    const size_t colon = where.rfind(':');
    if (colon != std::string::npos && where.find(']', colon) == std::string::npos) {
        const std::string digits = where.substr(colon + 1);
        if (digits.empty() || digits.size() > 5 || digits.find_first_not_of("0123456789") != std::string::npos) return false;
        const int port = std::stoi(digits);
        if (port < 1 || port > 65535) return false;
        out.port = static_cast<uint16_t>(port);
        where.resize(colon);
    }
    if (where.size() > 2 && where.front() == '[' && where.back() == ']') where = where.substr(1, where.size() - 2);
    out.host = where;
    for (const char c : text) if (c <= ' ' || c > '~') return false;
    return !where.empty();
}

// Everything the server sends is treated as hostile: it may be someone else's, or broken into.
// More than a game that is busy for a minute can have waiting, if everyone sends as much as the server allows.
constexpr size_t kMaxWaitingEvents = 32 * 1024;
constexpr size_t kMaxWaitingBytes = 64 * 1024 * 1024;
constexpr size_t kMaxQueued = 4 * 1024 * 1024;     // To a server that has stopped reading.
constexpr size_t kMaxReadPerPoll = 256 * 1024;    // So that a flood can't hold up the picture.
}  // namespace

bool isEncrypted(const std::string& address) { return address.rfind("wss://", 0) == 0; }

std::string serverAddress(std::string typed) {
    typed.erase(0, std::min(typed.find_first_not_of(' '), typed.size()));
    typed.erase(typed.find_last_not_of(" /") + 1);
    for (char& c : typed) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    std::string scheme;
    for (const auto& [text, means] : {std::pair("ws://", "ws://"), std::pair("wss://", "wss://"), std::pair("http://", "ws://"), std::pair("https://", "wss://")})
        if (typed.rfind(text, 0) == 0) {
            scheme = means;
            typed.erase(0, std::strlen(text));
            break;
        }
    if (typed.size() > 250 || typed.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-_:[]") != std::string::npos) return {};
    // An IPv6 address needs brackets before a port.
    if (std::count(typed.begin(), typed.end(), ':') > 1 && typed[0] != '[') typed = "[" + typed + "]";
    Url url;
    if (!parse("ws://" + typed, url)) return {};
    const bool v6 = typed[0] == '[';
    if (v6 ? net::networkOf(url.host).empty() : url.host.find_first_of(":[]") != std::string::npos) return {};
    const size_t end = v6 ? typed.find(']') + 1 : typed.find(':');
    const bool hasPort = end < typed.size();
    if (scheme.empty()) {
        const auto ends = [&](const char* with) { const size_t n = std::strlen(with); return url.host.size() > n && url.host.compare(url.host.size() - n, n, with) == 0; };
        const bool plain = v6 || url.host.find_first_not_of("0123456789.") == std::string::npos || url.host.find('.') == std::string::npos || ends(".local") ||
                           ends(".lan") || ends(".home") || ends(".internal") || ends(".home.arpa") || (hasPort && url.port == kDefaultPort);
        scheme = plain ? "ws://" : "wss://";
        if (plain && !hasPort) typed += ":" + std::to_string(kDefaultPort);
    }
    return scheme + typed;
}

std::string shortAddress(const std::string& address) {
    const size_t at = address.find("://");
    if (at == std::string::npos) return address;
    const std::string name = address.substr(at + 3), port = ":" + std::to_string(kDefaultPort);
    if (name.size() > port.size() && name.compare(name.size() - port.size(), port.size(), port) == 0)
        if (const std::string host = name.substr(0, name.size() - port.size()); serverAddress(host) == address) return host;
    return serverAddress(name) == address ? name : address;
}

struct Client::Impl {
    ClientConfig config;
    State state = State::Idle;
    Url url;
    net::Socket socket = net::kNone;
    std::unique_ptr<Tls> tls;
    std::future<std::vector<net::Address>> lookupResult;
    std::vector<net::Address> addresses;
    size_t nextAddress = 0;
    Clock::time_point attemptStarted, lastHeard, lastSent, lastPing;
    std::string request, key;
    Bytes head;
    ws::Reassembler in{false};
    Bytes out;
    size_t outStart = 0;
    std::deque<Event> events;
    size_t eventBytes = 0;
    uint8_t id = kEveryone;
    std::string code, wanted;  // The code of our room, and the one we asked for, if any.
    std::array<bool, kMaxPlayers> players{};
    std::array<bool, kMaxPhones> phones{};
    uint8_t features = 0;
    bool toldFeatures = false;
    std::array<bool, kMaxWatchers> watchers{}, asking{};
    bool watching = false;
    bool waiting = false;  // Until the host lets us in to watch.
    bool wantsList = false, joinsListed = false;
    RoomList list;
    ListState listState = ListState::Off;
    // What it takes to come back. It outlives the connection.
    struct Back {
        std::string server, name, key;
        std::string room;       // its ID; empty: there is no way back
        std::string code, watchCode;
        uint32_t build = 0;
        uint8_t id = kEveryone, most = 0;
        std::array<bool, kMaxPlayers> players{};
        std::array<std::string, kMaxPlayers> seats, names;    // on the host
        Clock::time_point opened;
    } back;
    bool returning = false;
    std::array<bool, kMaxPlayers> away{};

    void push(Event e) {
        eventBytes += e.text.size() + e.data.size();
        events.push_back(std::move(e));
    }

    void emit(Event::Type type, uint8_t player = 0, std::string text = {}) {
        Event e;
        e.type = type;
        e.player = player;
        e.text = std::move(text);
        push(std::move(e));
    }
    void reset() {
        tls.reset();
        net::closeSocket(socket);
        socket = net::kNone;
        state = State::Idle;
        in = ws::Reassembler(false);
        head.clear();
        out.clear();
        outStart = 0;
        addresses.clear();
        nextAddress = 0;
        lookupResult = {};
        id = kEveryone;
        code.clear();
        players = away = {};
        returning = false;
        phones = {};
        features = 0;
        toldFeatures = false;
        watchers = asking = {};
        watching = waiting = false;
        list = {};
        listState = ListState::Off;
    }
    // The detail is for logs.
    void closed(ErrorCode error, uint32_t hostBuild = 0, std::string detail = {}) {
        reset();
        Event e;
        e.text = std::move(detail);
        e.type = Event::Type::Closed;
        e.error = error;
        e.hostBuild = hostBuild;
        push(std::move(e));
    }

    net::Io transmit(const uint8_t* data, size_t size, size_t& sent) {
        return tls ? tls->transmit(data, size, sent) : net::transmit(socket, data, size, sent);
    }
    net::Io receive(uint8_t* buffer, size_t size, size_t& got) {
        return tls ? tls->receive(buffer, size, got) : net::receive(socket, buffer, size, got);
    }
    void write(ws::Opcode opcode, const Bytes& message) {
        ws::append(out, opcode, message.data(), message.size(), true);
        lastSent = Clock::now();
        flush();
    }
    void write(Writer& message) { write(ws::Binary, message.finish()); }
    void write(Writer&& message) { write(message); }
    // A failure here isn't reported yet: the reason may still be waiting to be read.
    void flush() {
        while (outStart < out.size()) {
            size_t sent = 0;
            if (transmit(out.data() + outStart, out.size() - outStart, sent) != net::Io::Done) break;
            outStart += sent;
        }
        if (outStart == out.size() || outStart > 64 * 1024) {
            out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(outStart));
            outStart = 0;
        }
    }

    bool open(const std::string& server, const std::string& where, const std::string& name, uint32_t build, const std::string& roomKey = {}, const std::string& more = {}) {
        Url parsed;
        if (!isValidName(name) || !parse(server, parsed) || (parsed.secure && !Tls::available())) return false;
        reset();
        events.clear();
        eventBytes = 0;
        watching = where.rfind("/watch/", 0) == 0;
        wanted = watching ? where.substr(7) : where.rfind("/join/", 0) == 0 ? where.substr(6) : std::string();
        wantsList = where == "/rooms";
        joinsListed = where.rfind("/listed/", 0) == 0;
        url = parsed;
        key = ws::newKey();
        const bool six = url.host.find(':') != std::string::npos;
        request = "GET " + url.path + "/v" + std::to_string(kProtocolVersion) + where + " HTTP/1.1\r\nHost: " +
                  (six ? "[" + url.host + "]" : url.host) + (url.port == (url.secure ? 443 : 80) ? "" : ":" + std::to_string(url.port)) +
                  "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " + key +
                  "\r\nUser-Agent: suit-yourself\r\nX-Player-Name: " + ws::escape(name) + "\r\nX-Game-Build: " + std::to_string(build) +
                  (roomKey.empty() ? "" : "\r\nX-Room-Key: " + roomKey) + more + "\r\n\r\n";
        // A plain thread, because a future from std::async would block when dropped.
        auto promise = std::make_shared<std::promise<std::vector<net::Address>>>();
        lookupResult = promise->get_future();
        std::thread([promise, host = url.host, port = url.port] { promise->set_value(net::resolve(host, port)); }).detach();
        state = State::Resolving;
        return true;
    }

    // A new room, as opposed to coming back.
    bool openNew(const std::string& server, const std::string& where, const std::string& name, uint32_t build, std::string roomKey = {}, const std::string& more = {}) {
        if (roomKey.empty() && (config.features & kFeatureReturn) != 0) roomKey = newRoomKey();
        if (!open(server, where, name, build, roomKey, more)) return false;
        back = {};
        back.server = server;
        back.name = name;
        back.key = roomKey;
        back.build = build;
        back.opened = Clock::now();
        return true;
    }
    bool comeBack() {
        if (state != State::Idle || back.room.empty()) return false;
        if (back.id == kEveryone) return open(back.server, "/watch/" + back.code, back.name, back.build, back.key, "\r\nX-Room: " + back.room);
        std::string where = "/return/" + back.room + "?seat=" + std::to_string(back.id), seats;
        if (!back.code.empty()) where += "&code=" + back.code;
        if (back.id == kHostId) {
            const auto age = std::chrono::duration_cast<std::chrono::minutes>(Clock::now() - back.opened).count();
            where += "&max=" + std::to_string(back.most) + "&age=" + std::to_string(std::min<long long>(age, 99'999)) + "&features=" + std::to_string(config.features);
            if (!back.watchCode.empty()) where += "&watch=" + back.watchCode;
            for (size_t i = 1; i < kMaxPlayers; ++i)
                if (back.players[i] && !back.seats[i].empty()) seats += (seats.empty() ? "" : ",") + std::to_string(i) + ":" + back.seats[i] + ":" + ws::escape(back.names[i]);
        }
        if (!open(back.server, where, back.name, back.build, back.key, seats.empty() ? "" : "\r\nX-Room-Seats: " + seats)) return false;
        returning = true;
        return true;
    }
    size_t mostPhones() const { return (features & kFeatureCrowd) != 0 ? kMaxPhones : kFewPhones; }
    static std::string hex(const Bytes& bytes) {
        std::string out;
        for (const uint8_t b : bytes) (out += "0123456789abcdef"[b >> 4]) += "0123456789abcdef"[b & 15];
        return out;
    }
    void forget(uint8_t player) {
        back.players[player] = false;
        back.seats[player].clear();
        back.names[player].clear();
    }

    void tryNextAddress() {
        net::closeSocket(socket);
        socket = net::kNone;
        while (nextAddress < addresses.size()) {
            socket = net::startConnect(addresses[nextAddress++]);
            if (socket != net::kNone) {
                attemptStarted = Clock::now();
                state = State::Connecting;
                return;
            }
        }
        closed(ErrorCode::CannotConnect);
    }
    void connected() {
        attemptStarted = Clock::now();
        if (url.secure) {
            tls = std::make_unique<Tls>();
            if (!tls->start(socket, url.host, config.caFile)) return closed(ErrorCode::NotSecure);
            state = State::Securing;
        } else {
            ask();
        }
    }
    void ask() {
        state = State::Upgrading;
        out.insert(out.end(), request.begin(), request.end());
        lastHeard = lastSent = Clock::now();
    }

    // Returns false for a message that no working server would send.
    bool handle(const Bytes& message) {
        if (message.empty()) return false;
        Reader r(message.data() + 1, message.size() - 1);
        const Msg type = static_cast<Msg>(message[0]);
        if (type == Msg::Error) {
            const ErrorCode error = static_cast<ErrorCode>(r.u8());
            const uint32_t hostBuild = r.u32();
            if (!r.ok()) return false;
            closed(error, hostBuild);
            return true;
        }
        if (wantsList) return type == Msg::RoomList && readList(r);
        if (type == Msg::WaitForHost) {
            if (!r.done() || state != State::Joining || !watching || waiting) return false;
            waiting = true;
            emit(Event::Type::WaitForHost);
            return true;
        }
        if ((type == (returning ? Msg::Returned : Msg::RoomJoined)) != (state == State::Joining)) return false;
        if (type == Msg::RoomJoined && returning) return false;
        switch (type) {
            case Msg::RoomJoined: {
                const std::string joined = r.str();
                const uint8_t self = r.u8();
                const uint8_t most = r.u8(), others = r.u8();
                if (!r.ok() || most > kMaxPlayers || (joinsListed ? !joined.empty() : !isCode(joined))) return false;
                if (watching) {
                    if (self >= kMaxWatchers || others == 0 || others > most || joined != wanted) return false;
                    state = State::InRoom;
                    waiting = false;
                    code = joined;
                    back.id = kEveryone;
                    back.code = joined;
                    back.room.clear();
                    emit(Event::Type::RoomJoined, kEveryone, joined);
                    for (uint8_t i = 0; i < others; ++i) if (!playerJoined(r)) return false;
                    return r.done() && players[kHostId];
                }
                if (self >= most || others >= most) return false;
                const bool asGuest = joinsListed || !wanted.empty();
                if (asGuest ? self == kHostId || others == 0 || (!wanted.empty() && joined != wanted) : self != kHostId || others != 0) return false;
                state = State::InRoom;
                id = self;
                code = joined;
                players[self] = back.players[self] = true;
                back.id = self;
                back.code = joined;
                back.most = most;
                emit(Event::Type::RoomJoined, self, joined);
                for (uint8_t i = 0; i < others; ++i) if (!playerJoined(r)) return false;
                return r.done();
            }
            case Msg::Returned: {
                std::string now = r.str();
                const uint8_t self = r.u8(), most = r.u8(), here = r.u8(), gone = r.u8();
                if (!r.done() || !returning || self != back.id || most != back.most || (here & gone) != 0 || (here >> self & 1) == 0) return false;
                if (back.code.empty() ? !now.empty() : !isCode(now)) return false;
                for (uint8_t i = 0; i < 8; ++i)    // Nobody new can have come.
                    if (((here | gone) >> i & 1) != 0 && (i >= kMaxPlayers || !back.players[i])) return false;
                returning = false;
                state = State::InRoom;
                id = self;
                code = back.code = now;
                const auto before = back.players;
                players = before;
                emit(Event::Type::Returned, self, std::move(now));
                for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                    if (!before[i]) continue;
                    away[i] = (gone >> i & 1) != 0;
                    if (away[i]) emit(Event::Type::PlayerAway, i);
                    if (((here | gone) >> i & 1) != 0) continue;
                    players[i] = false;
                    forget(i);
                    emit(Event::Type::PlayerLeft, i);
                }
                return true;
            }
            case Msg::PlayerAway:
            case Msg::PlayerBack: {
                const uint8_t player = r.u8();
                const bool goes = type == Msg::PlayerAway;
                if (!r.done() || (config.features & kFeatureReturn) == 0 || player == id || player >= kMaxPlayers || !players[player] || away[player] == goes) return false;
                away[player] = goes;
                emit(goes ? Event::Type::PlayerAway : Event::Type::PlayerBack, player);
                return true;
            }
            case Msg::RoomId: {
                const Bytes room = r.rest();
                if (room.size() != 32 || (config.features & kFeatureReturn) == 0 || id == kHostId || !back.room.empty()) return false;
                back.room = hex(room);
                return true;
            }
            case Msg::SeatKey: {
                const uint8_t player = r.u8();
                const Bytes seat = r.rest();
                if (!r.ok() || seat.size() != 32 || (features & kFeatureReturn) == 0 || id != kHostId || player == id || player >= kMaxPlayers || !players[player]) return false;
                back.seats[player] = hex(seat);
                return true;
            }
            case Msg::Features: {
                const uint8_t known = r.u8();
                if (!r.done() || id != kHostId || config.features == 0 || toldFeatures || (known & ~config.features) != 0) return false;
                toldFeatures = true;
                features = known;
                if ((known & kFeatureReturn) != 0) back.room = idOf(back.key);
                emit(Event::Type::Features);
                return true;
            }
            case Msg::Listed: {
                const uint8_t now = r.u8();
                if (!r.done() || (features & kFeatureList) == 0 || now > static_cast<uint8_t>(ListState::BadWords)) return false;
                listState = static_cast<ListState>(now);
                emit(Event::Type::Listed);
                return true;
            }
            case Msg::PlayerJoined: return playerJoined(r) && r.done();
            case Msg::PlayerLeft: {
                const uint8_t player = r.u8();
                if (!r.done() || player == id || player >= kMaxPlayers || !players[player]) return false;
                players[player] = away[player] = false;
                forget(player);
                emit(Event::Type::PlayerLeft, player);
                return true;
            }
            case Msg::RoomLocked:
                if (!r.done()) return false;
                emit(Event::Type::RoomLocked);
                return true;
            case Msg::RoomUnlocked:
                if (!r.done()) return false;
                emit(Event::Type::RoomUnlocked);
                return true;
            case Msg::Data: {
                Event e;
                e.type = Event::Type::Data;
                e.player = r.u8();
                e.data = r.rest();
                if (!r.ok() || e.player == id || e.player >= kMaxPlayers || !players[e.player] || away[e.player] || e.data.size() > kMaxData) return false;
                push(std::move(e));
                return true;
            }
            case Msg::PhoneJoined:
            case Msg::PhoneLeft:
            case Msg::FromPhone: {
                const uint8_t phone = r.u8();
                const Bytes rest = r.rest();
                const std::string text(rest.begin(), rest.end());
                if (!r.ok() || id != kHostId || phone >= mostPhones() || phones[phone] != (type != Msg::PhoneJoined)) return false;
                if (type != Msg::FromPhone) {
                    if (!text.empty()) return false;
                    phones[phone] = type == Msg::PhoneJoined;
                } else if (text.size() > kMaxFromPhone || !isValidText(text)) {
                    return true;  // The phone's fault and not the server's, so the match goes on without it.
                }
                emit(type == Msg::PhoneJoined ? Event::Type::PhoneJoined : type == Msg::PhoneLeft ? Event::Type::PhoneLeft : Event::Type::PhoneText, phone, text);
                return true;
            }
            case Msg::WatchCode: {
                std::string own = r.str();
                if (!r.done() || id != kHostId || !isCode(own)) return false;
                back.watchCode = own;
                emit(Event::Type::WatchCode, 0, std::move(own));
                return true;
            }
            case Msg::WatcherAsks:
            case Msg::WatcherJoined:
            case Msg::WatcherLeft: {
                const bool joins = type != Msg::WatcherLeft;
                const uint8_t watcher = r.u8();
                std::string name = joins ? r.str() : std::string();
                if (!r.done() || id != kHostId || watcher >= kMaxWatchers) return false;
                if (watchers[watcher] == joins && !(type == Msg::WatcherJoined && asking[watcher])) return false;
                watchers[watcher] = joins;
                asking[watcher] = type == Msg::WatcherAsks;
                if (joins && !isValidName(name)) name = "?";
                emit(asking[watcher] ? Event::Type::WatcherAsks : joins ? Event::Type::WatcherJoined : Event::Type::WatcherLeft, watcher, std::move(name));
                return true;
            }
            default: return false;
        }
    }
    // One odd room mustn't hide the others, but a list that doesn't add up is the server's fault.
    bool readList(Reader& r) {
        RoomList next;
        next.olderGames = r.u8();
        next.newerGames = r.u8();
        const size_t count = r.u8();
        if (count > kMaxListedRooms) return false;
        for (size_t i = 0; i < count; ++i) {
            ListedRoom room;
            room.id = r.str();
            room.flags = r.u8();
            const uint8_t players = r.u8();
            room.maxPlayers = r.u8();
            room.minutes = r.u16();
            room.title = r.str();
            room.description = r.str();
            room.boardKind = static_cast<BoardKind>(r.u8());
            room.board = r.str();
            room.mods = r.u8();
            room.seconds = r.u16();
            if (!r.ok() || players == 0 || players > kMaxPlayers || room.maxPlayers > kMaxPlayers || players > room.maxPlayers || !isListId(room.id)) return false;
            for (uint8_t p = 0; p < players; ++p) {
                room.players.push_back(r.str());
                if (!isValidName(room.players.back())) room.players.back() = "?";
            }
            if (isValidListing(room)) next.rooms.push_back(std::move(room));
        }
        if (!r.done()) return false;
        list = std::move(next);
        state = State::Browsing;
        // The newest list is the only one that counts, so a server can't pile them up.
        if (events.empty() || events.back().type != Event::Type::RoomList) emit(Event::Type::RoomList);
        return true;
    }
    static bool isListId(const std::string& id) {
        return id.size() == kListIdLength && id.find_first_not_of(kCodeAlphabet) == std::string::npos;
    }
    bool playerJoined(Reader& r) {
        const uint8_t player = r.u8();
        std::string name = r.str();
        if (!r.ok() || player >= kMaxPlayers || players[player]) return false;
        players[player] = back.players[player] = true;
        if (!isValidName(name)) name = "?";  // One player's odd name mustn't throw out the others.
        back.names[player] = name;
        emit(Event::Type::PlayerJoined, player, std::move(name));
        return true;
    }

    void take(const uint8_t* data, size_t size) {
        if (state == State::Upgrading) {
            head.insert(head.end(), data, data + size);
            ws::Head answer;
            const ws::Result result = ws::takeHead(head, answer);
            if (result == ws::Result::NeedMore) return;
            if (result == ws::Result::Broken || answer.first.rfind("HTTP/1.1 101", 0) != 0 ||
                answer.get("sec-websocket-accept") != ws::answerTo(key))
                return closed(ErrorCode::CannotConnect);
            state = State::Joining;
            const Bytes rest = std::move(head);
            head.clear();
            return take(rest.data(), rest.size());
        }
        in.append(data, size);
        ws::Message m;
        ws::Result result;
        bool pinged = false;
        Bytes ping;  // Only the newest needs an answer, so many small ones can't keep us busy.
        while ((result = in.next(m)) == ws::Result::Ready) {
            if (events.size() > kMaxWaitingEvents || eventBytes > kMaxWaitingBytes || out.size() - outStart > kMaxQueued)
                return closed(ErrorCode::TooMuchData);
            if (m.opcode == ws::Ping) { pinged = true; ping = std::move(m.data); }
            else if (m.opcode == ws::Close) return closed(ErrorCode::ConnectionLost, 0, "the server closed it, code " + std::to_string(m.data.size() < 2 ? 1005 : m.data[0] << 8 | m.data[1]));
            else if (m.opcode != ws::Pong && (m.opcode != ws::Binary || !handle(m.data))) return closed(ErrorCode::BadMessage);
            if (state == State::Idle) return;
        }
        if (result == ws::Result::Broken) return closed(ErrorCode::BadMessage);
        if (pinged) write(ws::Pong, ping);
    }

    void read() {
        uint8_t buffer[16 * 1024];
        for (size_t total = 0; state != State::Idle && total < kMaxReadPerPoll;) {
            size_t got = 0;
            const net::Io r = receive(buffer, sizeof(buffer), got);
            if (r == net::Io::WouldBlock) return;
            if (r == net::Io::Closed) {
                const int system = net::lastError(), encryption = tls ? tls->lastError() : 0;
                return closed(state >= State::InRoom ? ErrorCode::ConnectionLost : ErrorCode::CannotConnect, 0,
                              "the line ended, system error " + std::to_string(system) + ", encryption " + std::to_string(encryption));
            }
            lastHeard = Clock::now();
            total += got;
            take(buffer, got);
        }
    }
};

Client::Client(ClientConfig config) : impl_(std::make_unique<Impl>()) { impl_->config = std::move(config); }
Client::~Client() { leave(); }

bool Client::create(const std::string& server, const std::string& name, uint32_t build, uint8_t maxPlayers,
                    const std::string& key, const std::string& code) {
    if (maxPlayers < 2 || maxPlayers > kMaxPlayers || (key.empty() ? !code.empty() : !isRoomKey(key)) || (!code.empty() && !isCode(code))) return false;
    return impl_->openNew(server, "/create?max=" + std::to_string(maxPlayers) + (!code.empty() ? "&code=" + code : impl_->config.features ? "&features=" + std::to_string(impl_->config.features) : ""), name, build, key,
                          !code.empty() && impl_->config.features ? "\r\nX-Room-Features: " + std::to_string(impl_->config.features) : "");
}
bool Client::join(const std::string& server, const std::string& typed, const std::string& name, uint32_t build) {
    const std::string code = normalizeCode(typed);
    return isCode(code) && impl_->openNew(server, "/join/" + code, name, build);
}
bool Client::watch(const std::string& server, const std::string& typed, const std::string& name, uint32_t build) {
    const std::string code = normalizeCode(typed);
    return isCode(code) && impl_->openNew(server, "/watch/" + code, name, build);
}
bool Client::browse(const std::string& server, uint32_t build) { return impl_->openNew(server, "/rooms", "-", build); }
bool Client::joinListed(const std::string& server, const std::string& id, const std::string& name, uint32_t build) {
    return Impl::isListId(id) && impl_->openNew(server, "/listed/" + id, name, build);
}
void Client::leave() {
    Impl& c = *impl_;
    if (c.state >= State::Joining) {
        ws::appendClose(c.out, 1000, true);
        c.flush();
    }
    c.reset();
    c.back = {};
}
bool Client::canComeBack() const { return impl_->state == State::Idle && !impl_->back.room.empty(); }
bool Client::comeBack() { return impl_->comeBack(); }

void Client::lockRoom(const std::string& board) {
    if (isHost()) impl_->write(Writer(Msg::LockRoom).str(isValidName(board, kMaxBoardName) ? board : "?"));
}
void Client::unlockRoom() { if (isHost()) impl_->write(Writer(Msg::UnlockRoom)); }
void Client::removePlayer(uint8_t player) {
    if (!isHost() || player == kHostId || player >= kMaxPlayers) return;
    impl_->back.seats[player].clear();    // Not to be let in again, whatever happens to the server now.
    impl_->write(Writer(Msg::RemovePlayer).u8(player));
}
bool Client::banPlayer(uint8_t player) {
    if (!isHost() || (features() & kFeatureList) == 0 || player == kHostId || player >= kMaxPlayers) return false;
    impl_->back.seats[player].clear();
    impl_->write(Writer(Msg::BanPlayer).u8(player));
    return true;
}
bool Client::listRoom(const Listing& l) {
    if (!isHost() || (features() & kFeatureList) == 0 || !isValidListing(l)) return false;
    impl_->write(Writer(Msg::ListRoom).u8(1).str(l.title).str(l.description).u8(static_cast<uint8_t>(l.boardKind)).str(l.board).u8(l.mods).u16(l.seconds));
    return true;
}
bool Client::unlistRoom() {
    if (!isHost() || (features() & kFeatureList) == 0) return false;
    impl_->write(Writer(Msg::ListRoom).u8(0));
    return true;
}
bool Client::sendToPhone(uint8_t phone, const std::string& text) {
    if (!isHost() || text.size() > kMaxToPhone || (phone != kEveryone && phone >= impl_->mostPhones()) || !isValidText(text)) return false;
    impl_->write(Writer(Msg::ToPhone).u8(phone).raw(text.data(), text.size()));
    return true;
}
bool Client::sendToPhones(const std::vector<PhoneText>& texts) {
    if (!isHost() || (features() & kFeatureCrowd) == 0) return false;
    Writer all(Msg::ToPhones);
    size_t size = 0;
    for (const auto& [phones, text] : texts) {
        size += 3 + phones.size() + text.size();
        if (phones.empty() || phones.size() > kMaxPhones || std::any_of(phones.begin(), phones.end(), [](uint8_t id) { return id >= kMaxPhones; }) ||
            text.size() > kMaxToPhone || size > kMaxData || !isValidText(text)) return false;
        all.u8(static_cast<uint8_t>(phones.size())).raw(phones.data(), phones.size()).u16(static_cast<uint16_t>(text.size())).raw(text.data(), text.size());
    }
    if (size > 0) impl_->write(all);
    return true;
}
void Client::allowWatchers(Watching who) { if (isHost() && (features() & kFeatureWatch) != 0) impl_->write(Writer(Msg::AllowWatchers).u8(static_cast<uint8_t>(who))); }
void Client::letWatcherIn(uint8_t watcher) {
    if (isHost() && watcher < kMaxWatchers && impl_->asking[watcher]) impl_->write(Writer(Msg::LetWatcherIn).u8(watcher));
}
void Client::removeWatcher(uint8_t watcher) {
    if (isHost() && watcher < kMaxWatchers) impl_->write(Writer(Msg::RemoveWatcher).u8(watcher));
}
bool Client::sendToWatcher(uint8_t watcher, const void* data, size_t size) {
    if (!isHost() || size > kMaxData || watcher >= kMaxWatchers) return false;
    impl_->write(Writer(Msg::ToWatcher).u8(watcher).raw(data, size));
    return true;
}
bool Client::send(uint8_t to, const void* data, size_t size) {
    if (!inRoom() || isWatching() || size > kMaxData || (!isHost() && to != kEveryone) || (to != kEveryone && to >= kMaxPlayers)) return false;
    impl_->write(Writer(Msg::Data).u8(to).raw(data, size));
    return true;
}

void Client::poll() {
    Impl& c = *impl_;
    if (c.state == State::Resolving) {
        if (c.lookupResult.wait_for(Ms(0)) != std::future_status::ready) return;
        c.addresses = c.lookupResult.get();
        c.tryNextAddress();
    }
    if (c.state == State::Connecting) {
        std::vector<net::PollFd> fd(1);
        fd[0].fd = c.socket;
        fd[0].events = POLLOUT;
        if (net::pollAll(fd, 0) > 0) {
            if ((fd[0].revents & (POLLERR | POLLNVAL)) || !net::connectFinished(c.socket)) return c.tryNextAddress();
            c.connected();
        } else if (Clock::now() - c.attemptStarted > Ms(c.config.connectTimeoutMs)) {
            return c.tryNextAddress();
        }
    }
    if (c.state == State::Securing) {
        const net::Io r = c.tls->handshake();
        if (r == net::Io::Closed) return c.closed(c.tls->refused() ? ErrorCode::NotSecure : ErrorCode::CannotConnect);
        if (r == net::Io::Done) c.ask();
    }
    if (c.state >= State::Upgrading) {
        c.flush();
        c.read();
    }
    const auto now = Clock::now();
    if (c.state >= State::Securing && c.state <= State::Joining && !c.waiting && now - c.attemptStarted > Ms(c.config.answerTimeoutMs))
        return c.closed(ErrorCode::TimedOut);
    if (c.state < State::InRoom && !c.waiting) return;
    if (now - c.lastHeard > Ms(c.config.silenceTimeoutMs)) return c.closed(ErrorCode::TimedOut);
    // The server answers these without waking the room, so they cost nothing.
    // Who only talks and hears nothing needs one too, or a living connection would look dead.
    if (now - c.lastSent > Ms(c.config.pingEveryMs) || now - c.lastHeard > Ms(c.config.pingEveryMs * 3 / 2)) {
        if (now - c.lastPing <= Ms(std::min(c.config.pingEveryMs, 5'000))) return;
        c.lastPing = now;
        c.write(ws::Ping, {});
    }
}

bool Client::nextEvent(Event& out) {
    if (impl_->events.empty()) return false;
    out = std::move(impl_->events.front());
    impl_->events.pop_front();
    impl_->eventBytes -= out.text.size() + out.data.size();
    return true;
}

bool Client::isBusy() const { return impl_->state != State::Idle; }
bool Client::inRoom() const { return impl_->state == State::InRoom; }
bool Client::isHost() const { return inRoom() && impl_->id == kHostId; }
bool Client::isWatching() const { return inRoom() && impl_->watching; }
uint8_t Client::playerId() const { return impl_->id; }
const std::string& Client::roomCode() const { return impl_->code; }
uint8_t Client::features() const { return impl_->features; }
const RoomList& Client::roomList() const { return impl_->list; }
ListState Client::listState() const { return impl_->listState; }
size_t Client::queuedBytes() const { return impl_->out.size() - impl_->outStart; }

}  // namespace netplay
