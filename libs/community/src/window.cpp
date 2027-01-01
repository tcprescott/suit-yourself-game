#include "community/window.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "boardeditor/preview.h"

namespace community {
namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

std::string date(std::int64_t milliseconds) {
    const std::time_t t = static_cast<std::time_t>(milliseconds / 1000);
    std::tm day{};
#ifdef _WIN32
    if (gmtime_s(&day, &t) != 0) return {};
#else
    if (gmtime_r(&t, &day) == nullptr) return {};
#endif
    char text[48];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
    return text;
}

std::string statusText(const Status& status) {
    switch (status.step) {
    case Status::Step::Waiting: return "Waiting for the other downloads...";
    case Status::Step::Downloading: {
        char size[48] = "";
        if (status.bytes >= 100000) std::snprintf(size, sizeof size, " %.1f MB", static_cast<double>(status.bytes) / 1e6);
        return "Downloading the " + status.what + "..." + size;
    }
    case Status::Step::Unpacking: return "Unpacking...";
    default: return status.message;
    }
}

bool outdated(const Installed& have, const Entry& entry) { return entry.updated > have.updated || entry.version != have.version; }

// Whether the page was not on screen in the last frame. It may be in a tab, which ImGui doesn't tell. A window that is
// opened again can have a new ImGui context, which counts its frames from 0.
bool appearing(int& lastFrame) {
    const int frame = ImGui::GetFrameCount();
    const bool yes = frame != lastFrame && frame != lastFrame + 1;
    lastFrame = frame;
    return yes;
}

void text(const std::string& s) { ImGui::TextUnformatted(s.c_str(), s.c_str() + s.size()); }
void faint(const std::string& s) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    text(s);
    ImGui::PopStyleColor();
}

} // namespace

