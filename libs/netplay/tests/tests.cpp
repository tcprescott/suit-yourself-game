// Runs a real server and real clients over this machine's own network, all on
// one thread. Slow connections go through a small link that delays the bytes,
// limits their rate and cuts them into odd pieces.
//
// With --relay PORT, the clients use the Cloudflare relay running on that port
// (see /relay) in place of our own server. Tests of the server's settings are
// left out then. tls.sh tests encryption.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <thread>
#include <tuple>

#include "netplay/client.h"
#include "netplay/delivery.h"
#include "netplay/fair.h"
#include "netplay/server.h"
#include "socket.h"
#include "websocket.h"
#include "words.h"

using namespace netplay;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Ms = std::chrono::milliseconds;
using Type = Event::Type;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static uint16_t relayPort = 0;

// One slow connection between a client and the server.
struct SlowLink {
    struct Chunk { Clock::time_point due; Bytes data; size_t at = 0; };
    struct Way { std::deque<Chunk> queue; Clock::time_point freeAt; bool ended = false; };
    net::Socket listener, a = net::kNone, b = net::kNone;
    uint16_t port, target;
    int delayMs, bytesPerSecond;
    bool frozen = false;
    Way up, down;
    std::mt19937 rng{7};

    SlowLink(uint16_t target_, int delay, int rate) : target(target_), delayMs(delay), bytesPerSecond(rate) {
        std::string error;
        listener = net::listenOn("127.0.0.1", 0, error);
        port = net::localPort(listener);
    }
    ~SlowLink() { cut(); net::closeSocket(listener); }
    void cut() {
        net::closeSocket(a);
        net::closeSocket(b);
        a = b = net::kNone;
        up = down = {};
    }
    void move(net::Socket from, net::Socket to, Way& way) {
        const auto now = Clock::now();
        uint8_t buffer[700];
        while (!way.ended && way.queue.size() < 200) {
            size_t got = 0;
            const net::Io r = net::receive(from, buffer, 1 + rng() % sizeof(buffer), got);
            if (r == net::Io::Closed) way.ended = true;  // What it said last still arrives.
            if (r != net::Io::Done) break;
            way.freeAt = std::max(way.freeAt, now) + std::chrono::microseconds(got * 1000000 / static_cast<size_t>(bytesPerSecond));
            way.queue.push_back({way.freeAt + Ms(delayMs), Bytes(buffer, buffer + got)});
        }
        while (!way.queue.empty() && way.queue.front().due <= now) {
            Chunk& c = way.queue.front();
            size_t sent = 0;
            const net::Io r = net::transmit(to, c.data.data() + c.at, c.data.size() - c.at, sent);
            if (r == net::Io::Closed) return cut();
            if (r == net::Io::WouldBlock) return;
            c.at += sent;
            if (c.at == c.data.size()) way.queue.pop_front();
        }
        if (way.ended && way.queue.empty()) cut();
    }
    void pump() {
        if (a == net::kNone) {
            std::string from;
            a = net::acceptOne(listener, from);
            if (a == net::kNone) return;
            b = net::startConnect(net::resolve("127.0.0.1", target).at(0));
        }
        if (frozen) return;
        move(a, b, up);
        if (a != net::kNone) move(b, a, down);
    }
};

struct Peer {
    Client client;
    std::string name;
    uint16_t port = 0;  // Of a slow link.
    std::vector<Event> seen;
    std::function<void(const Event&)> onEvent;
    explicit Peer(ClientConfig c = {}) : client(c) {}
    int count(Type t) const {
        int n = 0;
        for (const Event& e : seen) n += e.type == t;
        return n;
    }
    ErrorCode error() const {
        for (size_t i = seen.size(); i--;) if (seen[i].type == Type::Closed) return seen[i].error;
        return ErrorCode::None;
    }
};

struct World {
    ServerConfig config;
    std::unique_ptr<Server> server;
    std::vector<std::unique_ptr<Peer>> peers;
    std::vector<std::unique_ptr<SlowLink>> links;

    static ServerConfig local(ServerConfig c) { c.bindAddress = "127.0.0.1"; return c; }
    explicit World(ServerConfig c = {}) : config(local(c)) { start(); }
    void start() {
        server = std::make_unique<Server>(config);
        CHECK(server->start().empty());
        config.port = server->port();
    }
    // As when it crashes, or its computer restarts: nothing is said, and nothing is left of it.
    void crash() { server.reset(); }

    uint16_t port() const { return relayPort ? relayPort : config.port; }
    Peer& add(ClientConfig c = {}) {
        peers.push_back(std::make_unique<Peer>(c));
        peers.back()->name = "Player " + std::to_string(peers.size());
        return *peers.back();
    }
    Peer& slow(int delayMs, int rate, ClientConfig c = {}) {
        links.push_back(std::make_unique<SlowLink>(port(), delayMs, rate));
        Peer& p = add(c);
        p.port = links.back()->port;
        return p;
    }
    std::string url(const Peer& p) const { return "ws://127.0.0.1:" + std::to_string(p.port ? p.port : port()); }
    void step() {
        if (server) server->poll(1);
        else std::this_thread::sleep_for(Ms(1));
        for (auto& l : links) l->pump();
        for (auto& p : peers) {
            p->client.poll();
            Event e;
            while (p->client.nextEvent(e)) {
                p->seen.push_back(e);
                if (p->onEvent) p->onEvent(e);
            }
        }
    }
    bool until(const std::function<bool()>& done, int ms = 20'000) {
        const auto end = Clock::now() + Ms(ms);
        while (!done()) {
            if (Clock::now() > end) return false;
            step();
        }
        return true;
    }
    void settle(int ms = 60) {
        const auto end = Clock::now() + Ms(relayPort ? ms * 3 : ms);
        while (Clock::now() < end) step();
    }
    std::string open(Peer& host, uint8_t players = 4) {
        CHECK(host.client.create(url(host), host.name, 100, players));
        CHECK(until([&] { return !host.client.isBusy() || host.client.inRoom(); }));
        CHECK(host.client.inRoom());
        return host.client.roomCode();
    }
    void join(Peer& p, const std::string& code) {
        CHECK(p.client.join(url(p), code, p.name, 100));
        CHECK(until([&] { return !p.client.isBusy() || p.client.inRoom(); }));
        CHECK(p.client.inRoom());
    }
    ErrorCode refused(Peer& p, const std::string& code, uint32_t build = 100) {
        const int before = p.count(Type::Closed);
        CHECK(p.client.join(url(p), code, p.name, build));
        CHECK(until([&] { return p.count(Type::Closed) > before; }));
        return p.error();
    }
};

// A stand-in for the game. Like the original, every player runs the whole game
// and only decisions travel: a guest says it to everyone, and it counts when the
// host repeats it.
// The host plays for anyone who has left and rolls the dice.
struct FakeGame {
    enum : uint8_t { Decision = 1, Snapshot = 2 };
    static constexpr size_t kStateWords = 8000;  // 32 KB, well over the original's limit.
    Client& net;
    std::vector<uint32_t> state = std::vector<uint32_t>(kStateWords, 1);
    uint32_t turn = 0, turns, askedFor = UINT32_MAX;
    std::array<bool, 4> human{true, true, true, true};
    std::mt19937 dice{99};
    int snapshots = 0, wrong = 0;

    FakeGame(Client& c, uint32_t n) : net(c), turns(n) {}
    uint8_t whoseTurn() const { return static_cast<uint8_t>(turn % 4); }
    void apply(uint32_t value) {
        // Depends on every earlier decision, so one lost or swapped shows up.
        uint32_t h = state[turn % kStateWords] ^ value;
        for (size_t i = 0; i < 16; ++i) {
            h = (h ^ state[(turn * 31 + i * 997) % kStateWords]) * 16777619u;
            state[(turn * 17 + i * 499) % kStateWords] ^= h;
        }
        ++turn;
    }
    Bytes decision(uint32_t value) const {
        Bytes b(24);  // The size of the original's record.
        b[0] = Decision;
        std::memcpy(&b[4], &turn, 4);
        std::memcpy(&b[8], &value, 4);
        return b;
    }
    void hostDecides(uint32_t value) {
        const Bytes b = decision(value);
        net.send(kEveryone, b.data(), b.size());
        apply(value);
    }
    void update() {
        if (turn >= turns) return;
        if (net.isHost()) {
            // One step a frame, so CPU turns don't run in one burst.
            if (whoseTurn() == kHostId || !human[whoseTurn()]) hostDecides(static_cast<uint32_t>(dice()));
        } else if (net.inRoom() && whoseTurn() == net.playerId() && askedFor != turn) {
            askedFor = turn;
            const Bytes b = decision(turn * 2654435761u);
            net.send(kEveryone, b.data(), b.size());
        }
    }
    void onEvent(const Event& e) {
        if (e.type == Type::PlayerLeft && net.isHost()) {
            human[e.player] = false;
            Bytes b(5 + kStateWords * 4);
            b[0] = Snapshot;
            std::memcpy(&b[1], &turn, 4);
            std::memcpy(&b[5], state.data(), kStateWords * 4);
            CHECK(net.send(kEveryone, b.data(), b.size()));
        }
        if (e.type != Type::Data) return;
        if (e.data[0] == Snapshot) {
            ++snapshots;
            CHECK(e.data.size() == 5 + kStateWords * 4);
            std::memcpy(&turn, &e.data[1], 4);
            std::memcpy(state.data(), &e.data[5], kStateWords * 4);
            askedFor = UINT32_MAX;
            return;
        }
        uint32_t t, value;
        std::memcpy(&t, &e.data[4], 4);
        std::memcpy(&value, &e.data[8], 4);
        if (net.isHost()) {
            // After a snapshot a guest may answer the same turn twice.
            if (t == turn && e.player == whoseTurn()) hostDecides(value);
        } else if (e.player == kHostId) {  // Another guest's decision only counts once the host repeats it.
            if (t != turn) ++wrong;
            apply(value);
        }
    }
};

struct Match {
    std::vector<Peer*> players;
    std::vector<std::unique_ptr<FakeGame>> games;
    Match(World& w, std::vector<Peer*> p, uint32_t turns) : players(std::move(p)) {
        const std::string code = w.open(*players[0]);
        for (size_t i = 1; i < players.size(); ++i) w.join(*players[i], code);
        players[0]->client.lockRoom("Castle Trodain");
        CHECK(w.until([&] {
            for (Peer* q : players) if (!q->count(Type::RoomLocked)) return false;
            return true;
        }));
        for (Peer* q : players) {
            games.push_back(std::make_unique<FakeGame>(q->client, turns));
            FakeGame* g = games.back().get();
            q->onEvent = [g](const Event& e) { g->onEvent(e); };
        }
    }
    // Forty steps a second, so the match stays under the limit on messages.
    Time next = Clock::now();
    void update() {
        if (Clock::now() < next) return;
        next = Clock::now() + Ms(25);
        for (auto& g : games) g->update();
    }
    bool finished(size_t leaver = 99) const {
        for (size_t i = 0; i < games.size(); ++i)
            if (i != leaver && games[i]->turn < games[i]->turns) return false;
        return true;
    }
    void checkSame(size_t leaver = 99) const {
        for (size_t i = 1; i < games.size(); ++i) {
            if (i == leaver) continue;
            CHECK(games[i]->turn == games[0]->turn);
            CHECK(games[i]->state == games[0]->state);
            CHECK(games[i]->wrong == 0);
        }
    }
};

static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

