#include "inbox.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>

#include <fcntl.h>

#include "github.h"
#include "netplay/fair.h"
#include "reports.h"
#include "socket.h"
#include "text.h"
#include "websocket.h"

namespace inbox {
namespace {
using netplay::Bytes;
using Clock = std::chrono::steady_clock;
namespace net = netplay::net;
namespace ws = netplay::ws;

constexpr int64_t kDay = 24 * 3600;
constexpr size_t kLargestFacts = 24'000;
constexpr size_t kLargestLog = 1'500'000;
constexpr size_t kMostKept = 300;             // 450 MB at most.
constexpr int64_t kLongestKept = 90 * kDay;   // "Keep it longer" can't go past this, and players are told so.
constexpr int kMostADay = 10;                 // From one network.
constexpr int64_t kPauseBetweenPings = 600;
constexpr size_t kShortestPassword = 20;
constexpr int64_t kSignedIn = 30 * kDay;
constexpr int kMostAtOnce = 32;               // Requests, each with a thread.

std::atomic<bool> stopping{false};
void onSignal(int) { stopping = true; }

struct Settings {
    uint16_t port = 24519;
    std::string bind = "127.0.0.1";
    std::string site;        // https://NAME, as visitors see it.
    std::string data = "reports";
    std::string repository;  // Where approved reports go, as OWNER/NAME.
    std::string githubApi = "https://api.github.com";
    int keepDays = 30;
    int perMinute = 5;       // Reports, and tries to sign in, from one network.
    // Secrets. Without the password nobody can sign in or send, and without the others that part is off.
    std::string password, githubKey, discordWebhook;
};

struct Request {
    std::string method, path, body, network;
    ws::Head head;
};
struct Response {
    int status = 200;
    std::string body;
    std::string type = "application/json";
    std::string more = {};  // Header lines.
};
Response problem(int status, const std::string& text) { return {status, "{\"problem\":" + quoted(text) + "}"}; }
const Response kNoSuchPage = problem(404, "There is no such page.");

int64_t now() { return static_cast<int64_t>(std::time(nullptr)); }

// Bytes that nobody can guess.
uint8_t randomByte() {
    static std::random_device device;
    return static_cast<uint8_t>(device());
}

std::string scramble(const std::string& key, const std::string& text) {  // HMAC with SHA-256.
    std::array<uint8_t, 64> block{};
    if (key.size() > block.size()) {
        const auto hash = netplay::sha256(reinterpret_cast<const uint8_t*>(key.data()), key.size());
        std::copy(hash.begin(), hash.end(), block.begin());
    } else std::copy(key.begin(), key.end(), block.begin());
    Bytes inner, outer;
    for (const uint8_t b : block) {
        inner.push_back(b ^ 0x36);
        outer.push_back(b ^ 0x5C);
    }
    inner.insert(inner.end(), text.begin(), text.end());
    const auto first = netplay::sha256(inner.data(), inner.size());
    outer.insert(outer.end(), first.begin(), first.end());
    std::string out;
    for (const uint8_t b : netplay::sha256(outer.data(), outer.size())) (out += "0123456789abcdef"[b >> 4]) += "0123456789abcdef"[b & 15];
    return out;
}
// Takes as long for a wrong one as for the right one.
bool same(const std::string& a, const std::string& b) {
    unsigned different = a.size() != b.size();
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) different |= static_cast<unsigned char>(a[i] ^ b[i]);
    return different == 0;
}

class Inbox {
public:
    explicit Inbox(Settings settings) : set_(std::move(settings)), pages_(pages()) {}
    bool open() { return reports_.open(set_.data); }

    void tidy() {
        const std::lock_guard<std::mutex> lock(mutex_);
        forgetOld();
    }
    // Counts for each network are only in memory, and forgotten after a minute.
    void newMinute() {
        const std::lock_guard<std::mutex> lock(mutex_);
        counts_.clear();
    }

