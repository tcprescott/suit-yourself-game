#include "modeditor/editor.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <system_error>
#include <utility>

#include <TextEditor.h>
#include <imgui.h>
#include <languages/TextEditorLua.h>

#include "font_mono.h"

namespace modeditor {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr const char* kFontName = "ModEditor";
constexpr std::size_t kLargestFile = 256u << 10; // what libs/scripting accepts
constexpr std::size_t kMessages = 500;
constexpr ImU32 kRed = IM_COL32(190, 20, 20, 255);
constexpr ImU32 kGreen = IM_COL32(0, 115, 45, 255);
constexpr ImU32 kGrey = IM_COL32(96, 96, 96, 255);
constexpr ImU32 kBlue = IM_COL32(20, 75, 160, 255);
constexpr ImU32 kErrorLine = IM_COL32(255, 90, 90, 60);
constexpr ImU32 kHintLine = IM_COL32(70, 140, 255, 45);

struct Example {
    const char* name;
    const char* text;
};
constexpr Example kExamples[] = {
#include "examples.inc"
};
constexpr const char* kEmptyMod = "-- What this mod does.\n";

fs::path toPath(const std::string& text) { return fs::u8path(text); }

ImFont* findFont() {
    for (ImFont* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), kFontName) == 0) return font;
    return nullptr;
}

const TextEditor::Language* luau() {
    static const TextEditor::Language language = [] {
        TextEditor::Language l = *TextEditorLua::getDefinition();
        l.name = "Luau";
        l.keywords.erase("goto");
        l.keywords.insert("continue");
        l.otherStringStart = l.otherStringEnd = "`";
        // What the sandbox doesn't have must not look as if it did.
        for (const char* gone : {"debug", "dofile", "getfenv", "io", "load", "loadfile", "loadstring", "os", "package", "random", "randomseed", "require", "setfenv"})
            l.identifiers.erase(gone);
        for (const char* own : {"game", "bit32", "buffer", "clamp", "clone", "round", "sign", "split", "utf8"}) l.identifiers.insert(own);
        return l;
    }();
    return &language;
}

std::string lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool startsWith(const std::string& text, const std::string& start) { return text.compare(0, start.size(), start) == 0; }

std::optional<std::string> readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(file), {}};
    if (!file.is_open() || file.bad()) return std::nullopt;
    return text;
}

// The old file stays until the new one is complete.
std::string writeFile(const fs::path& path, const std::string& text) {
    fs::path part = path;
    part += ".part";
    {
        std::ofstream file(part, std::ios::binary);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) return "The file can't be written.";
    }
    std::error_code error;
    fs::rename(part, path, error);
    if (!error) return "";
    std::error_code ignored;
    fs::remove(part, ignored);
    return "The file can't be written: " + error.message();
}

// "NAME:12: words" is about line 12. 0 if a problem names no line.
int lineOf(const std::string& name, const std::string& problem) {
    if (!startsWith(problem, name + ":")) return 0;
    return std::max(0, std::atoi(problem.c_str() + name.size() + 1));
}

// The problem in words, without the mod's name.
std::string inWords(const std::string& name, const std::string& problem) {
    const int line = lineOf(name, problem);
    if (line == 0) return problem;
    const std::size_t words = problem.find(": ", name.size() + 1);
    return "Line " + std::to_string(line) + ": " + (words == std::string::npos ? "" : problem.substr(words + 2));
}

std::string noCarriageReturns(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

} // namespace

class Editor::Impl {
public:
    explicit Impl(Host host) : host_(std::move(host)) { list_ = host_.mods(); }

    bool draw();
    void leave() {
        leaving_ = true;
        if (!unsaved()) left_ = true;
    }
    std::vector<Finding> findings() { return current() ? current()->findings : std::vector<Finding>(); }
    bool leaving() const { return leaving_; }
    bool unsaved() const {
        return std::any_of(files_.begin(), files_.end(), [](const auto& file) { return file->unsaved(); });
    }
    void open(const std::string& name);
    void print(const std::string& name, const std::string& line) {
        messages_.push_back({name, line});
        if (messages_.size() > kMessages) messages_.pop_front();
        newMessage_ = true;
    }

private:
    struct File {
        std::string name, path;
        TextEditor text;
        std::size_t savedAt = 0;         // the text box's count of changes when it was last like the file
        bool gone = false;               // the file was deleted
        bool windowsLines = false;       // "\r\n"
        fs::file_time_type changed;      // of the file, when it was read or written here
        std::optional<std::string> newer; // what another program wrote, while there are changes here
        std::vector<Finding> findings;   // about the text as it was at checkedAt
        std::size_t checkedAt = SIZE_MAX, checkingAt = SIZE_MAX;
        Checking checking;               // while a check runs
        Clock::time_point typed, checkBegan;
        std::size_t typedAt = 0;
        std::string marked;              // which lines have a colour, and why
        bool unsaved() const { return gone || text.GetUndoIndex() != savedAt; }
    };

