#include "fs_report_send.h"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>
#include <utility>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>

#include "fs_downloads.h"
#include "fs_report_text.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsReportSend {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

constexpr const char* kInbox = "https://online.suit-yourself.synack.live/report";

// curl's output: what the inbox answered, a line break, and the number of the HTTP answer.
std::string Ask(const std::filesystem::path& file) {
    // Only for tests.
    const char* const other = std::getenv("FS_REPORT_SERVER");
#if defined(_WIN32)
    // This curl may not know every letter in a path, so it is started in the folder.
    const std::string data = "@" + RuntimeConfigFile::PathToUtf8(file.filename());
#else
    const std::string data = "@" + RuntimeConfigFile::PathToUtf8(file);
#endif
    const std::string curl = FsDownloads::CurlProgram();
    // -q: the player's own curl settings don't matter here. No --location, because the inbox never sends us elsewhere.
    const std::array<const char*, 22> args{curl.c_str(), "-q", "--silent", "--show-error", "--globoff", "--proto", other != nullptr ? "=http,https" : "=https",
                                           "--connect-timeout", "20", "--max-time", "120", "--user-agent", "SuitYourself", "--header", "Content-Type: application/octet-stream",
                                           "--data-binary", data.c_str(), "--write-out", "\n%{http_code}", "--url", other != nullptr ? other : kInbox, nullptr};
    const SDL_PropertiesID how = SDL_CreateProperties();
    SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<const char**>(args.data()));
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#if defined(_WIN32)
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    const std::string folder = RuntimeConfigFile::PathToUtf8(file.parent_path());
    SDL_SetStringProperty(how, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, folder.c_str());
#endif
    SDL_Process* const process = SDL_CreateProcessWithProperties(how);
    SDL_DestroyProperties(how);
    if (process == nullptr) return std::string("curl could not be started: ") + SDL_GetError();
    std::size_t size = 0;
    void* const read = SDL_ReadProcess(process, &size, nullptr);
    std::string output(static_cast<const char*>(read != nullptr ? read : ""), read != nullptr ? size : 0);
    SDL_free(read);
    SDL_DestroyProcess(process);
    return output;
}

void Send(const std::string& body, Work& work) {
    const std::filesystem::path file = RuntimeConfigFile::ApplicationDataDirectory() / "report-to-send.tmp";
    std::error_code error;
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << body;
    out.close();
    const std::string answer = out ? Ask(file) : "it could not be written";
    std::filesystem::remove(file, error);
    const std::string code = answer.substr(answer.rfind('\n') + 1);
    const std::string number = ReportText::ReportNumber(answer);
    work.sent = (code == "200" || code == "201") && !number.empty();
    if (work.sent) work.message = "Sent. Thank you! It is report " + number + ". Note the number: with it you can ask about the report, or have it deleted.";
    else if (code == "429") work.message = "You have sent several reports already. Try again later, or save the file.";
    else if (code == "503") work.message = "The inbox for reports is full or not open right now. Try again in a few days, or save the file.";
    // No inbox at this address (404), or it doesn't work.
    else if (code == "404" || (code.size() == 3 && code[0] == '5')) work.message = "The inbox for reports isn't open right now. Try again another day, or save the file.";
    else work.message = "The report could not be sent. Check your internet connection and try again, or save the file.";
    // Without the answer itself, because the next report has this log in it.
    RT_LOG(RT_TAG_RUNTIME) << "problem report " << (work.sent ? "sent" : "not sent, answer " + (code.size() == 3 ? code : "none")) << std::endl;
}

} // namespace detail

std::shared_ptr<Work> Start(std::string body) {
    auto work = std::make_shared<Work>();
    std::thread([work, body = std::move(body)] {
        detail::Send(body, *work);
        work->done = true;
    }).detach();
    return work;
}

} // namespace FsReportSend