    Response reply(const Request& r) {
        const std::string& origin = r.head.get("origin");
        if (r.path == "/report" && r.method == "POST") return take(r);
        if (r.path.rfind("/inbox/", 0) != 0) return kNoSuchPage;
        const std::string path = r.path.substr(6);
        const auto page = std::find_if(pages_.begin(), pages_.end(), [&](const auto& p) { return p.path == path; });
        if (page != pages_.end() && r.method == "GET")
            return {200, page->data, page->type,
                    "Content-Security-Policy: default-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
                    "X-Robots-Tag: noindex\r\n"};

        // The page's own requests are only for itself: no other website can make them for a visitor.
        if (path.rfind("/api/", 0) != 0) return kNoSuchPage;
        std::vector<std::string> parts;
        for (size_t at = 5; at <= path.size();) {
            const size_t end = std::min(path.find('/', at), path.size());
            parts.push_back(path.substr(at, end - at));
            at = end + 1;
        }
        const bool get = r.method == "GET", post = r.method == "POST";
        if (!get && !post) return kNoSuchPage;
        if (post && origin != set_.site) return problem(403, "Only the inbox's own page can do that.");
        if (parts[0] == "sign-in" && parts.size() == 1 && post) return signIn(r);
        if (!isSignedIn(r)) return problem(401, "Sign in first.");
        if (parts[0] == "sign-out" && parts.size() == 1 && post) return {200, "{}", "application/json", cookie("", 0)};
        if (parts[0] == "reports" && parts.size() == 1 && get) return list();
        if (parts[0] == "reports" && parts.size() == 3) return act(parts[1], parts[2], r);
        return kNoSuchPage;
    }

private:
    bool usable() const { return set_.password.size() >= kShortestPassword; }
    // The mutex is held for these.
    void forgetOld() {
        const int64_t at = now();
        reports_.remove([&](const Report& r) { return r.until < at; });
    }
    bool tooMany(const std::string& what, const std::string& network) {
        const std::string key = what + network;
        if (counts_.size() >= 100'000 && !counts_.count(key)) return true;
        return ++counts_[key] > set_.perMinute;
    }

    // The cookie is only for the inbox's own part of the address, so the server for matches never gets it.
    static std::string cookie(const std::string& value, int64_t seconds) {
        return "Set-Cookie: __Secure-inbox=" + value + "; Path=/inbox/; Max-Age=" + std::to_string(seconds) + "; Secure; HttpOnly; SameSite=Strict\r\n";
    }
    std::string signedUntil(const std::string& until) const { return scramble(set_.password, "signed in until " + until); }
    bool isSignedIn(const Request& r) const {
        if (!usable()) return false;
        const std::string all = "; " + r.head.get("cookie"), name = "; __Secure-inbox=";
        const size_t at = all.find(name);
        if (at == std::string::npos) return false;
        const size_t from = at + name.size();
        const std::string value = all.substr(from, all.find(';', from) - from);
        const size_t dot = value.find('.');
        if (dot == std::string::npos || dot == 0 || dot > 12 || value.find_first_not_of("0123456789") != dot) return false;
        const std::string until = value.substr(0, dot);
        return std::stoll(until) > now() && same(value.substr(dot + 1), signedUntil(until));
    }
    Response signIn(const Request& r) {
        if (!usable()) return problem(503, "The password isn't set, or has fewer than 20 characters.");
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (tooMany("sign in", r.network)) return problem(429, "Too many tries. Wait a minute.");
        }
        auto typed = readJson(r.body);
        // Scrambled first, so that the time it takes says nothing about the password.
        if (!typed || !same(scramble("typed", (*typed)["password"]), scramble("typed", set_.password))) return problem(403, "That isn't the password.");
        const std::string until = std::to_string(now() + kSignedIn);
        return {200, "{}", "application/json", cookie(until + "." + signedUntil(until), kSignedIn)};
    }