static void testProtocol() {
    CHECK(normalizeCode("ab c-2 3d") == "ABC23D");
    CHECK(isValidName("Yoshi") && isValidName("\xE3\x83\xA8\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xBC"));
    CHECK(!isValidName("") && !isValidName("a\nb") && !isValidName("\xC0\x80") && !isValidName("\xE3\x83"));
    CHECK(!isValidName(std::string(kMaxName + 1, 'a')));
    CHECK(isValidText("a\n\xE3\x83\xA8") && !isValidText("\xFF"));

    // The example in RFC 6455.
    CHECK(ws::answerTo("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    std::string back;
    CHECK(ws::unescape(ws::escape("A %/\xE3"), back) && back == "A %/\xE3" && !ws::unescape("%4", back) && !ws::unescape("%zz", back));

    // Messages of every kind of length survive being cut anywhere, masked or not.
    for (const bool mask : {false, true}) {
        Bytes stream;
        const size_t sizes[] = {0, 5, 125, 126, 300, 65536};
        for (const size_t n : sizes) ws::append(stream, ws::Binary, Bytes(n, uint8_t{7}).data(), n, mask);
        for (size_t cut = 0; cut <= stream.size(); cut += cut < 700 ? 1 : 9973) {
            ws::Reassembler r(mask);
            ws::Message m;
            size_t n = 0;
            r.append(stream.data(), cut);
            for (int half = 0; half < 2; ++half) {
                while (r.next(m) == ws::Result::Ready) { CHECK(m.data == Bytes(sizes[n], uint8_t{7})); ++n; }
                if (!half) r.append(stream.data() + cut, stream.size() - cut);
            }
            CHECK(n == 6);
        }
    }
    // A message in pieces, with a ping between them.
    const Bytes pieces{0x02, 1, 'a', 0x89, 0, 0x80, 1, 'b'};
    ws::Reassembler r(false);
    ws::Message m;
    r.append(pieces.data(), pieces.size());
    CHECK(r.next(m) == ws::Result::Ready && m.opcode == ws::Ping);
    CHECK(r.next(m) == ws::Result::Ready && m.opcode == ws::Binary && m.data == bytes("ab"));
    for (const Bytes& bad : {Bytes{0x82, 0x80}, Bytes{0x80, 0}, Bytes{0xC2, 0}, Bytes{0x83, 0}, Bytes{0x09, 0}, Bytes{0x82, 127, 0xFF, 0, 0, 0, 0, 0, 0, 0}}) {
        ws::Reassembler broken(false);
        broken.append(bad.data(), bad.size());
        CHECK(broken.next(m) == ws::Result::Broken);
    }

    Client c;
    CHECK(!c.create("http://x", "A", 1) && !c.create("ws://", "A", 1) && !c.create("ws://x:0", "A", 1) && !c.create("ws://x", "", 1));
    CHECK(!c.create("ws://x\r\n", "A", 1) && !c.create("ws://x", "A", 1, 5) && !c.join("ws://x", "ABC", "A", 1) && !c.join("ws://x", "ABC0O1", "A", 1));
}

static void testRooms() {
    World w;
    Peer& host = w.add();
    const std::string code = w.open(host);
    CHECK(code.size() == kCodeLength && host.client.isHost());
    Peer& second = w.add();
    std::string typed = code.substr(0, 3) + "-" + code.substr(3);
    for (char& c : typed) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    second.name = "Slime \xE3\x83\xA8%";
    w.join(second, typed);
    CHECK(w.until([&] { return second.count(Type::PlayerJoined) == 1; }));
    CHECK(second.client.playerId() == 1 && !second.client.isHost() && second.seen.back().text == "Player 1");
    CHECK(w.until([&] { return host.count(Type::PlayerJoined) == 1; }));
    CHECK(host.seen.back().text == second.name && host.seen.back().player == 1);

    // Someone with another build is told which one the host has.
    Peer& old = w.add();
    CHECK(w.refused(old, code, 99) == ErrorCode::DifferentGame && old.seen.back().hostBuild == 100);
    CHECK(w.refused(old, "222222") == ErrorCode::NoSuchRoom);

    Peer& third = w.add();
    Peer& fourth = w.add();
    w.join(third, code);
    w.join(fourth, code);
    Peer& fifth = w.add();
    CHECK(w.refused(fifth, code) == ErrorCode::RoomFull);

    // A place that opens up in the lobby is used again.
    second.client.leave();
    CHECK(w.until([&] { return host.count(Type::PlayerLeft) == 1; }));
    w.join(fifth, code);
    CHECK(fifth.client.playerId() == 1);
    host.client.removePlayer(1);
    CHECK(w.until([&] { return fifth.count(Type::Closed) == 2 && host.count(Type::PlayerLeft) == 2; }));
    CHECK(fifth.error() == ErrorCode::Removed);

    host.client.lockRoom("Castle Trodain");
    CHECK(w.until([&] { return fourth.count(Type::RoomLocked) == 1; }));
    CHECK(w.refused(second, code) == ErrorCode::RoomIsLocked);
    host.client.unlockRoom();
    CHECK(w.until([&] { return fourth.count(Type::RoomUnlocked) == 1; }));
    w.join(second, code);

    host.client.leave();
    CHECK(w.until([&] { return third.count(Type::Closed) && fourth.count(Type::Closed) && second.count(Type::Closed) == 2; }));
    CHECK(third.error() == ErrorCode::HostLeft && !third.client.inRoom());
    if (!relayPort) CHECK(w.server->roomCount() == 0);
    CHECK(w.refused(third, code) == ErrorCode::NoSuchRoom);
    CHECK(w.open(third) != code);
}

static void testFeatures() {
    World w;
    ClientConfig asks;
    asks.features = kFeatureList | kFeatureWatch | kFeatureReturn | kFeatureCrowd;
    Peer& host = w.add(asks);
    Peer& old = w.add();
    host.client.create(w.url(host), host.name, 1);
    old.client.create(w.url(old), old.name, 1);
    CHECK(w.until([&] { return host.count(Type::Features) == 1 && old.client.inRoom(); }));
    CHECK(host.client.features() == (relayPort ? kFeatureList | kFeatureWatch : kServerFeatures));
    w.settle();
    CHECK(host.client.inRoom() && old.client.inRoom() && old.count(Type::Features) == 0);
}

static void testRoomList() {
    World w;
    ClientConfig asks;
    asks.features = kFeatureList;
    Peer& host = w.add(asks);
    Peer& reader = w.add();
    Peer& other = w.add();
    Peer& guest = w.add();
    Peer& old = w.add();
    // The relay is shared with other tests, so look for our own room.
    const uint32_t build = 100;
    const std::string title = "Quick game " + std::to_string(std::random_device{}() % 1000000);
    const auto ours = [&](Peer& p) -> const ListedRoom* {
        for (const ListedRoom& room : p.client.roomList().rooms) if (room.title == title) return &room;
        return nullptr;
    };
    const std::string code = w.open(host);
    CHECK(w.until([&] { return host.count(Type::Features) == 1; }));
    CHECK(reader.client.browse(w.url(reader), build) && other.client.browse(w.url(other), build + 1));
    CHECK(w.until([&] { return reader.count(Type::RoomList) == 1 && other.count(Type::RoomList) == 1; }));
    CHECK(!ours(reader) && !reader.client.inRoom());

    // Private until the host says otherwise.
    Listing l;
    l.title = title;
    CHECK(!host.client.listRoom({}));
    CHECK(!old.client.listRoom(l));
    l.description = "New players are fine. \xC3\xA0 bient\xC3\xB4t";
    l.boardKind = BoardKind::Custom;
    l.board = "Magma Mine";
    l.mods = 2;
    l.seconds = 300;
    CHECK(host.client.listRoom(l));
    CHECK(w.until([&] { return ours(reader) != nullptr && host.client.listState() == ListState::On && other.client.roomList().olderGames > 0; }));
    CHECK(!ours(other));
    const ListedRoom seen = ours(reader) ? *ours(reader) : ListedRoom{};
    CHECK(static_cast<const Listing&>(seen) == l);
    CHECK(seen.players == std::vector<std::string>{host.name} && seen.maxPlayers == 4 && seen.minutes == 0 && seen.flags == 0);
    CHECK(seen.id.find(code) == std::string::npos);

    // Join from the list, and by code as before.
    CHECK(!guest.client.joinListed(w.url(guest), "nonsense", guest.name, build));
    CHECK(guest.client.joinListed(w.url(guest), seen.id, guest.name, build));
    CHECK(w.until([&] { return guest.client.inRoom() && ours(reader) && ours(reader)->players.size() == 2; }));
    CHECK(guest.client.roomCode().empty() && guest.client.playerId() == 1);  // The code stays secret.
    CHECK(!guest.client.banPlayer(0) && !guest.client.listRoom(l));

    // A match takes the room off the list, and its end brings it back.
    host.client.lockRoom("Magma Mine");
    CHECK(w.until([&] { return !ours(reader); }));
    CHECK(old.client.joinListed(w.url(old), seen.id, old.name, build));
    CHECK(w.until([&] { return old.error() == ErrorCode::RoomIsLocked || old.error() == ErrorCode::NotListed; }));
    host.client.unlockRoom();
    CHECK(w.until([&] { return ours(reader) != nullptr; }));

    // An ordinary removal lets the player come back. A ban doesn't, by either way.
    host.client.removePlayer(1);
    CHECK(w.until([&] { return guest.error() == ErrorCode::Removed; }));
    w.join(guest, code);
    CHECK(host.client.banPlayer(1));
    CHECK(w.until([&] { return !guest.client.isBusy(); }));
    CHECK(w.refused(guest, code) == ErrorCode::Removed);
    CHECK(w.until([&] { return ours(reader) != nullptr; }));
    const std::string id = ours(reader) ? ours(reader)->id : seen.id;
    const int before = guest.count(Type::Closed);
    CHECK(guest.client.joinListed(w.url(guest), id, guest.name, build));
    CHECK(w.until([&] { return guest.count(Type::Closed) > before; }) && guest.error() == ErrorCode::Removed);

    if (relayPort) {  // Our own server has no filter.
        Listing bad = l;
        bad.description = "sh\x31t";
        host.client.listRoom(bad);
        CHECK(w.until([&] { return host.client.listState() == ListState::BadWords; }));
        host.client.listRoom(l);
        CHECK(w.until([&] { return host.client.listState() == ListState::On; }));
        bad.description = "write to me@example.com";
        host.client.listRoom(bad);
        CHECK(w.until([&] { return host.client.listState() == ListState::BadWords; }));
        bad.description = "abc\xE2\x80\xAE" "def";
        host.client.listRoom(l);
        CHECK(w.until([&] { return host.client.listState() == ListState::On; }));
        host.client.listRoom(bad);
        CHECK(w.until([&] { return host.client.listState() == ListState::BadWords; }));
        CHECK(ours(reader) && ours(reader)->description == l.description);
    }

    // Private again, and the old ID leads nowhere.
    host.client.unlistRoom();
    CHECK(w.until([&] { return !ours(reader) && host.client.listState() == ListState::Off; }));
    const int closed = old.count(Type::Closed);
    CHECK(old.client.joinListed(w.url(old), id, old.name, build));
    CHECK(w.until([&] { return old.count(Type::Closed) > closed; }) && old.error() == ErrorCode::NotListed);

    // A host that leaves takes its room along.
    host.client.listRoom(l);
    CHECK(w.until([&] { return ours(reader) != nullptr; }));
    host.client.leave();
    CHECK(w.until([&] { return !ours(reader); }));
    CHECK(reader.count(Type::Closed) == 0);
}

static void testMatch() {
    World w;
    Match m(w, {&w.add(), &w.add(), &w.add(), &w.add()}, 300);
    CHECK(w.until([&] { m.update(); return m.finished(); }, 60'000));
    m.checkSame();
}

static void testSlowMatch() {
    World w;
    // Up to 0.3 s each way and as little as 6 KB a second.
    Match m(w, {&w.slow(20, 200'000), &w.slow(80, 50'000), &w.slow(5, 6'000),
                &w.slow(300, 20'000)}, 24);
    CHECK(w.until([&] { m.update(); return m.finished(); }, 60'000));
    m.checkSame();
}

// Someone drops out during their own turn. The CPU takes over and the rest finish.
static void testDropOut() {
    World w;
    std::vector<Peer*> p{&w.add(), &w.add(), &w.slow(10, 200'000), &w.slow(60, 100'000)};
    Match m(w, p, 200);
    CHECK(w.until([&] {
        // Player 2 stops answering when their turn comes.
        m.games[0]->update();
        m.games[1]->update();
        if (m.games[2]->turn < 42) m.games[2]->update();
        m.games[3]->update();
        return m.games[0]->turn == 42 && m.games[2]->turn == 42;
    }));
    w.settle(200);
    CHECK(m.games[0]->turn == 42);  // Everyone is waiting for player 2.
    w.links[0]->cut();              // Their internet goes.
    CHECK(w.until([&] {
        for (size_t i : {0, 1, 3}) m.games[i]->update();
        return m.finished(2);
    }, 60'000));
    m.checkSame(2);
    CHECK(m.games[1]->snapshots == 1 && m.games[3]->snapshots == 1);
    CHECK(p[2]->error() == ErrorCode::ConnectionLost);
    CHECK(p[1]->count(Type::PlayerLeft) == 1);
}

static void testHostLeaves() {
    World w;
    std::vector<Peer*> p{&w.add(), &w.add(), &w.add(), &w.add()};
    Match m(w, p, 1000);
    CHECK(w.until([&] { m.update(); return m.games[0]->turn > 50; }));
    p[0]->client.leave();
    CHECK(w.until([&] { return p[1]->count(Type::Closed) && p[2]->count(Type::Closed) && p[3]->count(Type::Closed); }));
    CHECK(p[1]->error() == ErrorCode::HostLeft);
}

// A connection that goes silent without closing, as when a PC loses its Wi-Fi.
static void testSilence() {
    ServerConfig s;
    s.silenceTimeoutMs = 400;
    World w(s);
    ClientConfig c;
    c.pingEveryMs = 100;
    c.silenceTimeoutMs = 400;
    Peer& host = w.add(c);
    Peer& guest = w.slow(1, 1'000'000, c);
    w.join(guest, w.open(host));
    w.settle(900);  // Pings keep a quiet room alive.
    CHECK(host.client.inRoom() && guest.client.inRoom());
    for (int i = 0; i < 18; ++i) {    // and one where somebody talks and nobody answers
        host.client.sendToPhone(kEveryone, "x");
        w.settle(50);
    }
    CHECK(host.client.inRoom());
    w.links[0]->frozen = true;
    CHECK(w.until([&] { return host.count(Type::PlayerLeft) && guest.count(Type::Closed); }, 3000));
    CHECK(guest.error() == ErrorCode::TimedOut);
    CHECK(host.client.inRoom());
}

// One stalled player must not hold up the others or fill the server's memory.
static void testStalled() {
    ServerConfig s;
    s.maxQueuedBytes = 200'000;
    s.bytesPerSecond = s.burstBytes = 100'000'000;
    World w(s);
    Peer& host = w.add();
    Peer& good = w.add();
    Peer& stuck = w.slow(1, 1'000'000);
    const std::string code = w.open(host);
    w.join(good, code);
    w.join(stuck, code);
    w.links[0]->frozen = true;
    const Bytes block(kMaxData);
    int sent = 0;
    CHECK(w.until([&] {
        if (good.count(Type::Data) == sent) { host.client.send(kEveryone, block.data(), block.size()); ++sent; }
        return host.count(Type::PlayerLeft) == 1;
    }));
    CHECK(host.client.inRoom() && good.client.inRoom());
}

static void testConnecting() {
    ServerConfig s;
    s.wrongCodesPerMinute = 3;
    s.maxRooms = 1;
    World w(s);
    Peer& p = w.add();
    for (int i = 0; i < 3; ++i) CHECK(w.refused(p, "ZZZZZZ") == ErrorCode::NoSuchRoom);
    CHECK(w.refused(p, "ZZZZZZ") == ErrorCode::TooManyTries);
    w.open(p);
    Peer& q = w.add();
    CHECK(q.client.create(w.url(q), "Q", 100));
    CHECK(w.until([&] { return q.count(Type::Closed) == 1; }));
    CHECK(q.error() == ErrorCode::ServerFull);

    uint16_t closedPort;
    {
        std::string error;
        const net::Socket l = net::listenOn("127.0.0.1", 0, error);
        closedPort = net::localPort(l);
        net::closeSocket(l);
    }
    Peer& lost = w.add();
    CHECK(lost.client.create("ws://127.0.0.1:" + std::to_string(closedPort), "Lost", 1));
    CHECK(w.until([&] { return lost.count(Type::Closed) == 1; }));
    CHECK(lost.error() == ErrorCode::CannotConnect);

    ServerConfig taken;
    taken.bindAddress = "127.0.0.1";
    taken.port = w.server->port();
    CHECK(!Server(taken).start().empty());
}

// Sends raw bytes, and keeps what comes back.
struct Raw {
    net::Socket s;
    Bytes head;
    bool upgraded = false, closed = false;
    ws::Reassembler in{false};
    std::vector<std::string> texts;
    ErrorCode error = ErrorCode::None;  // From an Error message.
    int code = 0;                       // From the closing frame.
    explicit Raw(World& w) : s(net::startConnect(net::resolve("127.0.0.1", w.port()).at(0))) { w.settle(5); }
    Raw(World& w, const std::string& path, const std::string& name = "Raw") : Raw(w) {
        send(bytes("GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive, Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
                   "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nX-Player-Name: " + name + "\r\nX-Game-Build: 100\r\n\r\n"));
    }
    ~Raw() { net::closeSocket(s); }
    void send(const Bytes& b) {
        size_t sent;
        net::transmit(s, b.data(), b.size(), sent);
    }
    void say(ws::Opcode opcode, const Bytes& b) {
        Bytes out;
        ws::append(out, opcode, b.data(), b.size(), true);
        send(out);
    }
    void pump() {
        uint8_t buffer[4096];
        size_t got;
        net::Io r;
        while ((r = net::receive(s, buffer, sizeof(buffer), got)) == net::Io::Done) {
            if (upgraded) { in.append(buffer, got); continue; }
            head.insert(head.end(), buffer, buffer + got);
            ws::Head answer;
            if (ws::takeHead(head, answer) != ws::Result::Ready) continue;
            upgraded = true;
            in.append(head.data(), head.size());
        }
        closed = closed || r == net::Io::Closed;
        ws::Message m;
        while (in.next(m) == ws::Result::Ready) {
            if (m.opcode == ws::Text) texts.emplace_back(m.data.begin(), m.data.end());
            if (m.opcode == ws::Close && m.data.size() >= 2) { code = m.data[0] << 8 | m.data[1]; say(ws::Close, m.data); }
            if (m.opcode == ws::Binary && m.data.size() == 6 && m.data[0] == static_cast<uint8_t>(Msg::Error)) error = static_cast<ErrorCode>(m.data[1]);
        }
    }
};

static void testSending() {
    World w;
    std::vector<Peer*> p{&w.add(), &w.add(), &w.add()};
    const std::string code = w.open(*p[0]);
    w.join(*p[1], code);
    w.join(*p[2], code);
    Peer& other = w.add();  // Another room on the same server.
    w.open(other);

    CHECK(p[0]->client.send(2, "x", 1));
    CHECK(w.until([&] { return p[2]->count(Type::Data) == 1; }));
    CHECK(p[2]->seen.back().player == 0 && p[1]->count(Type::Data) == 0);
    CHECK(p[2]->client.send(kEveryone, "", 0));
    CHECK(w.until([&] { return p[0]->count(Type::Data) == 1 && p[1]->count(Type::Data) == 1; }));
    CHECK(p[0]->client.send(3, "x", 1));  // Nobody there.
    CHECK(!p[1]->client.send(2, "x", 1) && !p[1]->client.send(0, "x", 1));  // Only the host may tell one player.
    w.settle();
    CHECK(p[0]->count(Type::Data) == 1 && p[2]->count(Type::Data) == 1 && other.count(Type::Data) == 0);

    Bytes big(kMaxData);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7);
    CHECK(p[0]->client.send(1, big.data(), big.size()));
    CHECK(w.until([&] { return p[1]->count(Type::Data) == 2; }));
    CHECK(p[1]->seen.back().data == big);
    CHECK(!p[0]->client.send(1, big.data(), big.size() + 1));
    CHECK(!p[0]->client.send(9, "x", 1));

    // A guest that does it all the same is thrown out, and nobody hears it.
    for (const uint8_t to : {uint8_t{0}, uint8_t{1}}) {
        const int before = p[0]->count(Type::Data) + p[1]->count(Type::Data);
        Raw liar(w, "/v2/join/" + code);
        CHECK(w.until([&] { liar.pump(); return liar.upgraded; }));
        liar.say(ws::Binary, {static_cast<uint8_t>(Msg::Data), to, 'x'});
        CHECK(w.until([&] { liar.pump(); return liar.code != 0; }));
        CHECK(liar.error == ErrorCode::BadMessage && p[0]->count(Type::Data) + p[1]->count(Type::Data) == before);
    }
}

static void testPhones() {
    World w;
    Peer& host = w.add();
    Peer& guest = w.add();
    const std::string code = w.open(host);
    w.join(guest, code);
    host.client.lockRoom("Castle Trodain");  // Phones may come and go during a match.
    const std::string path = "/v2/phone/" + code;
    auto a = std::make_unique<Raw>(w, path);
    CHECK(w.until([&] { a->pump(); return host.count(Type::PhoneJoined) == 1; }));
    Raw b(w, path);
    CHECK(w.until([&] { b.pump(); return host.count(Type::PhoneJoined) == 2; }));
    CHECK(host.seen.back().player == 1);
    CHECK(host.client.sendToPhone(1, "{\"hi\":1}") && host.client.sendToPhone(kEveryone, "all"));
    CHECK(w.until([&] { a->pump(); b.pump(); return a->texts.size() == 1 && b.texts.size() == 2; }));
    CHECK(a->texts[0] == "all" && b.texts[0] == "{\"hi\":1}");
    b.say(ws::Text, bytes("roll"));
    CHECK(w.until([&] { return host.count(Type::PhoneText) == 1; }));
    CHECK(host.seen.back().player == 1 && host.seen.back().text == "roll");
    CHECK(!guest.client.sendToPhone(0, "x") && guest.count(Type::PhoneText) == 0 && guest.count(Type::PhoneJoined) == 0);

    a.reset();  // A phone goes to sleep, and another takes its number.
    CHECK(w.until([&] { return host.count(Type::PhoneLeft) == 1; }));
    Raw c(w, path);
    CHECK(w.until([&] { c.pump(); return host.count(Type::PhoneJoined) == 3; }));
    CHECK(host.seen.back().player == 0);
    c.say(ws::Text, Bytes(kMaxFromPhone + 1, 'x'));
    CHECK(w.until([&] { c.pump(); return c.code != 0; }));
    CHECK(c.code == 4000 + static_cast<int>(ErrorCode::BadMessage));
    for (int i = 0; i < 100; ++i) b.say(ws::Text, bytes("x"));
    CHECK(w.until([&] { b.pump(); return b.code != 0; }));
    CHECK(b.code == 4000 + static_cast<int>(ErrorCode::TooMuchData));
    CHECK(host.count(Type::PhoneText) < 60 && host.client.inRoom() && guest.client.inRoom());

    std::vector<std::unique_ptr<Raw>> many;
    for (size_t i = 0; i <= kFewPhones; ++i) {
        many.push_back(std::make_unique<Raw>(w, path));
        CHECK(w.until([&, i] { many[i]->pump(); return many[i]->upgraded; }));
    }
    CHECK(w.until([&] { many.back()->pump(); return many.back()->code != 0; }));
    CHECK(many.back()->code == 4000 + static_cast<int>(ErrorCode::RoomFull));
    host.client.leave();
    CHECK(w.until([&] { many[0]->pump(); return many[0]->code != 0; }));
    CHECK(many[0]->code == 4000 + static_cast<int>(ErrorCode::HostLeft));
}

// Hundreds of phones, in a room whose host asked for that.
static void testCrowd() {
    if (relayPort) return;    // The relay doesn't know it.
    ServerConfig s;
    s.joinsPerMinute = 20;
    s.crowdJoinsPerMinute = 600;
    World w(s);
    ClientConfig asks;
    asks.features = kFeatureCrowd;
    Peer& host = w.slow(0, 50'000'000, asks);    // Its connection can be cut.
    const std::string key(32, 'c');
    const auto enter = [&](Peer& p, const std::string& with, const std::string& code) {
        const int before = p.count(Type::Features);
        CHECK(p.client.create(w.url(p), p.name, 100, 2, with, code) && w.until([&] { return p.count(Type::Features) > before; }));
        return p.client.roomCode();
    };
    const std::string code = enter(host, key, ""), path = "/v2/phone/" + code;
    CHECK(host.client.features() == kFeatureCrowd);
    std::vector<std::unique_ptr<Raw>> many;
    const auto pumpAll = [&] { for (auto& p : many) p->pump(); };
    const auto fill = [&] { for (many.clear(); many.size() < kMaxPhones;) many.push_back(std::make_unique<Raw>(w, path)); };
    fill();    // More than may join or be connected from one network otherwise.
    CHECK(w.until([&] { return host.count(Type::PhoneJoined) == static_cast<int>(kMaxPhones); }));
    Raw last(w, path);
    CHECK(w.until([&] { last.pump(); return last.code != 0; }) && last.code == 4000 + static_cast<int>(ErrorCode::RoomFull));
    many.back()->say(ws::Text, bytes("me"));
    CHECK(w.until([&] { return host.count(Type::PhoneText) == 1; }) && host.seen.back().player == kMaxPhones - 1);

    std::vector<uint8_t> everyone;
    for (size_t i = 0; i < kMaxPhones; ++i) everyone.push_back(static_cast<uint8_t>(i));
    CHECK(host.client.sendToPhones({{everyone, "one"}, {{3, 249}, "two"}, {{249}, "three"}}) && host.client.sendToPhone(249, "four"));
    CHECK(w.until([&] { pumpAll(); return many[249]->texts.size() == 4 && many[3]->texts.size() == 2; }));
    CHECK(many[249]->texts == std::vector<std::string>({"one", "two", "three", "four"}) && many[0]->texts == std::vector<std::string>({"one"}));
    CHECK(!host.client.sendToPhones({{{}, "x"}}) && !host.client.sendToPhones({{{250}, "x"}}) && !host.client.sendToPhones({{{1}, "\xC2"}}));
    CHECK(!host.client.sendToPhones({{{1}, std::string(kMaxToPhone, 'a')}, {{1}, std::string(kMaxToPhone, 'a')}, {{1}, std::string(kMaxToPhone, 'a')}, {{1}, std::string(kMaxToPhone, 'a')}}));

    // The host comes back, and the phones do too. Then the same after the server has restarted.
    w.links[0]->cut();
    CHECK(w.until([&] { pumpAll(); return many[200]->code == 4000 + static_cast<int>(ErrorCode::HostAway); }));
    fill();
    Peer& again = w.add(asks);
    CHECK(enter(again, key, code) == code && again.client.features() == kFeatureCrowd);
    CHECK(w.until([&] { return again.count(Type::PhoneJoined) == static_cast<int>(kMaxPhones); }));
    many.clear();
    w.crash();
    CHECK(w.until([&] { return again.count(Type::Closed) == 1; }));
    w.start();
    Peer& third = w.add(asks);
    CHECK(enter(third, key, code) == code);
    fill();
    CHECK(w.until([&] { return third.count(Type::PhoneJoined) == static_cast<int>(kMaxPhones); }));

    // What one message costs 250 times is counted 250 times.
    for (int i = 0; i < 4; ++i) CHECK(third.client.sendToPhone(kEveryone, std::string(5'000, 'x')));
    w.settle(200);
    CHECK(third.client.inRoom());
    for (int i = 0; i < 4; ++i) third.client.sendToPhones({{everyone, std::string(kMaxToPhone, 'x')}});
    CHECK(w.until([&] { pumpAll(); return !third.client.inRoom(); }) && third.error() == ErrorCode::TooMuchData);

    // Who doesn't ask has a small room, and can't send to many at once.
    Peer& old = w.add();
    w.open(old);
    CHECK(!old.client.sendToPhones({{{1}, "x"}}));
    Raw sly(w, "/v2/create?max=2");
    CHECK(w.until([&] { sly.pump(); return sly.upgraded; }));
    sly.say(ws::Binary, {static_cast<uint8_t>(Msg::ToPhones), 1, 0, 0, 1, 'x'});
    CHECK(w.until([&] { sly.pump(); return sly.code != 0; }) && sly.error == ErrorCode::BadMessage);
    for (const Bytes& bad : {Bytes{1}, Bytes{0, 0, 0}, Bytes{1, 250, 0, 0}, Bytes{1, 0, 0, 2, 'x'}, Bytes{1, 0, 255, 255}, Bytes{200, 1, 2}}) {
        Raw liar(w, "/v2/create?max=2&features=8");
        CHECK(w.until([&] { liar.pump(); return liar.upgraded; }));
        Bytes all{static_cast<uint8_t>(Msg::ToPhones)};
        all.insert(all.end(), bad.begin(), bad.end());
        liar.say(ws::Binary, all);
        CHECK(w.until([&] { liar.pump(); return liar.code != 0; }) && liar.error == ErrorCode::BadMessage);
    }
}

// People who only watch hear what the players tell everyone, and nobody hears them.
static void testWatchers() {
    World w;
    ClientConfig asks;
    asks.features = kFeatureList | kFeatureWatch;    // a ban needs the list's part
    Peer& host = w.add(asks);
    Peer& guest = w.add();
    const std::string code = w.open(host);
    w.join(guest, code);
    const auto watch = [&](Peer& p, uint32_t build = 100) {
        const int before = p.count(Type::Closed);
        CHECK(p.client.watch(w.url(p), code, p.name, build));
        CHECK(w.until([&] { return p.client.inRoom() || p.count(Type::Closed) > before; }));
        return p.client.inRoom() ? ErrorCode::None : p.error();
    };
    Peer& a = w.add();
    CHECK(watch(a) == ErrorCode::NoWatchers);    // until the host allows it
    guest.client.allowWatchers(Watching::RoomCode);            // does nothing
    CHECK(w.until([&] { return host.count(Type::Features) == 1; }));
    host.client.allowWatchers(Watching::RoomCode);
    w.settle();
    CHECK(watch(a, 99) == ErrorCode::DifferentGame);
    host.client.lockRoom("Castle Trodain");
    CHECK(w.until([&] { return guest.count(Type::RoomLocked) == 1; }));
    CHECK(watch(a) == ErrorCode::None);
    CHECK(a.client.isWatching() && a.client.playerId() == kEveryone && !a.client.isHost() && a.client.roomCode() == code);
    CHECK(w.until([&] { return host.count(Type::WatcherJoined) == 1 && a.count(Type::PlayerJoined) == 2; }));
    CHECK(host.seen.back().player == 0 && host.seen.back().text == a.name);

    const Bytes all = bytes("all"), one = bytes("one"), own = bytes("own");
    CHECK(host.client.send(1, one.data(), one.size()));    // for the guest alone
    CHECK(host.client.send(kEveryone, all.data(), all.size()));
    CHECK(host.client.sendToWatcher(0, own.data(), own.size()) && !guest.client.sendToWatcher(0, own.data(), own.size()));
    CHECK(w.until([&] { return a.count(Type::Data) == 2 && guest.count(Type::Data) == 2; }));
    CHECK(a.seen.back().data == own && a.seen[a.seen.size() - 2].data == all && a.seen.back().player == kHostId);
    CHECK(guest.client.send(kEveryone, all.data(), all.size()));
    CHECK(w.until([&] { return a.count(Type::Data) == 3 && host.count(Type::Data) == 1; }));
    CHECK(a.seen.back().player == 1 && guest.count(Type::WatcherJoined) == 0);
    CHECK(!a.client.send(kEveryone, all.data(), all.size()));

    // A changed copy that says something anyway is out, whatever it says, and the players hear nothing of it.
    for (const Bytes& said : {Bytes{16, 255, 1}, Bytes{16, 0, 1}, Bytes{5}, Bytes{6, 1}, Bytes{10, 0}, Bytes{12, 0, 1}, Bytes{}}) {
        Raw bad(w, "/v2/watch/" + code);
        CHECK(w.until([&] { bad.pump(); return bad.upgraded; }));
        bad.say(ws::Binary, said);
        CHECK(w.until([&] { bad.pump(); return bad.code != 0; }));
        CHECK(bad.code == 4000 + static_cast<int>(ErrorCode::BadMessage));
    }
    CHECK(w.until([&] { return host.count(Type::WatcherLeft) == 7; }));
    CHECK(host.count(Type::Data) == 1 && guest.count(Type::Data) == 2 && guest.client.inRoom() && a.client.inRoom());

    // They take no player's place, and there is a limit.
    host.client.unlockRoom();
    std::vector<Peer*> more;
    for (size_t i = 1; i < kMaxWatchers; ++i) {
        more.push_back(&w.add());
        CHECK(watch(*more.back()) == ErrorCode::None);
    }
    CHECK(watch(w.add()) == ErrorCode::RoomFull);
    w.join(w.add(), code);
    w.join(w.add(), code);
    CHECK(w.until([&] { return a.count(Type::PlayerJoined) == 4; }));

    host.client.removeWatcher(0);
    CHECK(w.until([&] { return a.count(Type::Closed) == 3; }));
    CHECK(a.error() == ErrorCode::Removed);
    more[0]->client.leave();
    CHECK(w.until([&] { return host.count(Type::WatcherLeft) == 9; }));
    host.client.allowWatchers(Watching::Nobody);
    CHECK(w.until([&] { return more[1]->count(Type::Closed) == 1 && host.count(Type::WatcherLeft) == 15; }));
    CHECK(more[1]->error() == ErrorCode::NoWatchers && watch(a) == ErrorCode::NoWatchers);
    host.client.allowWatchers(Watching::RoomCode);
    w.settle();
    CHECK(watch(a) == ErrorCode::None);

    // A code of its own: neither code works for the other way in, and who has only one never sees the other.
    host.client.allowWatchers(Watching::OwnCode);
    CHECK(w.until([&] { return host.count(Type::WatchCode) == 1; }));
    const std::string own2 = host.seen.back().text;
    CHECK(own2 != code && a.client.inRoom());
    Peer& b = w.add();
    CHECK(watch(b) == ErrorCode::NoWatchers);
    CHECK(b.client.join(w.url(b), own2, b.name, 100));
    CHECK(w.until([&] { return b.count(Type::Closed) == 2; }) && b.error() == ErrorCode::NoSuchRoom);
    CHECK(b.client.watch(w.url(b), own2, b.name, 100));
    CHECK(w.until([&] { return b.client.inRoom(); }) && b.client.roomCode() == own2);
    host.client.allowWatchers(Watching::OwnCode);
    CHECK(w.until([&] { return host.count(Type::WatchCode) == 2; }) && host.seen.back().text == own2);
    b.client.leave();

    // With the host asked each time, they hear nothing before the yes.
    host.client.allowWatchers(Watching::Ask);
    w.settle();
    CHECK(b.client.watch(w.url(b), code, b.name, 100));
    CHECK(w.until([&] { return host.count(Type::WatcherAsks) == 1 && b.count(Type::WaitForHost) == 1; }));
    const uint8_t asking = host.seen.back().player;
    CHECK(host.seen.back().text == b.name);
    const auto heard = b.seen.size();
    CHECK(host.client.send(kEveryone, all.data(), all.size()) && host.client.sendToWatcher(asking, own.data(), own.size()));
    w.settle();
    CHECK(b.seen.size() == heard && !b.client.inRoom());
    const int joined = host.count(Type::WatcherJoined);
    host.client.letWatcherIn(asking);
    CHECK(w.until([&] { return b.client.inRoom() && host.count(Type::WatcherJoined) == joined + 1; }));
    CHECK(b.client.isWatching() && b.client.roomCode() == code);
    b.client.leave();
    w.settle();
    CHECK(b.client.watch(w.url(b), code, b.name, 100));
    CHECK(w.until([&] { return host.count(Type::WatcherAsks) == 2; }));
    const int closed = b.count(Type::Closed);
    host.client.removeWatcher(host.seen.back().player);
    CHECK(w.until([&] { return b.count(Type::Closed) == closed + 1; }) && b.error() == ErrorCode::Removed);

    // Somebody the host has banned as a player can't come back to watch either.
    host.client.allowWatchers(Watching::RoomCode);
    CHECK(host.client.banPlayer(1));
    CHECK(w.until([&] { return !guest.client.isBusy(); }));
    CHECK(watch(guest) == ErrorCode::Removed && watch(b) == ErrorCode::Removed);    // the same network here

    host.client.leave();
    CHECK(w.until([&] { return a.count(Type::Closed) == 5; }));
    CHECK(a.error() == ErrorCode::HostLeft);
}

// A game that only listens must not look silent to the server.
static void testLongestRoom() {
    ServerConfig config;
    config.longestRoomMs = 700;
    World w(config);
    Peer& host = w.add();
    Peer& guest = w.add();
    w.join(guest, w.open(host));
    w.settle(300);
    CHECK(host.client.inRoom() && guest.client.inRoom());
    CHECK(w.until([&] { return host.count(Type::Closed) == 1 && guest.count(Type::Closed) == 1; }));
    CHECK(host.error() == ErrorCode::TimedOut && guest.error() == ErrorCode::TimedOut);
}

// The host loses its connection and gets its room back, and the phones wait for it.
static void testComingBack() {
    ServerConfig config;
    config.waitForHostMs = 1500;
    World w(config);
    const std::string key = "0123456789abcdef0123456789abcdef", other = "f123456789abcdef0123456789abcdef";
    Peer& host = w.slow(0, 1'000'000);    // Its connection can be cut.
    Peer& guest = w.add();
    CHECK(!host.client.create(w.url(host), "H", 100, 4, "short") && !host.client.create(w.url(host), "H", 100, 4, "", "ABC234"));
    const auto enter = [&](Peer& p, const std::string& with, const std::string& code) {
        const int before = p.count(Type::Closed);
        CHECK(p.client.create(w.url(p), p.name, 100, 4, with, code));
        CHECK(w.until([&] { return p.client.inRoom() || p.count(Type::Closed) > before; }));
        return p.client.inRoom() ? ErrorCode::None : p.error();
    };
    CHECK(enter(host, key, "") == ErrorCode::None);
    const std::string code = host.client.roomCode(), path = "/v2/phone/" + code;
    w.join(guest, code);
    Raw a(w, path);
    CHECK(w.until([&] { a.pump(); return host.count(Type::PhoneJoined) == 1; }));
    Peer& stranger = w.add();
    CHECK(enter(stranger, other, code) == ErrorCode::NoSuchRoom && host.client.inRoom());

    w.links[0]->cut();
    CHECK(w.until([&] { a.pump(); return a.code != 0 && guest.count(Type::Closed) == 1; }));
    CHECK(a.code == 4000 + static_cast<int>(ErrorCode::HostAway) && guest.error() == ErrorCode::HostLeft);
    Raw b(w, path);    // It waits.
    b.say(ws::Text, bytes("anyone?"));
    w.settle(100);
    b.pump();
    CHECK(b.upgraded && b.code == 0);
    CHECK(w.refused(guest, code) == ErrorCode::RoomIsLocked);
    CHECK(enter(stranger, other, code) == ErrorCode::NoSuchRoom);

    Peer& again = w.add();
    CHECK(enter(again, key, code) == ErrorCode::None && again.client.roomCode() == code && again.client.isHost());
    CHECK(w.until([&] { return again.count(Type::PhoneJoined) == 1; }));
    CHECK(again.client.sendToPhone(kEveryone, "back"));
    CHECK(w.until([&] { b.pump(); return b.texts.size() == 1; }));
    b.say(ws::Text, bytes("yes"));
    CHECK(w.until([&] { return again.count(Type::PhoneText) == 1; }));
    CHECK(again.seen.back().text == "yes");
    CHECK(w.refused(guest, code) == ErrorCode::RoomIsLocked);

    // The same while the old connection still seems fine. The phone notices nothing.
    Peer& third = w.add();
    CHECK(enter(third, key, code) == ErrorCode::None);
    CHECK(w.until([&] { return third.count(Type::PhoneJoined) == 1 && again.count(Type::Closed) == 1; }));
    b.say(ws::Text, bytes("still here"));
    CHECK(w.until([&] { return third.count(Type::PhoneText) == 1; }));
    b.pump();
    CHECK(b.code == 0);

    // A host that says goodbye doesn't come back.
    third.client.leave();
    CHECK(w.until([&] { b.pump(); return b.code != 0; }));
    CHECK(b.code == 4000 + static_cast<int>(ErrorCode::HostLeft));
    if (relayPort) {
        CHECK(enter(stranger, key, code) == ErrorCode::NoSuchRoom);
        return;    // It waits for 10 minutes.
    }
    // Our own server makes the room again, for phones only: it may have restarted. Not with a code that somebody has.
    CHECK(enter(stranger, key, code) == ErrorCode::None && stranger.client.roomCode() == code);
    CHECK(w.refused(guest, code) == ErrorCode::RoomIsLocked);
    stranger.client.leave();
    CHECK(w.until([&] { return w.server->roomCount() == 0; }));
    Peer& gone = w.slow(0, 1'000'000);
    CHECK(enter(gone, key, "") == ErrorCode::None);
    const std::string last = gone.client.roomCode();
    w.links[1]->cut();
    CHECK(w.until([&] { return gone.count(Type::Closed) == 1; }));
    Raw c(w, "/v2/phone/" + last);
    CHECK(w.until([&] { c.pump(); return c.code != 0; }));
    CHECK(c.code == 4000 + static_cast<int>(ErrorCode::HostLeft));
    CHECK(w.server->roomCount() == 0);
}

static ClientConfig returning() {
    ClientConfig c;
    c.features = kFeatureList | kFeatureWatch | kFeatureReturn;
    return c;
}
static ErrorCode comeBack(World& w, Peer& p) {
    const int before = p.count(Type::Closed);
    CHECK(p.client.canComeBack() && p.client.comeBack());
    CHECK(w.until([&] { return p.client.inRoom() || p.count(Type::Closed) > before; }));
    return p.client.inRoom() ? ErrorCode::None : p.error();
}
static bool hears(World& w, Peer& from, std::vector<Peer*> all) {
    std::vector<int> before;
    for (Peer* p : all) before.push_back(p->count(Type::Data));
    if (!from.client.send(kEveryone, "hi", 2)) return false;
    return w.until([&] {
        for (size_t i = 0; i < all.size(); ++i) if (all[i]->count(Type::Data) != before[i] + 1) return false;
        return true;
    }, 2000);
}
// GET /v2/return as somebody else could send it.
static ErrorCode asksFor(World& w, const std::string& path, const std::string& key, const std::string& more = "") {
    Raw r(w);
    r.send(bytes("GET /v2/return/" + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
                 "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nX-Player-Name: Raw\r\nX-Game-Build: 100\r\nX-Room-Key: " + key + more + "\r\n\r\n"));
    w.until([&] { r.pump(); return r.code != 0; }, 300);
    return r.code ? static_cast<ErrorCode>(r.code - 4000) : ErrorCode::None;
}

// Players who lose their connection in a match, while the server goes on.
static void testReturn() {
    ServerConfig config;
    config.waitForPlayerMs = 600;
    World w(config);
    Peer& host = w.slow(0, 1'000'000, returning());
    Peer& a = w.slow(0, 1'000'000, returning());
    Peer& b = w.add(returning());
    Peer& watcher = w.add(returning());
    Peer& old = w.add();    // One that can't come back.
    const std::string code = w.open(host);
    for (Peer* p : {&a, &b, &old}) w.join(*p, code);
    host.client.allowWatchers(Watching::RoomCode);
    host.client.lockRoom("Board");
    CHECK(w.until([&] { return b.count(Type::RoomLocked) == 1; }));
    CHECK(watcher.client.watch(w.url(watcher), code, "W", 100) && w.until([&] { return watcher.client.inRoom(); }));
    w.settle();

    w.links[1]->cut();
    CHECK(w.until([&] { return host.count(Type::PlayerAway) == 1 && b.count(Type::PlayerAway) == 1 && watcher.count(Type::PlayerAway) == 1 && a.count(Type::Closed) == 1; }));
    Peer& late = w.add(returning());    // Hears of everybody, also of who is away.
    CHECK(late.client.watch(w.url(late), code, "L", 100) && w.until([&] { return late.count(Type::PlayerAway) == 1; }));
    CHECK(late.count(Type::PlayerJoined) == 4);
    CHECK(comeBack(w, a) == ErrorCode::None && a.client.playerId() == 1 && a.client.roomCode() == code && a.count(Type::RoomJoined) == 1);
    CHECK(w.until([&] { return host.count(Type::PlayerBack) == 1 && b.count(Type::PlayerBack) == 1 && late.count(Type::PlayerBack) == 1; }));
    CHECK(hears(w, a, {&host, &b, &old, &watcher, &late}));

    // The host too. Who watches has to come again, because the host sends them the match.
    w.links[0]->cut();
    CHECK(w.until([&] { return a.count(Type::PlayerAway) == 1 && watcher.count(Type::Closed) == 1 && host.count(Type::Closed) == 1; }));
    CHECK(watcher.error() == ErrorCode::HostAway && comeBack(w, watcher) == ErrorCode::HostAway);
    CHECK(comeBack(w, host) == ErrorCode::None && host.client.isHost());
    CHECK(w.until([&] { return a.count(Type::PlayerBack) == 1 && host.count(Type::Features) == 2; }));
    CHECK(comeBack(w, watcher) == ErrorCode::None);
    CHECK(hears(w, host, {&a, &b, &old, &watcher}));

    // Nobody waits for a game that can't come back, or for one that says goodbye.
    old.client.leave();
    CHECK(w.until([&] { return host.count(Type::PlayerLeft) == 1; }));
    CHECK(host.count(Type::PlayerAway) == 1 && !old.client.canComeBack());

    // For everybody else not for ever.
    w.links[1]->cut();
    CHECK(w.until([&] { return b.count(Type::PlayerAway) == 3; }));
    CHECK(w.until([&] { return b.count(Type::PlayerLeft) == 2; }, 2000));
    CHECK(w.until([&] { return a.count(Type::Closed) == 2; }));
    CHECK(comeBack(w, a) == ErrorCode::SeatGone);

    // Whoever is removed stays out.
    host.client.removePlayer(b.client.playerId());
    CHECK(w.until([&] { return b.count(Type::Closed) == 1; }));
    CHECK(b.error() == ErrorCode::Removed && comeBack(w, b) == ErrorCode::SeatGone);

    w.links[0]->cut();
    CHECK(w.until([&] { return w.server->roomCount() == 0; }, 2000));
    CHECK(comeBack(w, host) == ErrorCode::NoSuchRoom);
    CHECK(comeBack(w, watcher) == ErrorCode::NoSuchRoom);

    // Outside a match nobody's seat waits, and the room closes with its host.
    Peer& second = w.slow(0, 1'000'000, returning());
    Peer& guest = w.add(returning());
    w.join(guest, w.open(second));
    w.links[2]->cut();
    CHECK(w.until([&] { return guest.count(Type::Closed) == 1; }));
    CHECK(guest.error() == ErrorCode::HostLeft && w.server->roomCount() == 0);
}

// The server forgets everything in the middle of a match.
static void testRestart() {
    World w;
    Peer& host = w.add(returning());
    Peer& a = w.add(returning());
    Peer& b = w.add(returning());
    Peer& c = w.add(returning());
    Peer& watcher = w.add(returning());
    const std::string code = w.open(host);
    CHECK(w.until([&] { return host.count(Type::Features) == 1; }));
    for (Peer* p : {&a, &b, &c}) w.join(*p, code);
    host.client.allowWatchers(Watching::OwnCode);
    CHECK(w.until([&] { return host.count(Type::WatchCode) == 1; }));
    const std::string watchCode = host.seen.back().text;
    host.client.lockRoom("Board");
    CHECK(watcher.client.watch(w.url(watcher), watchCode, "W", 100) && w.until([&] { return watcher.client.inRoom() && c.count(Type::RoomLocked) == 1; }));
    host.client.removePlayer(3);    // c
    CHECK(w.until([&] { return a.count(Type::PlayerLeft) == 1 && c.count(Type::Closed) == 1; }));
    w.settle();

    w.crash();
    CHECK(w.until([&] { return host.count(Type::Closed) == 1 && a.count(Type::Closed) == 1 && b.count(Type::Closed) == 1 && watcher.count(Type::Closed) == 1; }));
    CHECK(comeBack(w, a) == ErrorCode::CannotConnect);
    w.start();
    // Somebody who only knows the code gets nowhere, and whoever belongs there waits for the host.
    Peer& stranger = w.add(returning());
    CHECK(w.refused(stranger, code) == ErrorCode::NoSuchRoom);
    CHECK(comeBack(w, a) == ErrorCode::HostAway && comeBack(w, watcher) == ErrorCode::HostAway);
    const std::string room = std::string(64, 'a'), key(32, 'b');
    CHECK(asksFor(w, room + "?seat=0&code=" + code + "&max=4&age=0&features=7", key) == ErrorCode::SeatGone);
    CHECK(w.server->roomCount() == 0);

    CHECK(comeBack(w, host) == ErrorCode::None && host.client.roomCode() == code && host.client.isHost());
    CHECK(host.count(Type::PlayerAway) == 2 && host.count(Type::PlayerLeft) == 1);
    CHECK(comeBack(w, watcher) == ErrorCode::HostAway);    // The host hasn't said yet who may watch.
    host.client.allowWatchers(Watching::OwnCode);
    CHECK(w.until([&] { return host.count(Type::WatchCode) == 2; }) && host.seen.back().text == watchCode);
    CHECK(comeBack(w, watcher) == ErrorCode::None && watcher.count(Type::PlayerAway) == 2);
    CHECK(w.refused(stranger, code) == ErrorCode::RoomIsLocked);
    CHECK(comeBack(w, a) == ErrorCode::None && comeBack(w, b) == ErrorCode::None);
    CHECK(comeBack(w, c) == ErrorCode::SeatGone);
    CHECK(a.client.playerId() == 1 && b.client.playerId() == 2);
    CHECK(hears(w, a, {&host, &b, &watcher}) && hears(w, host, {&a, &b, &watcher}));
    host.client.unlockRoom();
    CHECK(w.until([&] { return a.count(Type::RoomUnlocked) == 1; }));
    w.join(stranger, code);

    // Somebody has taken the code before the host is back. The match goes on under another one.
    host.client.lockRoom("Board");
    CHECK(w.until([&] { return a.count(Type::RoomLocked) == 2; }));
    w.crash();
    CHECK(w.until([&] { return host.count(Type::Closed) == 2 && a.count(Type::Closed) == 4 && b.count(Type::Closed) == 2; }));
    w.start();
    Peer& thief = w.add();
    CHECK(thief.client.create(w.url(thief), "Thief", 100, 4, key, code) && w.until([&] { return thief.client.inRoom(); }));
    CHECK(thief.client.roomCode() == code);
    CHECK(comeBack(w, a) == ErrorCode::HostAway && comeBack(w, host) == ErrorCode::None && comeBack(w, a) == ErrorCode::None);
    CHECK(host.client.roomCode() != code && a.client.roomCode() == host.client.roomCode());
    CHECK(hears(w, a, {&host}) && thief.count(Type::PlayerJoined) == 0);

    // A new version takes over while the old one finishes. Whoever loses the connection arrives at the new one, and the
    // others follow.
    {
        ServerConfig config;
        config.moveAfterMs = 200;
        World two(config);
        Peer& first = two.slow(0, 1'000'000, returning());
        Peer& second = two.slow(0, 1'000'000, returning());
        const std::string matchCode = two.open(first);
        two.join(second, matchCode);
        first.client.lockRoom("Board");
        CHECK(two.until([&] { return second.count(Type::RoomLocked) == 1; }));
        two.settle();
        two.server->finishUp();
        two.links[1]->cut();
        CHECK(two.until([&] { return first.count(Type::PlayerAway) == 1; }));
        CHECK(two.until([&] { return first.count(Type::Closed) == 1; }, 2000));
        CHECK(first.error() == ErrorCode::HostAway && two.server->roomCount() == 0);
        two.crash();    // It has nothing left to do.
        two.start();
        CHECK(comeBack(two, second) == ErrorCode::HostAway && comeBack(two, first) == ErrorCode::None && comeBack(two, second) == ErrorCode::None);
        CHECK(hears(two, second, {&first}));
        // Without a new one it goes on there, once.
        two.server->finishUp();
        two.links[1]->cut();
        CHECK(two.until([&] { return first.count(Type::Closed) == 2; }, 2000));
        CHECK(comeBack(two, first) == ErrorCode::None);
        two.settle();
        CHECK(!two.until([&] { return first.count(Type::Closed) == 3; }, 500));
        CHECK(comeBack(two, second) == ErrorCode::None && hears(two, second, {&first}));
    }

    // What nobody's game would say.
    const std::string id = idOf(key), good = id + "?seat=0&code=ABC234&max=4&age=0&features=7";
    for (const std::string& path : {std::string("short?seat=0"), id, id + "?seat=9", id + "?seat=0", id + "?seat=0&&", id + "?seat=0&code=ABC234&max=9&age=0&features=7",
                                    id + "?seat=0&code=ABC234&max=4&age=0&features=3", id + "?seat=0&code=../../&max=4&age=0&features=7"})
        CHECK(asksFor(w, path, key) == ErrorCode::BadMessage);
    CHECK(asksFor(w, id + "?seat=0&code=ABC234&max=4&age=1440&features=7", key) == ErrorCode::NoSuchRoom);
    for (const std::string& seats : {std::string("1"), std::string("0:") + id + ":A", "1:" + id + ":", "1:" + id + ":A,1:" + id + ":B", "4:" + id + ":A", std::string(5000, ',')})
        CHECK(asksFor(w, good, key, "\r\nX-Room-Seats: " + seats) == ErrorCode::BadMessage);
    CHECK(asksFor(w, good, key, "\r\nX-Room-Seats: 1:" + room + ":A") == ErrorCode::None);
}

// Copies that count what they get. The network between them loses the end of what was sent at random moments, for each
// player another end, as when a server stops.
static void testDelivery() {
    std::mt19937 dice(std::getenv("FUZZ_SEED") ? static_cast<uint32_t>(std::atoi(std::getenv("FUZZ_SEED"))) : 5);
    const int rounds = std::getenv("FUZZ_ROUNDS") ? std::atoi(std::getenv("FUZZ_ROUNDS")) : 300;
    for (int round = 0; round < rounds; ++round) {
        struct Copy {
            Delivery mail;
            std::array<std::vector<uint32_t>, 4> got;
            std::array<int, 4> gone{};
            std::array<bool, 4> extra{};
            uint32_t said = 0;
        };
        const uint8_t count = static_cast<uint8_t>(2 + dice() % 3);
        std::vector<Copy> copies(count);
        std::map<std::pair<int, int>, std::deque<Bytes>> wires;    // from, to
        for (uint8_t i = 0; i < count; ++i) {
            copies[i].mail.begin(i);
            for (uint8_t j = 0; j < count; ++j) if (j != i) copies[i].mail.joined(j);
        }
        bool up = true;
        int dead = -1;    // A player who doesn't come back.
        Time now = Clock::now();
        const auto deliver = [&](int from, int to) {
            auto& wire = wires[{from, to}];
            if (wire.empty()) return;
            const Bytes data = std::move(wire.front());
            wire.pop_front();
            CHECK(copies[static_cast<size_t>(to)].mail.receive(static_cast<uint8_t>(from), data, now));
        };
        const auto step = [&](bool talk) {
            now += Ms(20);
            for (uint8_t i = 0; i < count; ++i) {
                if (i == dead) continue;
                Copy& c = copies[i];
                if (talk && dice() % 3 == 0) {
                    Bytes message{1, 0, 0, 0, 0};
                    std::memcpy(&message[1], &c.said, 4);
                    ++c.said;
                    c.mail.send(message);
                }
                c.mail.poll([&](uint8_t to, const Bytes& data) {
                    if (!up) return false;
                    for (uint8_t j = 0; j < count; ++j) if (j != i && j != dead && (to == kEveryone || to == j)) wires[{i, j}].push_back(data);
                    return true;
                }, now);
                if (up) for (uint8_t j = 0; j < count; ++j) if (j != i && dice() % 2) deliver(j, i);
                Delivery::Arrived one;
                while (c.mail.next(one)) {
                    if (one.gone) {
                        ++c.gone[one.from];
                        c.extra[one.from] = one.extra;
                        if (one.extra) c.got[one.from].resize(one.number);
                        CHECK(c.got[one.from].size() == one.number);
                        continue;
                    }
                    uint32_t number;
                    std::memcpy(&number, &one.message[1], 4);
                    CHECK(number == c.got[one.from].size() && one.number - number <= (one.from == 0 ? 1 : 0));    // Nothing lost, nothing twice. The host also says who is gone.
                    c.got[one.from].push_back(number);
                }
            }
        };
        for (int i = 0; i < 40; ++i) step(false);    // In the lobby they tell each other where they are.
        for (auto& c : copies) c.mail.matchStarts();
        const int crashes = 1 + static_cast<int>(dice() % 4);
        for (int crash = 0; crash < crashes; ++crash) {
            for (uint32_t i = dice() % 60; i > 0; --i) step(true);
            up = false;
            wires.clear();
            if (crash == crashes - 1 && count > 2 && dice() % 2) dead = 1 + static_cast<int>(dice() % (count - 1u));
            for (uint32_t i = dice() % 20; i > 0; --i) step(true);    // What is said meanwhile waits.
            up = true;
            for (uint8_t i = 0; i < count; ++i) if (i != dead) copies[i].mail.cameBack();
            if (dead >= 0) {
                for (uint32_t i = dice() % 20; i > 0; --i) step(true);
                copies[0].mail.gone(static_cast<uint8_t>(dead));
            }
        }
        for (int i = 0; i < 1500; ++i) step(false);
        for (uint8_t i = 0; i < count; ++i)
            for (uint8_t j = 0; j < count; ++j) {
                if (i == j || i == dead) continue;
                if (j != dead) CHECK(copies[i].got[j].size() == copies[j].said);
                else CHECK(copies[i].gone[j] == 1 && copies[i].got[j] == copies[0].got[j]);
            }
        for (int i = 0; i < count; ++i) if (i != dead) CHECK(copies[static_cast<size_t>(i)].mail.kept() == 0);    // Nobody needs it any more.
        if (failures) {
            std::printf("round %d\n", round);
            return;
        }
    }

    // What no working game sends, and what one game says for another who is still there.
    Delivery mail;
    mail.begin(2);
    mail.joined(0);
    mail.joined(1);
    const Bytes numbered{Delivery::kNumbered, 0, 0, 0, 7, 1};
    CHECK(mail.receive(1, numbered) && mail.receive(1, numbered) && !mail.receive(2, numbered) && !mail.receive(9, numbered));
    CHECK(!mail.receive(1, {Delivery::kNumbered, 0, 0}) && !mail.receive(1, {Delivery::kHave, 1}) && !mail.receive(1, {Delivery::kFor, 1, 0, 0, 0, 8, 1}));
    CHECK(mail.receive(0, {Delivery::kFor, 1, 0, 0, 0, 8, 1}));
    CHECK(!mail.receive(1, {Delivery::kNumbered, 0, 0, 0, 8, Delivery::kGone, 0, 0, 0, 0, 0, 0, 0, 0, 1}));    // Only the host says so.
    Delivery::Arrived one;
    CHECK(mail.next(one) && one.number == 7 && !mail.next(one));
    // Somebody who starts to watch, and hears of the 8th message first.
    Delivery watcher;
    watcher.begin(kEveryone);
    CHECK(watcher.receive(1, {Delivery::kNumbered, 0, 0, 0, 8, 1}));
    CHECK(watcher.startAt({3, 8, 0xFFFFFFFF, 0xFFFFFFFF}) && !watcher.startAt({3, 7, 0xFFFFFFFF, 0xFFFFFFFF}) && watcher.startAt({3, 12, 0xFFFFFFFF, 0xFFFFFFFF}));
    CHECK(watcher.receive(0, {Delivery::kNumbered, 0, 0, 0, 2, 1}) && watcher.receive(1, {Delivery::kNumbered, 0, 0, 0, 9, 1}));
    CHECK(watcher.next(one) && one.number == 8 && !watcher.next(one) && !watcher.lacks());
    CHECK(watcher.receive(1, {Delivery::kNumbered, 0, 0, 0, 13, 1}) && watcher.lacks());
    for (int i = 0; i < 200'000; ++i) {
        Bytes junk(1 + dice() % 24);
        for (uint8_t& byte : junk) byte = static_cast<uint8_t>(dice() % (dice() % 2 ? 4 : 256));
        junk[0] = static_cast<uint8_t>(Delivery::kNumbered + dice() % 3);
        mail.receive(static_cast<uint8_t>(dice() % 3), junk);
        if (dice() % 8 == 0) mail.poll([](uint8_t, const Bytes&) { return true; });
        while (mail.next(one)) {}
    }
}

static void testListening() {
    ServerConfig s;
    s.silenceTimeoutMs = 400;
    World w(s);
    ClientConfig c;
    c.pingEveryMs = 100;
    c.silenceTimeoutMs = 400;
    Peer& host = w.add(c);
    Raw phone(w, "/v2/phone/" + w.open(host));
    CHECK(w.until([&] { phone.pump(); return host.count(Type::PhoneJoined) == 1; }));
    for (int i = 0; i < 24; ++i) {
        phone.say(ws::Text, bytes("x"));
        w.settle(50);
    }
    CHECK(host.client.inRoom() && host.count(Type::PhoneText) == 24);
}

// The relay is taken out of memory after about ten quiet seconds, and must come
// back knowing everything.
static void testQuiet() {
    World w;
    Peer& host = w.add();
    Peer& guest = w.add();
    const std::string code = w.open(host);
    w.join(guest, code);
    Raw phone(w, "/v2/phone/" + code);
    CHECK(w.until([&] { phone.pump(); return host.count(Type::PhoneJoined) == 1; }));
    host.client.lockRoom("Castle Trodain");
    CHECK(w.until([&] { return guest.count(Type::RoomLocked) == 1; }));
    w.settle(5'000);  // Three times that with the relay.
    CHECK(guest.client.send(kEveryone, "a", 1));
    CHECK(w.until([&] { return host.count(Type::Data) == 1; }));
    CHECK(host.seen.back().player == 1);
    phone.say(ws::Text, bytes("roll"));
    CHECK(host.client.sendToPhone(0, "ok"));
    CHECK(w.until([&] { phone.pump(); return host.count(Type::PhoneText) == 1 && phone.texts.size() == 1; }));
    Peer& late = w.add();
    CHECK(w.refused(late, code) == ErrorCode::RoomIsLocked);
    host.client.unlockRoom();
    w.join(late, code);
    CHECK(late.client.playerId() == 2);
}

static void testHostileInput() {
    ServerConfig s;
    s.requestTimeoutMs = 300;
    s.wrongCodesPerMinute = 1000;
    World w(s);
    Peer& host = w.add();
    Peer& guest = w.add();
    const std::string code = w.open(host);
    w.join(guest, code);

    const auto rejects = [&](const std::string& path, std::vector<Bytes> messages, ErrorCode expected, const std::string& name = "Raw") {
        Raw r(w, path, name);
        CHECK(w.until([&] { r.pump(); return r.upgraded; }, 4000));
        for (const Bytes& b : messages) r.say(ws::Binary, b);
        CHECK(w.until([&] { r.pump(); return r.code || r.closed; }, 4000));
        CHECK(r.error == expected);
    };
    const std::string create = "/v2/create?max=4", join = "/v2/join/" + code;
    rejects("/v1/create?max=4", {}, ErrorCode::WrongVersion);
    rejects("/v3/join/" + code, {}, ErrorCode::WrongVersion);
    rejects("/v2/create?max=9", {}, ErrorCode::BadMessage);
    rejects("/v2/other", {}, ErrorCode::BadMessage);
    rejects("/v2/join/abc", {}, ErrorCode::NoSuchRoom);
    rejects(create, {}, ErrorCode::BadMessage, "a%1B[2J");
    rejects(create, {}, ErrorCode::BadMessage, "%C0%80");
    rejects(join, {}, ErrorCode::BadMessage, "%C2%85");  // The others' games would refuse this name.
    rejects(create, {{}}, ErrorCode::BadMessage);
    rejects(create, {{99}}, ErrorCode::BadMessage);
    rejects(create, {Writer(Msg::Data).u8(17).finish()}, ErrorCode::BadMessage);
    rejects(create, {Writer(Msg::RemovePlayer).u8(0).finish()}, ErrorCode::BadMessage);
    rejects(create, {Writer(Msg::PlayerLeft).u8(0).finish()}, ErrorCode::BadMessage);
    rejects(join, {Writer(Msg::LockRoom).str("x").finish()}, ErrorCode::BadMessage);  // Only the host may.
    rejects(join, {Writer(Msg::ToPhone).u8(0).finish()}, ErrorCode::BadMessage);
    if (!relayPort) {
        for (const Bytes& b : {bytes("nonsense\r\n\r\n"), Bytes(20'000, 'a'), Bytes{}}) {
            Raw r(w);
            r.send(b);
            CHECK(w.until([&] { r.pump(); return r.closed; }, 4000));
        }
    }
    {
        Raw phone(w, "/v2/phone/" + code);
        CHECK(w.until([&] { phone.pump(); return phone.upgraded; }, 4000));
        phone.say(ws::Text, {'a', 0, 'b'});
        CHECK(w.until([&] { phone.pump(); return phone.code || phone.closed; }, 4000));
        CHECK(host.count(Type::PhoneText) == 0 && host.count(Type::Closed) == 0);
    }
    const int left = guest.count(Type::PlayerLeft);

    std::mt19937 rng(5);
    for (int i = 0; i < (relayPort ? 40 : 300); ++i) {
        Raw r(w, i % 3 ? join : create);
        w.settle(2);
        for (int k = 0; k < 5; ++k) {
            Bytes body(rng() % 40);
            for (uint8_t& b : body) b = static_cast<uint8_t>(rng());
            if (!body.empty()) body[0] %= 45;
            if (k % 2) r.say(static_cast<ws::Opcode>(rng() % 16), body);
            else r.say(ws::Binary, body);
        }
        w.settle(2);
    }

    // The room that was there first never noticed.
    guest.seen.clear();
    CHECK(left == 2 && host.client.send(1, "ok", 2));
    CHECK(w.until([&] { return guest.count(Type::Data) >= 1; }));
    CHECK(guest.count(Type::Closed) == 0 && host.count(Type::Closed) == 0);
    if (!relayPort) CHECK(w.until([&] { return w.server->connectionCount() == 2 && w.server->roomCount() == 1; }));
}

// A server that says whatever it likes to one client.
struct HostileServer {
    net::Socket listener, s = net::kNone;
    Bytes head;
    bool upgraded = false;
    Client client;
    std::vector<Event> seen;
    std::set<int> players, phones;  // Who should be there, going by the events.
    int self = -1;

    explicit HostileServer(bool create, bool list = false) {
        std::string error;
        listener = net::listenOn("127.0.0.1", 0, error);
        const std::string url = "ws://127.0.0.1:" + std::to_string(net::localPort(listener));
        CHECK(list ? client.browse(url, 100) : create ? client.create(url, "Me", 100) : client.join(url, "ABC234", "Me", 100));
        const auto end = Clock::now() + Ms(5000);
        while (!upgraded && Clock::now() < end) {
            client.poll();
            std::string from;
            if (s == net::kNone && (s = net::acceptOne(listener, from)) == net::kNone) continue;
            uint8_t buffer[4096];
            size_t got = 0;
            if (net::receive(s, buffer, sizeof(buffer), got) != net::Io::Done) continue;
            head.insert(head.end(), buffer, buffer + got);
            ws::Head request;
            if (ws::takeHead(head, request) != ws::Result::Ready) continue;
            upgraded = true;
            send(bytes("HTTP/1.1 101 Switching Protocols\r\nSec-WebSocket-Accept: " + ws::answerTo(request.get("sec-websocket-key")) + "\r\n\r\n"));
        }
        CHECK(upgraded);
    }
    ~HostileServer() { net::closeSocket(s); net::closeSocket(listener); }
    size_t send(const Bytes& b) {
        size_t at = 0, sent = 0;
        while (at < b.size() && net::transmit(s, b.data() + at, b.size() - at, sent) == net::Io::Done) at += sent;
        return at;
    }
    void say(const Bytes& b, ws::Opcode opcode = ws::Binary) {
        Bytes out;
        ws::append(out, opcode, b.data(), b.size(), false);
        send(out);
    }
    // Whatever was sent, the game may rely on this.
    void take() {
        Event e;
        while (client.nextEvent(e)) {
            const int who = e.player;
            const bool first = seen.empty();
            CHECK(first ? e.type == Type::RoomJoined || e.type == Type::RoomList || e.type == Type::Closed : seen.back().type != Type::Closed && e.type != Type::RoomJoined);
            switch (e.type) {
                case Type::RoomJoined: CHECK(who < 4 && isCode(e.text)); players.insert(self = who); break;
                case Type::PlayerJoined: CHECK(who < 4 && isValidName(e.text) && players.insert(who).second); break;
                case Type::PlayerLeft: CHECK(who != self && players.erase(who) == 1); break;
                case Type::Data: CHECK(who != self && players.count(who) && e.data.size() <= kMaxData); break;
                case Type::PhoneJoined: CHECK(self == kHostId && who < static_cast<int>(kFewPhones) && phones.insert(who).second); break;
                case Type::PhoneLeft: CHECK(phones.erase(who) == 1); break;
                case Type::PhoneText: CHECK(phones.count(who) && isValidText(e.text) && e.text.size() <= kMaxFromPhone); break;
                default: break;
            }
            seen.push_back(std::move(e));
        }
    }
    void settle(int ms) {
        const auto end = Clock::now() + Ms(ms);
        do { client.poll(); take(); } while (client.isBusy() && Clock::now() < end);
    }
    int count(Type t) const { return static_cast<int>(std::count_if(seen.begin(), seen.end(), [&](const Event& e) { return e.type == t; })); }
};

// The public list from a server that means harm: nothing impossible reaches the game, and nothing piles up.
static void testHostileList() {
    const auto room = [](Writer& w, const std::string& id, const std::string& title, uint8_t players, uint8_t most) {
        w.str(id).u8(0).u8(players).u8(most).u16(3).str(title).str("").u8(1).str("Magma Mine").u8(0).u16(60);
        for (int i = 0; i < players; ++i) w.str(i ? "\xC2\x85" : "Dana");
    };
    const auto list = [&](uint8_t count, const std::string& id, const std::string& title, uint8_t players, uint8_t most) {
        Writer w(Msg::RoomList);
        w.u8(0).u8(0).u8(count);
        room(w, id, title, players, most);
        return w.finish();
    };
    const std::string id = "ABCDEF234567";
    const Bytes good = list(1, id, "Quick game", 2, 4);
    {
        HostileServer h(false, true);
        for (int i = 0; i < 1000; ++i) h.say(good);
        h.settle(100);
        CHECK(h.client.isBusy() && !h.client.inRoom() && h.count(Type::RoomList) >= 1);
        CHECK(h.client.roomList().rooms.size() == 1 && h.client.roomList().rooms[0].players == (std::vector<std::string>{"Dana", "?"}));
        h.say(list(1, id, "\n\x1b[2J", 2, 4));  // An odd title hides that room only.
        h.settle(100);
        CHECK(h.client.isBusy() && h.client.roomList().rooms.empty());
    }
    for (const Bytes& bad : {list(2, id, "A", 1, 4), list(0, id, "A", 1, 4), list(1, "../join/ABC2", "A", 1, 4), list(1, id, "A", 0, 4), list(1, id, "A", 4, 3),
                             list(1, id, "A", 200, 200), list(255, id, "A", 1, 4), Writer(Msg::RoomLocked).finish(), Writer(Msg::RoomList).finish()}) {
        HostileServer h(false, true);
        h.say(bad);
        h.settle(2000);
        CHECK(!h.client.isBusy() && h.seen.back().error == ErrorCode::BadMessage);
    }
    std::mt19937 rng(5);
    for (int i = 0; i < 300; ++i) {
        HostileServer h(false, true);
        for (int k = 0; k < 6; ++k) {
            Bytes b = good;
            for (int n = 0; n < 2; ++n) {
                if (rng() % 3 == 0) b.resize(1 + rng() % b.size());
                else b[rng() % b.size()] = static_cast<uint8_t>(rng());
            }
            h.say(b);
        }
        h.settle(1);
        for (const ListedRoom& r : h.client.roomList().rooms) CHECK(isValidListing(r) && !r.players.empty() && r.players.size() <= r.maxPlayers && r.maxPlayers <= kMaxPlayers);
    }
}

static void testHostileServer() {
    const auto joined = [](const std::string& code, uint8_t self, uint8_t most, std::vector<std::pair<uint8_t, std::string>> others) {
        Writer w(Msg::RoomJoined);
        w.str(code).u8(self).u8(most).u8(static_cast<uint8_t>(others.size()));
        for (const auto& [id, name] : others) w.u8(id).str(name);
        return w.finish();
    };
    const auto one = [](Msg type, uint8_t value) { return Writer(type).u8(value).finish(); };
    const auto named = [](uint8_t id, const std::string& name) { return Writer(Msg::PlayerJoined).u8(id).str(name).finish(); };
    const Bytes asHost = joined("ABC234", 0, 4, {}), asGuest = joined("ABC234", 1, 4, {{0, "Host"}});

    // Each of these ends the connection, and the game hears of nothing impossible.
    const auto refuses = [&](bool create, std::vector<Bytes> messages) {
        HostileServer h(create);
        for (const Bytes& b : messages) h.say(b);
        h.settle(2000);
        CHECK(!h.client.isBusy() && !h.seen.empty() && h.seen.back().error == ErrorCode::BadMessage);
    };
    refuses(true, {joined("ABC234", 1, 4, {{0, "Host"}})});   // We asked to be the host.
    refuses(true, {joined("%s%n\n!", 0, 4, {})});
    refuses(false, {joined("ABC235", 1, 4, {{0, "Host"}})});  // Another room.
    refuses(false, {joined("ABC234", 0, 4, {})});
    refuses(false, {joined("ABC234", 1, 200, {{0, "Host"}})});
    refuses(false, {joined("ABC234", 1, 4, {{1, "Me too"}})});
    refuses(false, {joined("ABC234", 1, 4, {{0, "A"}, {0, "B"}})});
    refuses(false, {asGuest, asGuest});
    for (const uint8_t who : {1, 2, 4, 200, 255}) {  // Ourselves, somebody who isn't there, and nobody.
        refuses(false, {asGuest, one(Msg::PlayerLeft, who)});
        refuses(false, {asGuest, Writer(Msg::Data).u8(who).raw("abc", 3).finish()});
        refuses(true, {asHost, one(Msg::PhoneLeft, who)});
        refuses(true, {asHost, Writer(Msg::FromPhone).u8(who).raw("{}", 2).finish()});
    }
    refuses(false, {asGuest, named(0, "Host")});
    refuses(false, {asGuest, named(4, "Fifth")});
    refuses(false, {asGuest, one(Msg::PhoneJoined, 0)});  // Phones are the host's.
    refuses(true, {asHost, one(Msg::PhoneJoined, 8)});  // Nobody asked for more.
    refuses(true, {asHost, one(Msg::PhoneJoined, 0), one(Msg::PhoneJoined, 0)});
    refuses(false, {asGuest, one(Msg::RoomLocked, 1)});

    // Another player's or a phone's nonsense doesn't end the match for everyone else.
    {
        HostileServer h(true);
        for (const Bytes& b : {asHost, named(1, "\xC2\x85"), named(2, std::string(200, 'a')), one(Msg::PhoneJoined, 0),
                               Writer(Msg::FromPhone).u8(0).raw("\0", 1).finish(), Writer(Msg::FromPhone).u8(0).raw("\xFF", 1).finish(),
                               Writer(Msg::FromPhone).u8(0).raw("ok", 2).finish()})
            h.say(b);
        h.settle(100);
        CHECK(h.client.inRoom() && h.count(Type::PlayerJoined) == 2 && h.count(Type::PhoneText) == 1 && h.seen.back().text == "ok");
    }

    // Floods: every poll ends soon, and what waits stays limited.
    const Bytes big = Writer(Msg::Data).u8(0).raw(Bytes(kMaxData).data(), kMaxData).finish();
    for (const auto& [message, opcode, ends] : std::vector<std::tuple<Bytes, ws::Opcode, bool>>{
             {big, ws::Binary, true}, {{static_cast<uint8_t>(Msg::RoomLocked)}, ws::Binary, true}, {{}, ws::Ping, false}}) {
        HostileServer h(false);
        h.say(asGuest);
        Bytes block;
        while (block.size() < 256 * 1024) ws::append(block, opcode, message.data(), message.size(), false);
        size_t at = 0, total = 0;
        auto longest = Clock::duration::zero();
        const auto end = Clock::now() + Ms(20'000);
        while ((h.client.isBusy() && total < 100u << 20) && Clock::now() < end) {
            size_t sent = 0;
            while (net::transmit(h.s, block.data() + at, block.size() - at, sent) == net::Io::Done) { total += sent; at = (at + sent) % block.size(); if (sent == 0) break; if (total % (1 << 20) < sent) break; }
            const auto before = Clock::now();
            h.client.poll();  // And the game takes no events.
            longest = std::max(longest, Clock::now() - before);
            if (!ends && total > 4u << 20) break;
        }
        CHECK(longest < Ms(500));
        CHECK(h.client.isBusy() != ends);
        h.take();
        if (ends) CHECK(h.seen.back().type == Type::Closed && h.seen.back().error == ErrorCode::TooMuchData && h.seen.size() < 40'000);
    }

    // Broken versions of real messages, cut anywhere. FUZZ_ROUNDS and FUZZ_SEED are for longer runs.
    const auto number = [](const char* name, int otherwise) { const char* v = std::getenv(name); return v ? std::atoi(v) : otherwise; };
    std::mt19937 rng(static_cast<unsigned>(number("FUZZ_SEED", 11)));
    const std::vector<Bytes> real = {asHost, asGuest, named(2, "Third"), named(3, "Fourth"), one(Msg::PlayerLeft, 2), one(Msg::PhoneJoined, 1), one(Msg::PhoneLeft, 1),
                                     Writer(Msg::FromPhone).u8(1).raw("{\"a\":1}", 7).finish(), Writer(Msg::Data).u8(0).raw("0123456789", 10).finish(),
                                     Writer(Msg::Data).u8(2).raw("01", 2).finish(), {static_cast<uint8_t>(Msg::RoomLocked)}, {static_cast<uint8_t>(Msg::RoomUnlocked)}};
    int reached = 0;
    for (int i = 0; i < number("FUZZ_ROUNDS", 400); ++i) {
        const bool create = rng() % 2;
        HostileServer h(create);
        Bytes out;
        if (rng() % 8) ws::append(out, ws::Binary, (create ? asHost : asGuest).data(), (create ? asHost : asGuest).size(), false);
        for (int k = 0; k < 12; ++k) {
            Bytes b = real[rng() % real.size()];
            for (size_t n = rng() % 5 ? 0 : 1 + rng() % 3; n--;) {
                if (b.empty() || rng() % 3 == 0) b.insert(b.begin() + static_cast<std::ptrdiff_t>(rng() % (b.size() + 1)), static_cast<uint8_t>(rng()));
                else if (rng() % 2) b[rng() % b.size()] = static_cast<uint8_t>(rng());
                else b.resize(rng() % b.size());
            }
            const auto opcode = rng() % 10 ? ws::Binary : static_cast<ws::Opcode>(rng() % 16);
            ws::append(out, opcode, b.data(), b.size(), false);
        }
        for (size_t n = rng() % 4 ? 0 : 1 + rng() % 4; n--;) out[rng() % out.size()] = static_cast<uint8_t>(rng());
        for (size_t at = 0; at < out.size() && h.client.isBusy();) {
            const size_t n = std::min<size_t>(1 + rng() % 200, out.size() - at);
            h.send(Bytes(out.begin() + static_cast<std::ptrdiff_t>(at), out.begin() + static_cast<std::ptrdiff_t>(at + n)));
            at += n;
            h.settle(0);
        }
        h.settle(1);
        reached += h.seen.size() > 3;
    }
    CHECK(reached > 0);
}

static void testTooMuchData() {
    ServerConfig s;
    s.bytesPerSecond = 1000;
    s.burstBytes = 100'000;
    World w(s);
    Peer& host = w.add();
    Peer& guest = w.add();
    w.join(guest, w.open(host));
    const Bytes block(kMaxData);
    guest.client.send(kEveryone, block.data(), block.size());
    guest.client.send(kEveryone, block.data(), block.size());
    CHECK(w.until([&] { return guest.count(Type::Closed) == 1; }));
    CHECK(guest.error() == ErrorCode::TooMuchData);
    CHECK(host.client.inRoom());
}

// For tls.sh: something else encrypts the connection and passes it to the server
// on securePort + 1. The certificate is for "localhost" only.
static uint16_t securePort = 0;
static std::string caFile, otherCaFile;

static void testEncryption() {
    ServerConfig s;
    s.port = static_cast<uint16_t>(securePort + 1);
    World w(s);
    ClientConfig c;
    c.caFile = caFile;
    Peer& host = w.add();
    const std::string code = w.open(host);
    const std::string address = ":" + std::to_string(securePort);
    Peer& guest = w.add(c);
    CHECK(guest.client.join("wss://localhost" + address, code, "Guest", 100));
    CHECK(w.until([&] { return guest.client.inRoom() || !guest.client.isBusy(); }));
    CHECK(guest.client.inRoom());
    if (!guest.client.inRoom()) return;

    Bytes big(kMaxData);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7);
    for (int i = 0; i < 6; ++i) {
        CHECK(guest.client.send(kEveryone, big.data(), big.size()));
        CHECK(host.client.send(1, big.data(), big.size()));
    }
    CHECK(w.until([&] { return host.count(Type::Data) == 6 && guest.count(Type::Data) == 6; }));
    CHECK(host.seen.back().data == big && guest.seen.back().data == big);

    const auto refused = [&](const std::string& name, const std::string& ca) {
        ClientConfig bad;
        bad.caFile = ca;
        Peer& p = w.add(bad);
        CHECK(p.client.join("wss://" + name + address, code, "Wrong", 100));
        CHECK(w.until([&] { return p.count(Type::Closed) == 1; }));
        return p.error();
    };
    CHECK(refused("127.0.0.1", caFile) == ErrorCode::NotSecure);  // Another name.
    CHECK(refused("localhost", otherCaFile) == ErrorCode::NotSecure);
    CHECK(refused("localhost", "/nonexistent") != ErrorCode::None);
}

static void testFairDraws() {
    const auto hashOf = [](const std::string& text) { return sha256(reinterpret_cast<const uint8_t*>(text.data()), text.size()); };
    // From FIPS 180-4's examples, and one that takes two blocks at the end.
    CHECK((hashOf("abc")[0] == 0xba && hashOf("abc")[31] == 0xad));
    CHECK((hashOf("")[0] == 0xe3 && hashOf("")[31] == 0x55));
    CHECK((hashOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")[0] == 0x24 &&
           hashOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")[31] == 0xc1));

    const std::vector<uint8_t> all = {0, 1, 3};
    std::map<uint8_t, FairDraws> games;
    for (const uint8_t player : all) games[player].begin(player, all);
    CHECK(!games[0].show(0));    // Not before everyone's anchor is known.
    const auto everyone = [&](auto&& send) {
        for (const uint8_t from : all)
            for (const uint8_t to : all)
                if (from != to) CHECK(send(from, games[to]));
    };
    everyone([&](uint8_t from, FairDraws& to) { return to.anchored(from, games[from].anchor()); });
    CHECK(!games[0].anchored(1, games[1].anchor()));
    CHECK(!games[0].anchored(2, games[1].anchor()));

    std::set<Hash> seen;
    for (uint32_t draw = 0; draw < 3; ++draw) {
        std::map<uint8_t, Hash> parts;
        CHECK(!games[1].show(draw + 1));    // In order.
        for (const uint8_t player : all) parts[player] = games[player].show(draw).value();
        CHECK(!games[1].show(draw));    // Only once.
        CHECK(!games[1].result(draw));
        CHECK((games[1].missing(draw) == std::vector<uint8_t>{0, 3}));
        Hash wrong = parts[0];
        wrong[5] ^= 1;
        CHECK(!games[1].shown(0, wrong));
        everyone([&](uint8_t from, FairDraws& to) { return to.shown(from, parts[from]); });
        CHECK(!games[1].shown(0, parts[0]));
        const auto result = games[0].result(draw);
        for (const uint8_t player : all) CHECK(result && games[player].result(draw) == result && games[player].result(draw) == result);
        CHECK(seen.insert(*result).second);
    }
    // Somebody who watches from now on, and gets the next draw without having seen the three before.
    FairDraws watcher;
    CHECK(watcher.watch(2, games[0].standings(2)));
    CHECK(watcher.result(2) == games[0].result(2) && !watcher.show(3) && !watcher.result(3));
    {
        auto wrong = games[0].standings(1);
        wrong[1].parts[0][3] ^= 1;
        CHECK(!FairDraws().watch(1, wrong));
        wrong = games[0].standings(1);
        wrong[3].parts.resize(FairDraws::kDraws);
        CHECK(!FairDraws().watch(1, wrong) && !FairDraws().watch(FairDraws::kDraws + 1, games[0].standings(1)));
        FairDraws live;
        live.watch(all);
        CHECK(!live.shown(0, games[0].standings(0)[0].parts[0]));    // Not before the anchor.
        for (const uint8_t player : all) CHECK(live.anchored(player, games[player].standings(0)[player].before));
        for (const uint8_t player : all) CHECK(live.shown(player, games[player].standings(0)[player].parts[0]));
        CHECK(live.result(0) == games[0].result(0));
    }
    // Somebody who has seen the others' parts can't go on to a part of theirs that gives a better number.
    {
        std::map<uint8_t, FairDraws> two;
        for (const uint8_t player : {0, 1}) two[player].begin(player, {0, 1});
        two[0].anchored(1, two[1].anchor());
        two[1].anchored(0, two[0].anchor());
        two[1].shown(0, two[0].show(0).value());
        const Hash first = two[1].show(0).value();
        const Hash second = two[1].show(1).value();
        CHECK(!two[0].shown(1, second));    // It leaves one out.
        CHECK(two[0].shown(1, first));
        const auto result = two[0].result(0);
        CHECK(two[0].shown(1, second));     // Early, but it only counts for the next one.
        CHECK(result && two[0].result(0) == result && two[1].result(0) == result && !two[0].result(1));
        CHECK(!two[0].shown(1, two[1].show(2).value()));    // Two ahead: no game gets there without this one's part.
    }
    // Somebody leaves after showing their part, and somebody else before.
    const Hash part = games[3].show(3).value();
    for (const uint8_t player : {0, 1}) {
        CHECK(games[player].shown(3, part));
        games[player].left(3);
    }
    const Hash hosts = games[0].show(3).value(), others = games[1].show(3).value();
    CHECK(games[1].shown(0, hosts) && games[0].shown(1, others));
    CHECK(games[0].result(3) && games[0].result(3) == games[1].result(3));
    CHECK(watcher.shown(3, part));
    watcher.left(3);
    CHECK(watcher.shown(0, hosts) && watcher.shown(1, others) && watcher.result(3) == games[0].result(3));
    FairDraws later;    // It counts the part of whoever has left since, and nobody who left before.
    CHECK(later.watch(3, games[0].standings(3)) && later.result(3) == games[0].result(3));
    CHECK(later.watch(4, games[0].standings(4)) && (later.missing(4) == std::vector<uint8_t>{0, 1}));
    CHECK(!games[0].shown(3, part));
    games[0].show(4);
    CHECK(!games[0].result(4));
    games[0].left(1);
    CHECK(games[0].result(4).has_value());
}

// tests [--relay PORT] [NAME...], or --tls PORT CA OTHER_CA
// What a browser gets for an address.
static std::string fetch(World& w, const std::string& path, const std::string& more = "") {
    Raw r(w);
    r.send(bytes("GET " + path + " HTTP/1.1\r\nHost: here:1\r\n" + more + "\r\n"));
    std::string got;
    CHECK(w.until([&] {
        uint8_t buffer[4096];
        size_t n = 0;
        const net::Io io = net::receive(r.s, buffer, sizeof(buffer), n);
        if (io == net::Io::Done) got.append(reinterpret_cast<const char*>(buffer), n);
        return io == net::Io::Closed;
    }, 4000));
    return got;
}
static bool begins(const std::string& text, const std::string& start) { return text.rfind(start, 0) == 0; }

static void testAddresses() {
    const std::pair<const char*, const char*> good[] = {
        {"192.168.1.20", "ws://192.168.1.20:24517"}, {" 192.168.1.20:8000 ", "ws://192.168.1.20:8000"}, {"203.0.113.5", "ws://203.0.113.5:24517"},
        {"Play.Example.com", "wss://play.example.com"}, {"https://play.example.com/", "wss://play.example.com"}, {"play.example.com:24517", "ws://play.example.com:24517"},
        {"play.example.com:8443", "wss://play.example.com:8443"}, {"http://play.example.com", "ws://play.example.com"}, {"wss://10.0.0.1", "wss://10.0.0.1"},
        {"livingroom", "ws://livingroom:24517"}, {"pc.local", "ws://pc.local:24517"}, {"ws://pc.local:1", "ws://pc.local:1"},
        {"fd00::5", "ws://[fd00::5]:24517"}, {"[fd00::5]:99", "ws://[fd00::5]:99"}};
    for (const auto& [typed, address] : good) CHECK(serverAddress(typed) == address && serverAddress(shortAddress(address)) == address);
    for (const char* bad : {"", " ", "//", "ws://", "a b", "me@example.com", "example.com/path", "example.com?x", "example.com:0", "example.com:99999", "example.com:",
             "a:b:c", "[fd00::5", "fd00::zz", "ftp://example.com", "\xC3\xA9.com"}) CHECK(serverAddress(bad).empty());
    const std::pair<const char*, const char*> brief[] = {{"ws://192.168.1.20:24517", "192.168.1.20"}, {"wss://play.example.com", "play.example.com"},
        {"ws://play.example.com:24517", "play.example.com:24517"}, {"ws://play.example.com", "ws://play.example.com"}, {"ws://[fd00::5]:24517", "[fd00::5]"}};
    for (const auto& [address, text] : brief) CHECK(shortAddress(address) == text);
    CHECK(isEncrypted("wss://a") && !isEncrypted("ws://a"));
}

static void testPage() {
    ServerConfig s;
    const std::string big(300'000, 'x');
    s.files = {{"/", "text/html; charset=utf-8", "<p>Hello"}, {"/big.js", "text/javascript", big}};
    World w(s);
    const std::string page = fetch(w, "/?ABC234");
    CHECK(begins(page, "HTTP/1.1 200 ") && page.find("Content-Length: 8\r\n") != std::string::npos && page.find("nosniff") != std::string::npos);
    CHECK(page.substr(page.size() - 12) == "\r\n\r\n<p>Hello");
    const std::string script = fetch(w, "/big.js");
    CHECK(script.size() > big.size() && script.compare(script.size() - big.size(), big.size(), big) == 0);
    for (const char* path : {"/nothing", "/../big.js", "//", "/v2/rooms"}) CHECK(begins(fetch(w, path), "HTTP/1.1 404 "));
    World without;
    CHECK(begins(fetch(without, "/"), "HTTP/1.1 400 "));

    // Pages of others can't connect, and ours only as a phone.
    Peer& host = w.add();
    const std::string code = w.open(host);
    const std::string ask = "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n";
    CHECK(begins(fetch(w, "/v2/phone/" + code, ask + "Origin: http://there:1\r\n"), "HTTP/1.1 403 "));
    CHECK(begins(fetch(w, "/v2/phone/" + code, ask + "Origin: null\r\n"), "HTTP/1.1 403 "));
    CHECK(begins(fetch(w, "/v2/create?max=4", ask + "Origin: http://here:1\r\n"), "HTTP/1.1 403 "));
    CHECK(begins(fetch(w, "/v2/phone/AAAAAA", ask + "Origin: http://here:1\r\n"), "HTTP/1.1 101 "));
}

static void testLimits() {
    ServerConfig s;
    s.roomsPerMinute = 3;
    s.joinsPerMinute = 5;
    s.listedPerNetwork = 1;
    s.maxConnectionsPerNetwork = 6;
    s.behindProxy = true;
    World w(s);
    // Whatever a player writes in front, the last address is the one that the web server saw.
    const auto create = [&](const std::string& from) {
        Raw r(w);
        r.send(bytes("GET /v2/create?max=4 HTTP/1.1\r\nHost: a\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                     "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nX-Player-Name: Raw\r\nX-Game-Build: 100\r\nX-Forwarded-For: " + from + "\r\n\r\n"));
        w.until([&] { r.pump(); return r.code || r.closed; }, 150);
        return r.error;
    };
    for (int i = 0; i < 3; ++i) CHECK(create("9.9.9." + std::to_string(i) + ", 203.0.113.5") == ErrorCode::None);
    CHECK(create("9.9.9.9, 203.0.113.5") == ErrorCode::TooManyTries);
    CHECK(create("203.0.113.6") == ErrorCode::None);
    CHECK(create("2001:db8::1") == ErrorCode::None);

    // These come from the web server itself, as far as it says.
    ClientConfig asks;
    asks.features = kFeatureList;
    Peer& host = w.add(asks);
    Peer& second = w.add(asks);
    w.open(host);
    w.open(second);
    CHECK(w.until([&] { return host.count(Type::Features) == 1 && second.count(Type::Features) == 1; }));
    Listing l;
    l.title = "One";
    CHECK(host.client.listRoom(l) && w.until([&] { return host.count(Type::Listed) == 1; }));
    CHECK(second.client.listRoom(l) && w.until([&] { return second.count(Type::Listed) == 1; }));
    CHECK(host.client.listState() == ListState::On && second.client.listState() == ListState::TooManyRooms);
    l.title = "Join me at example.com";
    CHECK(host.client.listRoom(l) && w.until([&] { return host.count(Type::Listed) == 2; }));
    CHECK(host.client.listState() == ListState::BadWords);
    for (int i = 0; i < 5; ++i) CHECK(w.refused(w.add(), "AAAAAA") == ErrorCode::NoSuchRoom);
    CHECK(w.refused(w.add(), "AAAAAA") == ErrorCode::TooManyTries);
}

static void testFinishing() {
    World w;
    Peer& host = w.add();
    Peer& guest = w.add();
    Peer& idle = w.add();
    w.join(guest, w.open(host));
    w.open(idle);
    host.client.lockRoom("Board");
    CHECK(w.until([&] { return guest.count(Type::RoomLocked) == 1; }));
    w.server->finishUp();
    CHECK(w.until([&] { return idle.count(Type::Closed) == 1; }));
    CHECK(w.server->roomCount() == 1);
    Peer& late = w.add();
    CHECK(late.client.create(w.url(late), late.name, 100, 4) && w.until([&] { return late.count(Type::Closed) == 1; }));
    CHECK(late.error() == ErrorCode::ServerFull);
    CHECK(host.client.send(1, "ok", 2) && w.until([&] { return guest.count(Type::Data) == 1; }));
    host.client.unlockRoom();
    CHECK(w.until([&] { return guest.count(Type::Closed) == 1 && host.count(Type::Closed) == 1; }));
    CHECK(w.server->roomCount() == 0);
}

// The same as relay/test/words.test.mjs. The bad words are written with ROT13 here too.
static void testWords() {
    const auto rot13 = [](std::string text) {
        for (char& c : text) {
            const char low = static_cast<char>(c | 0x20);
            if (low >= 'a' && low <= 'z') c = static_cast<char>(c + (low < 'n' ? 13 : -13));
        }
        return text;
    };
    for (const char* text : {"shpx", "Zbgureshpxre", "f.u.v.g", "shhhhpx", "fuvgf", "Fuvg!!!", "chgnva"}) CHECK(isOffensive(rot13(text)));
    CHECK(isOffensive("$h1t") && isOffensive(rot13("s h p x") + " this") && isOffensive("b\xC3\xADtch"));
    CHECK(isOffensive("\xEF\xBD\x93\xEF\xBD\x88\xEF\xBD\x89\xEF\xBD\x94"));  // Wide letters.
    for (const char* text : {"Quick game, all welcome!", "Scunthorpe United", "Essex", "Cockburn", "Dick Tracy", "Therapist", "Niger", "Shitake lovers",
             "New players are fine. About an hour.", "Trodain Castle", "a b c d e", "60 s, 2/4", "Grapes", "Raccoon City", "Spicy", "Bonne soir\xC3\xA9" "e \xC3\xA0 tous",
             "\xC3\x91" "and\xC3\xBA", "Reputation", "", "!"}) {
        CHECK(!isOffensive(text));
    }
    for (const char* text : {"abc\xE2\x80\xAE" "def", "a\xE2\x80\x8B" "b", "a\xE2\x80\xA8" "b"}) CHECK(hasOddCharacters(text));
    CHECK(!hasOddCharacters("F\xC3\xAAte \xC3\xA0 4, \xC2\xBFs\xC3\xAD?"));
    for (const char* text : {"me@example.com", "add @some_one", "discord.gg/abc123", "https://example.org", "see www.example", "example.com", "t.me/abc", "call 555-123-4567",
             "+44 (0)20 7946 0000", "5551234", "\xEF\xBD\x85\xEF\xBD\x98\xEF\xBC\x8E\xEF\xBD\x83\xEF\xBD\x8F\xEF\xBD\x8D"}) CHECK(hasContact(text));
    for (const char* text : {"Quick game, all welcome!", "An hour.Me and a friend", "8 @ night", "2026-12-31, 20:00", "31.12.2026", "Target 1000000", "60 s, 2/4, 1.5x",
             "e.g. this one", "Lvl 99", "", "."}) CHECK(!hasContact(text));
    CHECK(!hasContact("Board 12345678", false) && hasContact("example.com", false));
}

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() == 4 && args[0] == "--tls") {
        securePort = static_cast<uint16_t>(std::stoi(args[1]));
        caFile = args[2];
        otherCaFile = args[3];
        testEncryption();
        std::printf("encryption     %s\n", failures ? "FAILED" : "ok");
        return failures ? 1 : 0;
    }
    if (args.size() >= 2 && args[0] == "--relay") {
        relayPort = static_cast<uint16_t>(std::stoi(args[1]));
        args.erase(args.begin(), args.begin() + 2);
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    struct Test { const char* name; void (*run)(); bool forRelay; };
    const Test tests[] = {
        {"protocol", testProtocol, false},     {"rooms", testRooms, true},           {"sending", testSending, true},
        {"coming back", testComingBack, true}, {"features", testFeatures, true}, {"return", testReturn, false}, {"restart", testRestart, false}, {"delivery", testDelivery, false}, {"room list", testRoomList, true}, {"watchers", testWatchers, true},
        {"longest room", testLongestRoom, false},
        {"phones", testPhones, true}, {"crowd", testCrowd, false},          {"quiet", testQuiet, true},           {"match", testMatch, true},           {"slow match", testSlowMatch, true},
        {"drop out", testDropOut, true},       {"host leaves", testHostLeaves, true}, {"silence", testSilence, false},
        {"listening", testListening, false},
        {"stalled", testStalled, false},       {"connecting", testConnecting, false}, {"hostile input", testHostileInput, true},
        {"hostile server", testHostileServer, false}, {"hostile list", testHostileList, false},
        {"too much data", testTooMuchData, false}, {"fair draws", testFairDraws, false},
        {"addresses", testAddresses, false}, {"page", testPage, false}, {"limits", testLimits, false}, {"finishing up", testFinishing, false}, {"words", testWords, false},
    };
    int ran = 0;
    for (const auto& [name, run, forRelay] : tests) {
        if (relayPort && !forRelay) continue;
        if (!args.empty() && std::find(args.begin(), args.end(), name) == args.end()) continue;
        ++ran;
        const int before = failures;
        const auto start = Clock::now();
        run();
        std::printf("%-14s %s (%lld ms)\n", name, failures == before ? "ok" : "FAILED",
                    static_cast<long long>(std::chrono::duration_cast<Ms>(Clock::now() - start).count()));
    }
    return failures || !ran ? 1 : 0;
}
