#include "github.h"

#include <cstdlib>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "text.h"

namespace inbox {
namespace {

// As curl's settings files want it.
std::string setting(const std::string& name, const std::string& value) {
    std::string line = name + " = \"";
    for (const char c : value) {
        if (c == '\\' || c == '"') line += '\\';
        if (c == '\n') line += "\\n";
        else if (static_cast<unsigned char>(c) >= 0x20) line += c;
    }
    return line + "\"\n";
}

}  // namespace

Answer post(const std::string& address, const std::string& json, const std::string& key) {
    std::string settings = setting("url", address) + setting("proto", address.rfind("http://127.0.0.1:", 0) == 0 ? "=http" : "=https") +
        setting("max-time", "15") + setting("user-agent", "suit-yourself-inbox") + setting("header", "Content-Type: application/json") +
        setting("data-binary", json) + setting("write-out", "\n%{http_code}") + "silent\ngloboff\n";
    if (!key.empty())
        settings += setting("header", "Authorization: Bearer " + key) + setting("header", "Accept: application/vnd.github+json") + setting("header", "X-GitHub-Api-Version: 2022-11-28");

    int in[2], out[2];
    if (::pipe(in) != 0) return {};
    if (::pipe(out) != 0) {
        ::close(in[0]);
        ::close(in[1]);
        return {};
    }
    for (const int one : {in[0], in[1], out[0], out[1]}) ::fcntl(one, F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, in[0], 0);
    posix_spawn_file_actions_adddup2(&files, out[1], 1);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    // -q: nobody's own settings for curl. Nothing of ours is in its environment.
    char program[] = "curl", quiet[] = "-q", from[] = "-K", stdinName[] = "-", path[] = "PATH=/usr/local/bin:/usr/bin:/bin";
    char* arguments[] = {program, quiet, from, stdinName, nullptr};
    char* environment[] = {path, nullptr};
    pid_t child = 0;
    const bool started = posix_spawnp(&child, program, &files, nullptr, arguments, environment) == 0;
    posix_spawn_file_actions_destroy(&files);
    ::close(in[0]);
    ::close(out[1]);
    std::string all;
    if (started) {
        for (size_t at = 0; at < settings.size();) {
            const ssize_t n = ::write(in[1], settings.data() + at, settings.size() - at);
            if (n <= 0) break;
            at += static_cast<size_t>(n);
        }
    }
    ::close(in[1]);
    if (started) {
        char part[4096];
        for (ssize_t n; (n = ::read(out[0], part, sizeof(part))) > 0;)
            if (all.size() < 1'000'000) all.append(part, static_cast<size_t>(n));
    }
    ::close(out[0]);
    if (!started) return {};
    int ended = 0;
    ::waitpid(child, &ended, 0);
    const size_t line = all.rfind('\n');
    if (ended != 0 || line == std::string::npos) return {};
    return {std::atoi(all.c_str() + line + 1), all.substr(0, line)};
}

std::string bodyOf(const Issue& issue) {
    const auto line = [](const std::string& text) {
        const std::string clean = harmless(visible(text, 200));
        return clean.empty() ? std::string("unknown") : clean;
    };
    // Without its number: whoever knows that can ask for the report to be deleted.
    const std::string text = harmless(visible(issue.text, 6000, true));
    return (text.empty() ? "(no description)" : text) + "\n\n**Version:** " + line(issue.version) + "  \n**System:** " + line(issue.system) + "  \n**Computer:** " +
           line(issue.details) + "\n\nSent from inside the game. The log is private and is deleted after a while.";
}

Opened openIssue(const std::string& api, const std::string& repository, const std::string& key, const Issue& issue) {
    if (key.empty()) return {"", "The GitHub key isn't set yet."};
    const std::string title = withoutMentions(visible(issue.title, 120));  // They work in titles too.
    if (title.empty()) return {"", "The issue needs a title."};
    const Answer answer = post(api + "/repos/" + repository + "/issues", "{\"title\":" + quoted(title) + ",\"body\":" + quoted(bodyOf(issue)) + ",\"labels\":[\"bug\"]}", key);
    switch (answer.status) {
        case 0: return {"", "GitHub didn't answer. Look there before you try again, because the issue may be open."};
        case 201: break;
        case 401: return {"", "GitHub doesn't accept the key. It may have run out: make a new one."};
        case 403: return {"", "The key may not open issues in this repository, or GitHub wants a pause."};
        case 404: return {"", "GitHub finds no such repository, or the key isn't for it."};
        case 410: return {"", "Issues are switched off in this repository."};
        default: return {"", "GitHub answered with error " + std::to_string(answer.status) + "."};
    }
    const auto made = readJson(answer.body);
    const auto at = made ? made->find("html_url") : std::map<std::string, std::string>::const_iterator{};
    if (!made || at == made->end() || at->second.rfind("https://github.com/", 0) != 0) return {"", "GitHub opened the issue, but didn't say where."};
    return {at->second, ""};
}

}  // namespace inbox