    File* current() { return current_ < files_.size() ? files_[current_].get() : nullptr; }
    const ModEntry* entry(const std::string& name) const {
        const auto found = std::find_if(list_.begin(), list_.end(), [&](const ModEntry& mod) { return mod.name == name; });
        return found == list_.end() ? nullptr : &*found;
    }
    std::string fileText(const File& file) const;
    bool save(File& file);
    void look(File& file);
    void check(File& file);
    void put(File& file, const std::string& text);
    void complete(TextEditor::AutoCompleteState& state);
    std::string create();

    void drawTools(float unit);
    void drawList(float unit);
    void drawText(float unit);
    void drawState(File& file);
    void drawFindings(File& file, float height);
    void go(File& file, int line);
    void drawMessages();
    void drawEvents(float unit);
    void drawNew(float unit);
    void drawLeaving(float unit);

    Host host_;
    std::vector<ModEntry> list_;
    Clock::time_point listed_{};
    std::vector<std::unique_ptr<File>> files_;
    std::size_t current_ = SIZE_MAX;
    struct Message {
        std::string name, line;
    };
    std::deque<Message> messages_;
    bool newMessage_ = false;
    std::string error_; // the last thing that went wrong here
    bool leaving_ = false, left_ = false;
    bool askNew_ = false;
    std::array<char, 41> newName_{};
    int newFrom_ = 0; // 0 is an empty mod
    std::string newProblem_;
    std::array<char, 40> filter_{};
    std::string shownEvent_;
};

std::string Editor::Impl::fileText(const File& file) const {
    const std::string text = file.text.GetText();
    if (!file.windowsLines) return text;
    std::string out;
    for (const char c : text) {
        if (c == '\n') out += '\r';
        out += c;
    }
    return out;
}

void Editor::Impl::open(const std::string& name) {
    for (std::size_t i = 0; i < files_.size(); ++i) {
        if (files_[i]->name != name) continue;
        current_ = i;
        files_[i]->text.SetFocus();
        return;
    }
    const ModEntry* mod = entry(name);
    if (!mod || mod->path.empty()) return;
    error_.clear();
    const auto text = readFile(toPath(mod->path));
    if (!text) {
        error_ = name + " can't be read.";
        return;
    }
    if (text->size() > kLargestFile) {
        error_ = name + " is too large for a mod.";
        return;
    }
    auto file = std::make_unique<File>();
    file->name = name;
    file->path = mod->path;
    file->windowsLines = text->find("\r\n") != std::string::npos;
    std::error_code ignored;
    file->changed = fs::last_write_time(toPath(file->path), ignored);
    TextEditor& box = file->text;
    box.SetPalette(TextEditor::GetLightPalette());
    box.SetLanguage(luau());
    box.SetTabSize(4);
    box.SetInsertSpacesOnTabs(false);
    // It remembers only the last bracket or quote that it closed, so typing the others would double them.
    box.SetCompletePairedGlyphs(false);
    box.SetShowWhitespacesEnabled(false);
    box.SetShowScrollbarMiniMapEnabled(false);
    box.SetText(*text);
    // The text box ends every last line.
    std::string plain = noCarriageReturns(*text);
    if (!plain.empty() && plain.back() != '\n') plain += '\n';
    if (box.GetText() != plain) {
        error_ = name + " has characters that aren't UTF-8, so it can't be changed here.";
        return;
    }
    TextEditor::AutoCompleteConfig config;
    config.triggerInStrings = true; // the names of events
    config.triggerCodePoints = ".";
    config.callback = [this](TextEditor::AutoCompleteState& state) { complete(state); };
    box.SetAutoCompleteConfig(&config);
    box.SetFocus();
    file->savedAt = file->typedAt = box.GetUndoIndex();
    files_.push_back(std::move(file));
    current_ = files_.size() - 1;
}