void BoardsWindow::draw(const BoardsHost& host) {
    if (appearing(lastFrame_)) {
        boards_.rescan();
        boards_.refresh();
        confirm_.clear();
        error_.clear();
        selectedAt_ = ImGui::GetTime();
        boardFocused_ = false;
        focusList_ = 8; // the window only settles after a few frames
    }
    bool back = host.back && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) && !ImGui::IsAnyItemActive() &&
                !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    const float em = ImGui::GetFontSize();
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float width = ImGui::GetContentRegionAvail().x;
    const auto entries = boards_.list();
    const std::string problem = boards_.listError();

    ImGui::PushTextWrapPos(0);
    if (entries->empty()) {
        if (!problem.empty()) {
            text(problem);
            if (ImGui::Button("Try again")) boards_.refresh(true);
        } else {
            text("Getting the list of boards from the community site...");
        }
        ImGui::PopTextWrapPos();
        if (back) host.back();
        return;
    }
    if (!problem.empty()) {
        text("This is the list from the last time. " + problem);
        ImGui::SameLine();
        if (ImGui::SmallButton("Try again")) boards_.refresh(true);
    }

    // The search takes what the others leave.
    const float choice = std::min(em * 11, width * 0.25f);
    const float refresh = ImGui::CalcTextSize("Refresh").x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SetNextItemWidth(std::max(em * 6, width - choice * 2 - refresh - gap * 3));
    ImGui::InputTextWithHint("##search", "Search names and authors", search_, sizeof search_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(choice);
    ImGui::Combo("##show", &show_, "All boards\0Standard Rules\0Easy Rules\0Downloaded\0Updates\0");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(choice);
    ImGui::Combo("##sort", &sort_, "Newest first\0Last updated\0By name\0");
    ImGui::SameLine();
    ImGui::BeginDisabled(boards_.loadingList());
    if (ImGui::Button("Refresh")) boards_.refresh(true);
    ImGui::EndDisabled();

    const float height = std::max(em * 8, ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing()); // a line is below
    const float left = std::clamp(width * 0.36f, em * 14, em * 28);
    drawList(*entries, host, left, height);
    ImGui::SameLine();
    if (ImGui::BeginChild("board", {width - left - gap, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        // As it was in the last frame: ImGui has already left the window when B is seen here.
        const bool here = std::exchange(boardFocused_, ImGui::IsWindowFocused());
        if (here && !ImGui::IsAnyItemActive()) {
            // Back to the list: B, or left from whatever is at the left edge.
            const ImGuiWindow* window = ImGui::GetCurrentWindow();
            const bool atEdge = window->NavRectRel[ImGuiNavLayer_Main].Min.x < em * 2;
            if (back || (atEdge && (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft, false) ||
                                    ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft, false)))) {
                focusList_ = 4;
                back = false;
            }
        }
        ImGui::PushTextWrapPos(0);
        const auto it = std::find_if(entries->begin(), entries->end(), [&](const Entry& e) { return e.slug == selected_; });
        if (it != entries->end()) drawBoard(*it, host);
        else faint("Choose a board to see more about it.");
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    faint("Boards by the Custom Street community, from fortunestreetmodding.github.io");
    ImGui::PopTextWrapPos();
    if (back) host.back();
}

void BoardsWindow::drawList(const std::vector<Entry>& entries, const BoardsHost& host, float width, float height) {
    const auto installed = boards_.installed();
    const std::string search = lower(search_);
    std::vector<const Entry*> shown;
    for (const Entry& e : entries) {
        const auto have = installed.find(e.slug);
        if (show_ == 1 && e.easy) continue;
        if (show_ == 2 && !e.easy) continue;
        if (show_ >= 3 && have == installed.end()) continue;
        if (show_ == 4 && !outdated(have->second, e)) continue;
        if (!search.empty() && lower(e.name).find(search) == std::string::npos && lower(e.authors).find(search) == std::string::npos) continue;
        shown.push_back(&e);
    }
    std::stable_sort(shown.begin(), shown.end(), [&](const Entry* a, const Entry* b) {
        if (sort_ == 0) return a->uploaded > b->uploaded;
        if (sort_ == 1) return a->updated > b->updated;
        return lower(a->name) < lower(b->name);
    });
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
    if (ImGui::BeginChild("boards", {width, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened)) {
        if (shown.empty()) faint(show_ == 3 ? "You have not downloaded any boards yet." : show_ == 4 ? "All of your boards are up to date." : "No board fits.");
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(shown.size()));
        if (focusList_ > 0 && !shown.empty()) {
            auto at = std::find_if(shown.begin(), shown.end(), [&](const Entry* e) { return e->slug == selected_; });
            if (at == shown.end()) {
                at = shown.begin();
                selected_ = (*at)->slug;
                selectedAt_ = ImGui::GetTime();
            }
            clipper.IncludeItemByIndex(static_cast<int>(at - shown.begin()));
        }
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const Entry& e = *shown[static_cast<std::size_t>(i)];
                ImGui::PushID(e.slug.c_str());
                const float right = ImGui::GetContentRegionMax().x;
                if (focusList_ > 0 && e.slug == selected_) {
                    --focusList_;
                    ImGui::SetKeyboardFocusHere();
                }
                const bool pressed = ImGui::Selectable("##board", e.slug == selected_);
                // With keys or a controller, the board that they reach is shown at once.
                const bool reached = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
                if ((pressed || reached) && e.slug != selected_) {
                    selected_ = e.slug;
                    selectedAt_ = ImGui::GetTime();
                    layout_ = 0;
                    confirm_.clear();
                    error_.clear();
                }
                // From the list to what can be done with the board.
                if (reached && (pressed || ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false) ||
                                ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight, false)))
                    focusBoard_ = true;
                const auto have = installed.find(e.slug);
                const Status status = boards_.status(e.slug);
                const char* mark = status.busy()                             ? "..."
                                   : status.step == Status::Step::Failed     ? "Failed"
                                   : have == installed.end()                 ? ""
                                   : outdated(have->second, e)               ? "Update"
                                   : !host.problem(have->second.folder).empty() ? "Can't be played"
                                                                             : "Downloaded";
                const float markAt = right - ImGui::CalcTextSize(mark).x;
                ImGui::SameLine(0, 0);
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const ImVec2 origin{ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x, at.y};
                const float end = ImGui::GetWindowPos().x + markAt - ImGui::GetFontSize() * 0.6f;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->PushClipRect(origin, {end, origin.y + ImGui::GetTextLineHeight() + 2}, true);
                dl->AddText(origin, ImGui::GetColorU32(ImGuiCol_Text), e.name.c_str());
                dl->PopClipRect();
                ImGui::SetCursorPosX(markAt);
                ImGui::TextDisabled("%s", mark);
                ImGui::PopID();
            }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void BoardsWindow::drawBoard(const Entry& e, const BoardsHost& host) {
    ImGui::PushID(e.slug.c_str());
    text(e.name);
    if (!e.authors.empty()) faint("by " + e.authors);
    const float em = ImGui::GetFontSize();

    // A board is only fetched when the player stays on it for a moment.
    static const Preview kNone;
    std::shared_ptr<const Preview> preview;
    if (ImGui::GetTime() - selectedAt_ > 0.25) preview = boards_.preview(e);
    const Preview& p = preview ? *preview : kNone;
    const ImVec2 a = ImGui::GetCursorScreenPos();
    // As large as it can be with the buttons and a few lines about the board below it.
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const ImVec2 size{room.x, std::max(em * 10, room.y - em * 17)};
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b{a.x + size.x, a.y + size.y};
    if (!p.layouts.empty() && p.error.empty()) {
        layout_ = std::clamp(layout_, 0, static_cast<int>(p.layouts.size()) - 1);
        boardeditor::drawPreview(dl, a, b, p.layouts[static_cast<std::size_t>(layout_)]);
    } else {
        dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg));
        const std::string& say = p.ready ? p.error : std::string("Loading the board...");
        const ImVec2 t = ImGui::CalcTextSize(say.c_str(), nullptr, false, size.x * 0.9f);
        dl->AddText(nullptr, 0, {a.x + (size.x - t.x) / 2, a.y + (size.y - t.y) / 2}, ImGui::GetColorU32(ImGuiCol_Text), say.c_str(), nullptr, size.x * 0.9f);
    }
    if (p.layouts.size() > 1) {
        if (ImGui::ArrowButton("previous", ImGuiDir_Left)) layout_ = (layout_ + static_cast<int>(p.layouts.size()) - 1) % static_cast<int>(p.layouts.size());
        ImGui::SameLine();
        if (ImGui::ArrowButton("next", ImGuiDir_Right)) layout_ = (layout_ + 1) % static_cast<int>(p.layouts.size());
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        text("Layout " + std::to_string(layout_ + 1) + " of " + std::to_string(p.layouts.size()));
    }

    // What to do with it.
    const auto installed = boards_.installed();
    const auto have = installed.find(e.slug);
    const Status status = boards_.status(e.slug);
    const Media media = boards_.media(e, p);
    const bool both = media.music && media.background;
    const std::string megabytes = media.bytes ? " (" + sizeText(*media.bytes) + ")" : "";
    if (std::exchange(focusBoard_, false)) ImGui::SetKeyboardFocusHere();
    if (status.busy()) {
        ImGui::AlignTextToFramePadding();
        text(statusText(status));
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) boards_.cancel(e.slug);
    } else if (have == installed.end()) {
        ImGui::BeginDisabled(p.ready && !p.error.empty());
        if (ImGui::Button("Download")) {
            boards_.install(e, media_);
            // The button goes away; the player's next step is the next board.
            if (ImGui::GetIO().NavVisible) focusList_ = 4;
        }
        ImGui::EndDisabled();
        if (media.any()) {
            ImGui::SameLine();
            ImGui::Checkbox(((both ? "With its music and background" : media.music ? "With its music" : "With its background") + megabytes + "###media").c_str(), &media_);
        }
    } else {
        const bool update = outdated(have->second, e);
        if (update) {
            if (ImGui::Button("Update")) boards_.install(e, media_ || have->second.media);
            ImGui::SameLine();
        } else if (media.any() && !have->second.media) {
            if (ImGui::Button(((both ? "Get its music and background" : media.music ? "Get its music" : "Get its background") + megabytes + "###media").c_str()))
                boards_.install(e, true);
            ImGui::SameLine();
        }
        if (confirm_ != e.slug) {
            if (ImGui::Button("Remove")) confirm_ = e.slug;
        } else if (ImGui::Button(have->second.edited ? "Remove, with your changes?" : "Remove for good?")) {
            confirm_.clear();
            error_ = boards_.remove(e.slug);
        }
        if (const std::string why = host.problem(have->second.folder); !why.empty()) {
            text("This version of the game can't play it yet: " + why);
        } else if (!update) {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            faint("It is in the Free Play list.");
        }
        if (update && have->second.edited) faint("You changed this board. Your version stays, in a folder of its own.");
    }
    if (const bool here = have != installed.end(); media.any() && !status.busy() && (!here || !have->second.media || outdated(have->second, e))) {
        const std::string what = both ? "The music and the background come" : media.music ? "The music comes" : "The background comes";
        faint(here && have->second.media ? "What is new in its music and background comes from " + media.site + "."
              : what + " from " + media.site + (media.bytes ? "." : media.measured ? ", which doesn't tell their size." : ". Asking for the size..."));
    }
    if (media.music && !host.mediaNote.empty()) faint(host.mediaNote);
    if (!error_.empty()) text(error_);
    if (!status.busy() && !status.message.empty()) {
        text(status.message);
        if (ImGui::SmallButton("OK")) boards_.clearStatus(e.slug);
    }

    ImGui::Spacing();
    if (!e.description.empty()) text(e.description);
    ImGui::Spacing();
    std::string facts = e.easy ? "Easy Rules" : "Standard Rules";
    if (p.settings) facts += ", target " + std::to_string(p.settings->targetAmount) + "G, starts with " + std::to_string(p.settings->initialCash) + "G";
    if (e.layouts > 1) facts += ", " + std::to_string(e.layouts) + " layouts";
    faint(facts);
    std::string dates;
    if (!e.version.empty()) dates = "Version " + e.version;
    if (e.updated > 0) dates += (dates.empty() ? "Updated " : ", updated ") + date(e.updated);
    if (!dates.empty()) faint(dates);
    if (!e.backgroundName.empty()) faint("Background: " + e.backgroundName);
    if (ImGui::SmallButton("Show on the community site")) host.openUrl(pageUrl(e));
    ImGui::PopID();
}