    // The game sends one line of JSON, a line break, and the report itself as gzip.
    Response take(const Request& r) {
        if (!usable()) return problem(503, "The inbox isn't set up yet.");  // It scrambles the network addresses too.
        if (r.head.headers.count("origin")) return problem(403, "Only the game can send reports.");
        const std::unique_lock<std::mutex> lock(mutex_);
        if (tooMany("send", r.network)) return problem(429, "Too many reports at once. Wait a minute.");
        const size_t end = r.body.find('\n');
        auto facts = end < kLargestFacts ? readJson(r.body.substr(0, end)) : std::nullopt;
        const std::string log = end < kLargestFacts ? r.body.substr(end + 1) : std::string();
        if (!facts || log.size() > kLargestLog || log.compare(0, 2, "\x1f\x8b") != 0) return problem(400, "This isn't a report from the game.");
        auto& f = *facts;
        const std::string id = f["id"];
        if (id.size() != 32 || id.find_first_not_of("0123456789abcdef") != std::string::npos) return problem(400, "This isn't a report from the game.");

        const int64_t at = now();
        Report report;
        report.id = id;
        report.sender = scramble(set_.password, std::to_string(at / kDay) + " " + r.network).substr(0, 32);
        forgetOld();
        int today = 0;
        int64_t last = 0;
        for (const Report& one : reports_.all()) {
            // The same report again, because the answer to the first try got lost.
            if (one.id == id) return {200, "{\"number\":" + quoted(one.number) + "}"};
            today += one.sender == report.sender;
            last = std::max(last, one.sent);
        }
        if (today >= kMostADay) return problem(429, "That's enough reports for today. Try again tomorrow.");
        if (reports_.all().size() >= kMostKept) return problem(503, "The inbox is full. Try again in a few days.");
        do {
            report.number.clear();
            // 30 characters that can't be mistaken for each other. 240 is a multiple of 30, so each is as likely.
            while (report.number.size() < 6)
                if (const uint8_t b = randomByte(); b < 240) report.number += "23456789ABCDEFGHJKMNPQRSTVWXYZ"[b % 30];
        } while (reports_.find(report.number));
        report.sent = at;
        report.until = at + set_.keepDays * kDay;
        report.what = visible(f["what"], 4000, true);
        report.version = visible(f["version"], 60);
        report.system = visible(f["system"], 20);
        report.details = visible(f["details"], 200);
        const std::string number = report.number;
        if (!reports_.add(std::move(report), log)) {
            say("A report could not be written.");
            return problem(503, "The inbox has a problem of its own.");
        }
        if (at - last > kPauseBetweenPings) ping();
        return {201, "{\"number\":" + quoted(number) + "}"};
    }
    // Says only that something came, so no player's words go to Discord.
    void ping() const {
        if (set_.discordWebhook.rfind("https://discord.com/api/webhooks/", 0) != 0) return;
        std::thread([to = set_.discordWebhook, text = "A new problem report is waiting: " + set_.site + "/inbox/"] {
            post(to, "{\"content\":" + quoted(text) + ",\"allowed_mentions\":{\"parse\":[]}}");
        }).detach();
    }

    Response list() {
        const std::lock_guard<std::mutex> lock(mutex_);
        forgetOld();
        std::vector<const Report*> sorted;
        for (const Report& r : reports_.all()) sorted.push_back(&r);
        std::stable_sort(sorted.begin(), sorted.end(), [](const Report* a, const Report* b) { return a->sent > b->sent; });
        std::string out = "{\"reports\":[";
        for (const Report* r : sorted) {
            if (out.back() == '}') out += ',';
            out += "{\"number\":" + quoted(r->number) + ",\"sent\":" + std::to_string(r->sent) + ",\"until\":" + std::to_string(r->until) + ",\"what\":" + quoted(r->what) +
                   ",\"version\":" + quoted(r->version) + ",\"system\":" + quoted(r->system) + ",\"details\":" + quoted(r->details) + ",\"size\":" + std::to_string(r->size) +
                   ",\"state\":" + quoted(r->state) + ",\"issue\":" + quoted(r->issue) + "}";
        }
        out += "],\"repository\":" + quoted(set_.repository) + ",\"canOpen\":" + (set_.githubKey.empty() || set_.repository.empty() ? "false" : "true") +
               ",\"longest\":" + std::to_string(kLongestKept) + "}";
        return {200, out};
    }