// Words that fit where the cursor is.
void Editor::Impl::complete(TextEditor::AutoCompleteState& state) {
    state.suggestions.clear();
    File* file = current();
    if (!file) return;
    std::string typed = state.searchTerm;
    if (const auto dot = typed.rfind('.'); dot != std::string::npos) {
        state.replacementStart.index += dot + 1;
        typed.erase(0, dot + 1);
    }
    const std::string line = file->text.GetSectionText({state.searchTermStart.line, 0}, state.replacementStart);
    const auto endsWith = [&](const std::string& end) { return line.size() >= end.size() && line.compare(line.size() - end.size(), end.size(), end) == 0; };
    std::vector<std::string> words;
    if (state.inString) {
        if (line.find("game.on(") == std::string::npos) return;
        for (const Event& event : host_.events) words.push_back(event.name);
    } else if (endsWith("player.")) {
        words = host_.playerFields;
        words.push_back("memory");
    } else if (endsWith("square.")) {
        words = host_.squareFields;
    } else if (endsWith("game.")) {
        words = host_.matchFields;
        words.insert(words.end(), {"on", "random", "memory", "pay", "give", "card", "ask", "give_card", "team_vote"});
    } else if (endsWith("math.")) {
        words = {"abs", "ceil", "clamp", "floor", "huge", "max", "min", "pi", "round", "sign", "sqrt"};
    } else if (endsWith("string.")) {
        words = {"byte", "char", "find", "format", "gsub", "len", "lower", "match", "rep", "split", "sub", "upper"};
    } else if (endsWith("table.")) {
        words = {"clear", "clone", "concat", "find", "insert", "remove", "sort", "unpack"};
    } else if (!endsWith(".") && !typed.empty()) {
        words = {"game", "player", "square", "function", "return", "local", "then", "else", "elseif", "end", "while", "repeat", "until",
                 "break", "continue", "true", "false", "nil", "and", "or", "not", "math", "string", "table", "ipairs", "pairs", "print",
                 "tonumber", "tostring", "type"};
    }
    for (const std::string& word : words)
        if (startsWith(word, typed) && word != typed) state.suggestions.push_back(word);
    std::sort(state.suggestions.begin(), state.suggestions.end());
}

bool Editor::Impl::save(File& file) {
    error_ = writeFile(toPath(file.path), fileText(file));
    if (!error_.empty()) return false;
    std::error_code ignored;
    file.changed = fs::last_write_time(toPath(file.path), ignored);
    file.savedAt = file.text.GetUndoIndex();
    file.gone = false;
    file.newer.reset();
    host_.saved();
    listed_ = {};
    return true;
}

// Replaces the text, in a way that Ctrl+Z can take back.
void Editor::Impl::put(File& file, const std::string& text) {
    const auto cursor = file.text.GetMainCursorPosition();
    const std::string plain = noCarriageReturns(text);
    if (plain != file.text.GetText()) file.text.ReplaceAllText(plain);
    file.text.SetCursor(cursor);
    file.windowsLines = text.find("\r\n") != std::string::npos;
    file.savedAt = file.text.GetUndoIndex();
    file.newer.reset();
}

// Whether another program changed the file.
void Editor::Impl::look(File& file) {
    std::error_code error;
    const auto changed = fs::last_write_time(toPath(file.path), error);
    if (error) {
        file.gone = !fs::exists(toPath(file.path), error) && !error;
        return;
    }
    if (changed == file.changed && !file.gone) return;
    auto text = readFile(toPath(file.path));
    if (!text) return;
    const bool wasGone = std::exchange(file.gone, false);
    file.changed = changed;
    if (*text == fileText(file)) {
        file.savedAt = file.text.GetUndoIndex();
        file.newer.reset();
    } else if (file.unsaved() || wasGone) {
        file.newer = std::move(text);
    } else {
        put(file, *text);
    }
}