void PacksWindow::draw(const PacksHost& host) {
    if (appearing(lastFrame_)) {
        confirm_.clear();
        error_.clear();
    }
    ImGui::PushTextWrapPos(0);
    text("Texture packs replace the game's graphics with sharper ones. The resolution goes up with them, unless you chose one yourself (View > Resolution).");
    ImGui::Spacing();
    const auto installed = packs_.installed();
    const std::string current = host.current();
    if (ImGui::RadioButton("The game's own graphics", current.empty()) && !current.empty()) host.use("");
    for (const Pack& pack : packs()) {
        ImGui::PushID(pack.id.c_str());
        ImGui::Separator();
        const auto have = installed.find(pack.id);
        ImGui::BeginDisabled(have == installed.end());
        if (ImGui::RadioButton(pack.name.c_str(), current == pack.id) && current != pack.id) host.use(pack.id);
        ImGui::EndDisabled();
        ImGui::Indent();
        faint("by " + pack.author + (pack.license.empty() ? "" : ". License: " + pack.license));
        text(pack.about);
        const Status status = packs_.status(pack.id);
        if (status.busy()) {
            ImGui::AlignTextToFramePadding();
            text(statusText(status));
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) packs_.cancel(pack.id);
        } else {
            const bool there = have != installed.end();
            if (there) faint(std::to_string(have->second) + " pictures");
            if (pack.mod != 0) {
                if (ImGui::Button(there ? "Download again" : "Download")) packs_.download(pack);
            } else {
                text("It is on Google Drive, which programs may not read. Open its page, choose \"Download all\", then add the .zip files here, all at once.");
                if (ImGui::Button("Open its page")) host.openUrl(pack.page);
                ImGui::SameLine();
                if (ImGui::Button("Add the .zip files...")) host.chooseFiles(pack);
            }
            if (there) {
                ImGui::SameLine();
                if (confirm_ != pack.id) {
                    if (ImGui::Button("Remove")) confirm_ = pack.id;
                } else if (ImGui::Button("Remove for good?")) {
                    confirm_.clear();
                    if (current == pack.id) host.use("");
                    error_ = packs_.remove(pack.id);
                }
            }
            if (pack.mod != 0) {
                ImGui::SameLine();
                if (ImGui::Button("Show its page")) host.openUrl(pack.page);
            }
            if (!status.message.empty()) text(status.message);
        }
        ImGui::Unindent();
        ImGui::PopID();
    }
    if (!error_.empty()) text(error_);
    ImGui::PopTextWrapPos();
}

} // namespace community