    Response act(const std::string& number, const std::string& action, const Request& r) {
        std::unique_lock<std::mutex> lock(mutex_);
        Report* one = reports_.find(number);
        if (!one) return problem(404, "This report is gone.");
        if (r.method == "GET") {
            if (action != "log") return kNoSuchPage;
            const auto log = reports_.log(*one);
            if (!log) return problem(404, "This report is gone.");
            return {200, *log, "application/octet-stream"};  // The page unpacks it, and stops when it gets too long.
        }
        const auto change = [&](Report changed) {
            if (!reports_.save(changed)) return problem(500, "The inbox couldn't write that down.");
            *one = std::move(changed);
            return Response{200, "{}"};
        };
        Report changed = *one;
        if (action == "publish") {
            auto typed = readJson(r.body);
            if (!typed || !typed->count("title") || !typed->count("text")) return problem(400, "The issue needs a title and a text.");
            // Two clicks must not open two issues.
            if (one->state != "new" && one->state != "closed") return problem(409, "This report is public already, or is just being published.");
            changed.state = "opening";
            if (const Response saved = change(changed); saved.status != 200) return saved;
            lock.unlock();
            const Opened done = openIssue(set_.githubApi, set_.repository, set_.githubKey, {(*typed)["title"], (*typed)["text"], changed.version, changed.system, changed.details});
            lock.lock();
            one = reports_.find(number);  // It can have moved, or be deleted by now.
            if (one) {
                changed = *one;
                changed.state = done.address.empty() ? "new" : "public";
                changed.issue = done.address;
                change(changed);
            }
            if (done.address.empty()) return problem(502, done.problem);
            return {200, "{\"issue\":" + quoted(done.address) + "}"};
        }
        if (action == "close" || action == "reopen") {
            const bool can = action == "close" ? one->state == "new" : one->state == "closed" || one->state == "opening";
            if (!can) return {200, "{}"};
            changed.state = action == "close" ? "closed" : "new";
            return change(changed);
        }
        if (action == "keep") {
            changed.until = std::max(one->until, std::min(now() + set_.keepDays * kDay, one->sent + kLongestKept));
            return change(changed);
        }
        if (action == "delete") {
            reports_.remove([&](const Report& x) { return x.number == number; });
            return {200, "{}"};
        }
        if (action == "delete-sender") {
            // Everything that isn't public from the same network on the same day, for when somebody sends junk.
            reports_.remove([sender = one->sender](const Report& x) { return x.sender == sender && x.state != "public"; });
            return {200, "{}"};
        }
        return kNoSuchPage;
    }

public:
    // Never anything of a report, a player or an address: players are told that this log has none of it.
    static void say(const std::string& text) {
        std::printf("%s\n", text.c_str());
        std::fflush(stdout);
    }

private:
    const Settings set_;
    const std::vector<netplay::WebFile> pages_;
    std::mutex mutex_;
    Reports reports_;
    std::map<std::string, int> counts_;
};

bool wait(net::Socket s, short what, Clock::time_point end) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
    if (left <= 0) return false;
    std::vector<net::PollFd> one(1);
    one[0].fd = s;
    one[0].events = what;
    return net::pollAll(one, static_cast<int>(left)) > 0;
}

// One request for each connection: the web server in front takes care of the rest.
void serve(Inbox& inbox, net::Socket s) {
    const auto end = Clock::now() + std::chrono::seconds(30);
    Request r;
    Bytes in;
    std::vector<uint8_t> part(64 * 1024);
    bool ready = false, tooLarge = false;
    size_t wanted = 0, read = 0;
    while (!ready || read < wanted) {
        size_t got = 0;
        const net::Io io = net::receive(s, part.data(), part.size(), got);
        if (io == net::Io::Closed || (io == net::Io::WouldBlock && !wait(s, POLLIN, end))) return;
        in.insert(in.end(), part.begin(), part.begin() + static_cast<std::ptrdiff_t>(got));
        if (!ready) {
            const ws::Result head = ws::takeHead(in, r.head);
            if (head == ws::Result::Broken) return;
            if (head == ws::Result::NeedMore) continue;
            ready = true;
            const std::string& length = r.head.get("content-length");
            if (length.size() > 9 || length.find_first_not_of("0123456789") != std::string::npos) return;
            wanted = length.empty() ? 0 : std::stoul(length);
            // Reads to the end even when it is too much, because an answer in between gets lost.
            tooLarge = wanted > kLargestLog + kLargestFacts;
            if (wanted > 8 * (kLargestLog + kLargestFacts)) return;
            read = 0;
            got = in.size();
        }
        read += got;
        if (tooLarge) in.clear();
    }
    if (!tooLarge) r.body.assign(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(wanted));
    const std::string& first = r.head.first;
    const size_t a = first.find(' '), b = first.find(' ', a + 1);
    if (b == std::string::npos) return;
    r.method = first.substr(0, a);
    r.path = first.substr(a + 1, b - a - 1);
    r.path = r.path.substr(0, r.path.find('?'));
    const std::string& from = r.head.get("x-forwarded-for");  // The last one is what the server in front saw itself.
    r.network = net::networkOf(from.substr(from.find_last_of(", ") + 1));

    const Response answer = tooLarge ? problem(413, "The report is too large.") : inbox.reply(r);
    static const std::map<int, const char*> kNames = {{200, "OK"}, {201, "Created"}, {400, "Bad Request"}, {401, "Unauthorized"}, {403, "Forbidden"}, {404, "Not Found"},
        {409, "Conflict"}, {413, "Content Too Large"}, {429, "Too Many Requests"}, {500, "Internal Server Error"}, {502, "Bad Gateway"}, {503, "Service Unavailable"}};
    std::string out = "HTTP/1.1 " + std::to_string(answer.status) + " " + kNames.at(answer.status) + "\r\nConnection: close\r\nContent-Length: " + std::to_string(answer.body.size()) +
        "\r\nContent-Type: " + answer.type + "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n" + answer.more + "\r\n" + answer.body;
    const auto until = Clock::now() + std::chrono::seconds(30);
    for (size_t at = 0; at < out.size();) {
        size_t sent = 0;
        const net::Io io = net::transmit(s, reinterpret_cast<const uint8_t*>(out.data()) + at, out.size() - at, sent);
        if (io == net::Io::Closed || (io == net::Io::WouldBlock && !wait(s, POLLOUT, until))) return;
        at += sent;
    }
    net::shutdownWrite(s);
}