// Checks the text a moment after the last key, a little in each frame, and marks the lines it is about.
void Editor::Impl::check(File& file) {
    const std::size_t at = file.text.GetUndoIndex();
    if (at != file.typedAt) {
        file.typedAt = at;
        file.typed = Clock::now();
    }
    if (at != file.checkingAt && Clock::now() - file.typed > std::chrono::milliseconds(400)) {
        file.checkingAt = at;
        file.checking = host_.check(file.name, file.text.GetText());
        file.checkBegan = Clock::now();
    }
    if (file.checking && at == file.checkingAt) {
        std::vector<Finding> found;
        if (file.checking(found)) {
            file.checking = nullptr;
            file.checkedAt = at;
            file.findings = std::move(found);
        } else if (Clock::now() - file.checkBegan > std::chrono::milliseconds(500)) {
            // A slow mod: what it found so far, rather than mistakes that may be repaired by now.
            file.checkedAt = at;
            file.findings = std::move(found);
        }
    }
    // Old marks stay while someone types, so that nothing flickers; the text box moves them along with their lines.
    if (file.checkedAt != at) return;
    std::map<int, Finding> lines;
    for (const Finding& each : file.findings) {
        if (each.line <= 0) continue;
        const auto [place, added] = lines.emplace(each.line, each);
        if (!added) place->second.error |= each.error, place->second.words += "\n" + each.words;
    }
    // A mod that works here can also have failed in a match.
    if (const ModEntry* mod = entry(file.name); mod && !file.unsaved())
        if (const int line = lineOf(file.name, mod->problem); line > 0) lines.emplace(line, Finding{line, true, inWords(file.name, mod->problem)});
    std::string marks = std::to_string(at);
    for (const auto& [line, each] : lines) marks += "\n" + std::to_string(line) + (each.error ? "!" : "?") + each.words;
    if (marks == file.marked) return;
    file.marked = std::move(marks);
    file.text.ClearMarkers();
    for (const auto& [line, each] : lines) {
        const ImU32 color = each.error ? kErrorLine : kHintLine;
        file.text.AddMarker(static_cast<std::size_t>(line - 1), color, color, "", each.words);
    }
}

void Editor::Impl::go(File& file, int line) {
    file.text.SetCursor({static_cast<std::size_t>(line - 1), 0});
    file.text.SetFocus();
}

void Editor::Impl::drawTools(float unit) {
    File* file = current();
    if (ImGui::Button("New...")) askNew_ = true;
    ImGui::SameLine();
    ImGui::BeginDisabled(!file || !file->unsaved());
    if (ImGui::Button("Save")) save(*file);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Ctrl+S. The game uses the mod at once.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!file);
    if (ImGui::Button("Find") && file) file->text.OpenFindReplaceWindow();
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Ctrl+F");
    ImGui::SameLine();
    if (ImGui::Button("Open folder")) host_.openFolder();
    if (!error_.empty()) {
        ImGui::SameLine(0.0f, unit);
        ImGui::PushStyleColor(ImGuiCol_Text, kRed);
        ImGui::TextUnformatted(error_.c_str());
        ImGui::PopStyleColor();
    }
    if (file && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) save(*file);
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, ImGuiInputFlags_RouteGlobal)) askNew_ = true;
}

void Editor::Impl::drawList(float) {
    const auto row = [&](const std::string& name, const ModEntry* mod) {
        const auto file = std::find_if(files_.begin(), files_.end(), [&](const auto& f) { return f->name == name; });
        const bool open = file != files_.end();
        const bool chosen = open && static_cast<std::size_t>(file - files_.begin()) == current_;
        const bool changed = open && (*file)->unsaved();
        const bool noScript = mod && mod->path.empty();
        ImGui::PushID(name.c_str());
        ImGui::BeginDisabled(noScript);
        const bool problem = mod && !mod->problem.empty();
        if (problem) ImGui::PushStyleColor(ImGuiCol_Text, kRed);
        if (ImGui::Selectable(((changed ? "* " : "") + name + "###mod").c_str(), chosen)) this->open(name);
        if (problem) ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", noScript ? "Only replaces files, so there is no script to change." : !mod ? "The file is gone." :
                                    problem ? inWords(name, mod->problem).c_str() : changed ? "Not saved yet" : "Running");
        }
        ImGui::PopID();
    };
    for (const ModEntry& mod : list_) row(mod.name, &mod);
    for (std::size_t i = 0; i < files_.size(); ++i)
        if (!entry(files_[i]->name)) row(std::string(files_[i]->name), nullptr);
    if (list_.empty() && files_.empty()) ImGui::TextDisabled("No mods yet");
}