int usage() {
    std::fprintf(stderr,
        "Takes problem reports from the game, and shows them on a private page at SITE/inbox/. Needs a web server in front that adds\n"
        "the encryption and says who connects, in X-Forwarded-For.\n\n"
        "  --site ADDRESS           https://NAME, as visitors see it\n"
        "  --data FOLDER            where the reports are (reports)\n"
        "  --port PORT              listen on this port instead of 24519, only for this computer\n"
        "  --keep-days N            delete reports after this many days, 90 at most (30)\n"
        "  --repository OWNER/NAME  where approved reports become issues on GitHub\n"
        "  --per-minute N           reports, and tries to sign in, from one network (5)\n\n"
        "PASSWORD, GITHUB_TOKEN and DISCORD_WEBHOOK come from systemd's credentials, or else from the environment.\n");
    return 2;
}

// Files on a server, where systemd hands them over.
std::string secret(const char* name) {
    std::string text;
    if (const char* folder = std::getenv("CREDENTIALS_DIRECTORY")) {
        std::ifstream in(std::filesystem::path(folder) / name, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    } else if (const char* value = std::getenv(name)) text = value;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
    return text;
}

}  // namespace

int run(int argc, char** argv) {
    Settings set;
    for (int i = 0; i + 1 < argc; i += 2) {
        const std::string name = argv[i], value = argv[i + 1];
        const long n = value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos ? -1 : std::stol(value);
        if (name == "--site") set.site = value;
        else if (name == "--data") set.data = value;
        else if (name == "--repository") set.repository = value;
        else if (name == "--github-api") set.githubApi = value;  // Only for tests.
        else if (name == "--port" && n > 0 && n < 65536) set.port = static_cast<uint16_t>(n);
        else if (name == "--keep-days" && n > 0 && n <= kLongestKept / kDay) set.keepDays = static_cast<int>(n);
        else if (name == "--per-minute" && n > 0) set.perMinute = static_cast<int>(n);
        else return usage();
    }
    if (argc % 2 || set.site.empty()) return usage();
    set.password = secret("PASSWORD");
    set.githubKey = secret("GITHUB_TOKEN");
    set.discordWebhook = secret("DISCORD_WEBHOOK");
    const bool ready = set.password.size() >= kShortestPassword;
    const uint16_t port = set.port;
    const std::string bind = set.bind;

    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    // Threads that still run at the very end may use it, so it is never taken down.
    Inbox& inbox = *new Inbox(std::move(set));
    if (!inbox.open()) {
        std::fprintf(stderr, "The folder for the reports can't be used.\n");
        return 1;
    }
    std::string error;
    const net::Socket listener = net::listenOn(bind, port, error);
    if (listener == net::kNone) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    ::fcntl(listener, F_SETFD, FD_CLOEXEC);
    Inbox::say("The inbox listens on port " + std::to_string(port) + (ready ? "." : ". It takes no reports, because it has no password."));

    static std::atomic<int> busy{0};
    auto minute = Clock::now(), hour = minute;
    inbox.tidy();
    while (!stopping) {
        const auto at = Clock::now();
        if (at - minute >= std::chrono::minutes(1)) minute = at, inbox.newMinute();
        if (at - hour >= std::chrono::hours(1)) hour = at, inbox.tidy();
        if (busy >= kMostAtOnce) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));  // The others wait in line.
            continue;
        }
        if (!wait(listener, POLLIN, at + std::chrono::milliseconds(250))) continue;
        std::string from;
        const net::Socket s = net::acceptOne(listener, from);
        if (s == net::kNone) continue;
        ::fcntl(s, F_SETFD, FD_CLOEXEC);
        ++busy;
        try {
            std::thread([&inbox, s] {
                try {
                    serve(inbox, s);
                } catch (const std::exception&) {
                    Inbox::say("A request failed.");  // Not why: an error's own words can quote a report.
                }
                net::closeSocket(s);
                --busy;
            }).detach();
        } catch (const std::system_error&) {
            net::closeSocket(s);
            --busy;
        }
    }
    net::closeSocket(listener);
    for (int i = 0; busy && i < 200; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    Inbox::say("The inbox stopped.");
    std::fflush(stdout);
    std::_Exit(0);
}

}  // namespace inbox