// One line about the mod: does it run, and is it this version?
void Editor::Impl::drawState(File& file) {
    if (file.newer) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Another program changed this file.");
        ImGui::SameLine();
        if (ImGui::Button("Use that version")) put(file, std::string(*file.newer));
        ImGui::SameLine();
        if (ImGui::Button("Keep mine")) file.newer.reset();
        return;
    }
    const ModEntry* mod = entry(file.name);
    // The last answer stays until the next one, a moment after the last key.
    const auto errors = std::count_if(file.findings.begin(), file.findings.end(), [](const Finding& each) { return each.error; });
    int line = 0;
    std::string words;
    ImU32 color = kGrey;
    if (errors > 0) {
        words = errors == 1 ? "This doesn't work yet. See the mistake below." : "This doesn't work yet. See the " + std::to_string(errors) + " mistakes below.";
        color = kRed;
    } else if (file.gone) {
        words = "The file was deleted. Save to make it again.";
    } else if (file.unsaved()) {
        words = "Not saved. The game uses it when you save.";
    } else if (mod && !mod->problem.empty()) {
        words = (mod->state == ModEntry::State::SwitchedOff ? "Switched off. " : "") + inWords(file.name, mod->problem);
        line = lineOf(file.name, mod->problem);
        color = kRed;
    } else if (mod && mod->state == ModEntry::State::Running) {
        words = "Running in the game.";
        color = kGreen;
    } else {
        words = "Not running.";
    }
    if (errors == 0 && file.checking && file.checkedAt == file.checkingAt) words += " Still checking...";
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(words.c_str());
    ImGui::PopStyleColor();
    if (line > 0) {
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) go(file, line);
    }
}

// What the check found, mistakes first. A click goes to the line.
void Editor::Impl::drawFindings(File& file, float height) {
    if (file.findings.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(255, 255, 255, 255));
    ImGui::BeginChild("findings", {0.0f, height}, ImGuiChildFlags_Borders);
    int go = 0, id = 0;
    for (const bool error : {true, false}) {
        for (const Finding& each : file.findings) {
            if (each.error != error) continue;
            const std::string where = each.line > 0 ? (error ? "Line " : "Hint, line ") + std::to_string(each.line) + ": " : error ? "" : "Hint: ";
            const std::string words = where + each.words;
            const float width = ImGui::GetContentRegionAvail().x;
            const ImVec2 size = ImGui::CalcTextSize(words.c_str(), nullptr, false, width);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushID(id++);
            if (ImGui::Selectable("##finding", false, 0, {width, size.y})) go = each.line;
            ImGui::PopID();
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, error ? kRed : kBlue, words.c_str(), nullptr, width);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    if (go > 0) this->go(file, go);
}

void Editor::Impl::drawMessages() {
    ImGui::PushFont(findFont());
    for (const Message& message : messages_) {
        ImGui::PushStyleColor(ImGuiCol_Text, kGrey);
        ImGui::TextUnformatted((message.name + ":").c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextUnformatted(message.line.c_str());
    }
    ImGui::PopFont();
    if (messages_.empty()) ImGui::TextDisabled("What mods write with print(...) shows up here.");
    // Follows the newest line, unless the player scrolled up.
    if (std::exchange(newMessage_, false) && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetFontSize() * 2) ImGui::SetScrollHereY(1.0f);
}

void Editor::Impl::drawText(float unit) {
    File* file = current();
    // The findings get some of the room of messages that aren't there.
    const bool found = file && !file->findings.empty();
    const float messages = unit * (found && messages_.empty() ? 3.0f : 8.0f), findings = unit * (messages_.empty() ? 9.0f : 6.0f);
    if (!file) {
        ImGui::BeginChild("nothing", {0.0f, -messages}, ImGuiChildFlags_Borders);
        ImGui::TextWrapped("Choose a mod on the left, or make a new one. Each time you save, the game uses the new version at once, also during a match.");
        ImGui::EndChild();
    } else {
        look(*file);
        check(*file);
        drawState(*file);
        ImGui::PushFont(findFont());
        ImGui::PushID(file);
        const float below = messages + (found ? findings + ImGui::GetStyle().ItemSpacing.y : 0.0f);
        file->text.Render("text", {0.0f, -below}, ImGuiChildFlags_Borders);
        ImGui::PopID();
        ImGui::PopFont();
        drawFindings(*file, findings);
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(255, 255, 255, 255));
    ImGui::BeginChild("messages", {0.0f, 0.0f}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    drawMessages();
    if (ImGui::BeginPopupContextWindow()) {
        if (ImGui::MenuItem("Clear")) messages_.clear();
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void Editor::Impl::drawEvents(float unit) {
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Search what mods can change", filter_.data(), filter_.size());
    ImGui::BeginChild("events", {0.0f, 0.0f}, ImGuiChildFlags_Borders);
    ImGui::PushTextWrapPos(0.0f);
    const std::string wanted = lower(filter_.data());
    for (const Event& event : host_.events) {
        if (lower(event.name + " " + event.about).find(wanted) == std::string::npos) continue;
        const bool shown = shownEvent_ == event.name;
        if (ImGui::Selectable(event.name.c_str(), shown)) shownEvent_ = shown ? "" : event.name;
        if (!shown || shownEvent_.empty()) continue;
        ImGui::Indent(unit * 0.5f);
        ImGui::TextDisabled("(%s)", event.arguments.c_str());
        ImGui::TextUnformatted(event.about.c_str());
        File* file = current();
        ImGui::BeginDisabled(!file);
        if (ImGui::Button("Add to this mod") && file) {
            const std::string text = file->text.GetText();
            const std::string gap = text.empty() ? "" : text.back() == '\n' ? "\n" : "\n\n";
            const std::size_t last = file->text.GetLineCount() - 1;
            file->text.InsertSectionText({last, SIZE_MAX}, gap + "game.on(\"" + event.name + "\", function(" + event.arguments + ")\n\treturn " +
                                                               event.arguments.substr(event.arguments.rfind(' ') + 1) + "\nend)\n");
            file->text.SetFocus();
        }
        ImGui::EndDisabled();
        ImGui::Unindent(unit * 0.5f);
        ImGui::Spacing();
    }
    if (wanted.empty()) {
        const auto list = [](const std::vector<std::string>& names) {
            std::string all;
            for (const std::string& name : names) all += (all.empty() ? "" : ", ") + name;
            return all;
        };
        ImGui::Separator();
        ImGui::TextDisabled("A player has");
        ImGui::TextUnformatted(list(host_.playerFields).c_str());
        ImGui::TextDisabled("A square has");
        ImGui::TextUnformatted(list(host_.squareFields).c_str());
        ImGui::TextDisabled("game has");
        ImGui::TextUnformatted(list(host_.matchFields).c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

// Returns why the new mod can't be made.
std::string Editor::Impl::create() {
    std::string name = newName_.data();
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (name.empty()) return "Type a name.";
    // Names that every system takes.
    static const std::string kAllowed = "abcdefghijklmnopqrstuvwxyz0123456789 _-";
    if (lower(name).find_first_not_of(kAllowed) != std::string::npos || name.front() == ' ')
        return "Use only letters, digits, spaces, - and _.";
    for (const char* reserved : {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "lpt1", "lpt2", "lpt3"})
        if (lower(name) == reserved) return "Windows doesn't allow that name.";
    name += ".luau";
    const fs::path path = toPath(host_.folder) / toPath(name);
    std::error_code error;
    if (fs::exists(path, error)) return "There is a mod of that name.";
    for (const auto& file : files_)
        if (lower(file->name) == lower(name)) return "There is a mod of that name.";
    fs::create_directories(toPath(host_.folder), error);
    const std::string problem = writeFile(path, newFrom_ == 0 ? kEmptyMod : kExamples[newFrom_ - 1].text);
    if (!problem.empty()) return problem;
    host_.saved();
    list_ = host_.mods();
    open(name);
    return "";
}

void Editor::Impl::drawNew(float unit) {
    if (std::exchange(askNew_, false)) {
        newName_ = {};
        newFrom_ = 0;
        newProblem_.clear();
        ImGui::OpenPopup("New mod");
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal("New mod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(unit * 16);
    bool make = ImGui::InputText("Name", newName_.data(), newName_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SetNextItemWidth(unit * 16);
    if (ImGui::BeginCombo("Start from", newFrom_ == 0 ? "nothing" : kExamples[newFrom_ - 1].name)) {
        if (ImGui::Selectable("nothing", newFrom_ == 0)) newFrom_ = 0;
        for (int i = 0; i < static_cast<int>(std::size(kExamples)); ++i)
            if (ImGui::Selectable(kExamples[i].name, newFrom_ == i + 1)) newFrom_ = i + 1;
        ImGui::EndCombo();
    }
    if (newFrom_ > 0) {
        // The first lines of an example say what it does.
        std::string text = kExamples[newFrom_ - 1].text, about;
        for (std::size_t at = 0; startsWith(text.substr(at, 2), "--");) {
            const std::size_t end = std::min(text.find('\n', at), text.size());
            about += (about.empty() ? "" : " ") + text.substr(std::min(at + 3, end), end - std::min(at + 3, end));
            at = std::min(end + 1, text.size());
        }
        ImGui::PushTextWrapPos(unit * 22);
        ImGui::TextDisabled("%s", about.c_str());
        ImGui::PopTextWrapPos();
    }
    if (!newProblem_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kRed);
        ImGui::TextUnformatted(newProblem_.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    make |= ImGui::Button("Create", {unit * 6, 0});
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancel", {unit * 6, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (make) newProblem_ = create();
    if (cancel || (make && newProblem_.empty())) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Editor::Impl::drawLeaving(float unit) {
    constexpr const char* kTitle = "Unsaved changes";
    if (!leaving_) return;
    if (!unsaved()) {
        left_ = true;
        return;
    }
    if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    std::string names;
    for (const auto& file : files_)
        if (file->unsaved()) names += (names.empty() ? "" : ", ") + file->name;
    ImGui::PushTextWrapPos(unit * 26);
    ImGui::Text("Save your changes to %s?", names.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    bool done = false;
    if (ImGui::Button("Save", {unit * 7, 0})) {
        bool all = true;
        for (const auto& file : files_)
            if (file->unsaved()) all &= save(*file);
        done = true;
        (all ? left_ : leaving_) = all;
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't save", {unit * 7, 0})) done = left_ = true;
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {unit * 7, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        done = true;
        leaving_ = false;
    }
    if (done) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

bool Editor::Impl::draw() {
    if (Clock::now() - listed_ > std::chrono::milliseconds(200)) {
        listed_ = Clock::now();
        list_ = host_.mods();
    }
    const float unit = ImGui::GetFontSize();
    drawTools(unit);
    // The outer columns keep their width, and the text gets what is left.
    if (ImGui::BeginTable("columns", 3, ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_BordersInnerV,
                          ImGui::GetContentRegionAvail())) {
        ImGui::TableSetupColumn("mods", ImGuiTableColumnFlags_WidthFixed, unit * 11);
        ImGui::TableSetupColumn("text", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("events", ImGuiTableColumnFlags_WidthFixed, unit * 16);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::BeginChild("list");
        drawList(unit);
        ImGui::EndChild();
        ImGui::TableNextColumn();
        ImGui::BeginChild("middle");
        drawText(unit);
        ImGui::EndChild();
        ImGui::TableNextColumn();
        ImGui::BeginChild("right");
        drawEvents(unit);
        ImGui::EndChild();
        ImGui::EndTable();
    }
    drawNew(unit);
    drawLeaving(unit);
    return !left_;
}

Editor::Editor(Host host) : impl_(std::make_unique<Impl>(std::move(host))) {}
Editor::~Editor() = default;
bool Editor::draw() { return impl_->draw(); }
void Editor::leave() { impl_->leave(); }
bool Editor::leaving() const { return impl_->leaving(); }
bool Editor::unsaved() const { return impl_->unsaved(); }
std::vector<Finding> Editor::findings() const { return impl_->findings(); }
void Editor::open(const std::string& name) { impl_->open(name); }
void Editor::print(const std::string& name, const std::string& line) { impl_->print(name, line); }

void Editor::loadFont(float size, float density) {
    if (!(size > 0.0f) || findFont()) return;
    ImFontConfig config;
    std::strncpy(config.Name, kFontName, sizeof(config.Name) - 1);
    config.OversampleH = 2;
    static const ImWchar ranges[] = {0x20, 0x17F, 0x2010, 0x2026, 0x20AC, 0x20AC, 0};
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryCompressedTTF(kMono_compressed_data, static_cast<int>(kMono_compressed_size), size, &config, ranges);
    if (font) font->Scale = 1.0f / density;
}

} // namespace modeditor
