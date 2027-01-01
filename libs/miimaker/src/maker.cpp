#include "miimaker/maker.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <utility>

#include "art.h"
#include "font_inter.h"

namespace miimaker {
namespace {
namespace art = boardeditor::art;

constexpr float kHeader = 92, kStrip = 42, kFooter = 64, kLeft = 560;
constexpr ImU32 kPanel = IM_COL32(14, 22, 48, 235);
constexpr ImU32 kYellow = IM_COL32(255, 214, 40, 255);
constexpr ImU32 kGreen = IM_COL32(64, 190, 130, 255);

// How the little pictures show a part.
struct View {
    float turn;             // some parts show better from the side
    float half, middle;     // what is cut out of the picture of the whole head: half its size, and its height
};
constexpr View kHead{0, 0.42f, 0.5f}, kSide{-0.45f, 0.48f, 0.52f};
constexpr View kUpper{0, 0.27f, 0.50f}, kNoseView{-0.45f, 0.26f, 0.56f}, kLower{0, 0.27f, 0.62f};

using mii::Mii;
using Part = std::uint8_t Mii::*;

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 operator*(ImVec2 a, float b) { return {a.x * b, a.y * b}; }

enum Tab { kAbout, kFace, kHair, kBrows, kEyes, kNose, kMouth, kGlasses, kBeard, kMole, kTabs };
constexpr const char* kTabNames[kTabs] = {"About", "Face", "Hair", "Eyebrows", "Eyes",
                                          "Nose",  "Mouth", "Glasses", "Beard", "Mole"};
constexpr const char* kHelp[kTabs] = {
    "Give your Mii a name. Height and build show on the board.",
    "Choose the shape of the head, the skin, and wrinkles or make-up.",
    "Choose a hairstyle and its color.",
    "Choose the eyebrows, then move them with the sliders.",
    "Choose the eyes, then move them with the sliders.",
    "Choose the nose.",
    "Choose the mouth.",
    "Choose glasses, or none.",
    "Choose a mustache and a beard, or none.",
    "Add a mole and put it in its place.",
};

mii::Limit limitOf(Part part) {
    for (const mii::Limit& limit : mii::limits())
        if (limit.field == part) return limit;
    return {"", part, 0, 0};
}

bool cancelPressed() {
    return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
}

bool same(const Mii& a, const Mii& b) { return mii::encode(a) == mii::encode(b); }
} // namespace

class Maker::Impl {
public:
    Impl(Host host, std::optional<Mii> mii) : host_(std::move(host)), random_(std::random_device{}()) {
        mii_ = mii ? *mii : plain();
        changing_ = mii.has_value();
        saved_ = mii_;
        history_.push_back(mii_);
        name_ = mii::toUtf8(mii_.name);
        creator_ = mii::toUtf8(mii_.creator);
    }

    void loadFonts(float scale) {
        ImFontAtlas* const atlas = ImGui::GetIO().Fonts;
        if (atlas->Fonts.empty()) atlas->AddFontDefault();  // stays the program's own font
        const auto add = [&](float size) {
            return atlas->AddFontFromMemoryCompressedTTF(kInter_compressed_data, static_cast<int>(kInter_compressed_size),
                                                         std::max(8.0f, std::round(size * scale)), nullptr,
                                                         atlas->GetGlyphRangesDefault());
        };
        fonts_.small = add(19);
        fonts_.normal = add(23);
        fonts_.large = add(46);
        fontScale_ = scale;
    }

    bool draw();
    void leave() {
        if (unsaved()) ask_ = true;
        else open_ = false;
    }
    bool leaving() const { return !open_ || ask_ || asking_; }
    bool unsaved() const { return !same(mii_, saved_); }

private:
    float px(float v) const { return v * u_; }
    void header(ImVec2 a, ImVec2 b);
    void strip(ImVec2 a, ImVec2 b);
    void footer(ImVec2 a, ImVec2 b);
    void beginPanel(const char* id, ImVec2 pos, ImVec2 size);
    void endPanel();
    void facePanel();
    void tabs();
    void partPanel();
    void aboutPanel();
    void question();
    void keys();

    bool button(const char* label, ImVec2 size, art::Look look, bool enabled = true);
    void heading(const char* text);
    // Pictures of the Mii with each value of a part.
    void choices(int group, int count, View view, const std::function<void(Mii&, int)>& put,
                 const std::function<bool(int)>& chosen);
    void choices(Part part, View view);
    void swatches(const char* label, Part part, const std::vector<ImU32>& colors);
    void slider(const char* label, Part part, const char* less, const char* more, bool upwards = false);
    bool textField(const char* label, std::string& text, std::u16string& field);

    void pickName();
    void remember();
    void go(int step);
    bool save();
    void say(std::string message, bool bad) {
        message_ = std::move(message);
        messageBad_ = bad;
        messageUntil_ = ImGui::GetTime() + (bad ? 8 : 5);
    }

    Host host_;
    std::mt19937 random_;
    art::Fonts fonts_;
    float fontScale_ = 1, u_ = 1;   // u_: pixels per unit of the 1920x1080 design
    Mii mii_, saved_;
    bool changing_ = false;         // a Mii that is already in the list
    std::vector<Mii> history_;
    std::size_t now_ = 0;
    std::string name_, creator_;
    Tab tab_ = kAbout;
    float turn_ = 0;
    std::string message_;
    bool messageBad_ = false;
    double messageUntil_ = 0;
    bool busy_ = false;             // in the last frame, a list was open or something was being changed
    bool open_ = true, ask_ = false, asking_ = false;
};

// ---------------------------------------------------------------- widgets

bool Maker::Impl::button(const char* label, ImVec2 size, art::Look look, bool enabled) {
    ImGui::PushID(label);
    if (!enabled) ImGui::BeginDisabled();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##b", size, ImGuiButtonFlags_EnableNav);
    const float down = ImGui::IsItemActive() ? px(2) : 0;
    const ImVec2 from{a.x, a.y + down}, to{a.x + size.x, a.y + size.y + down};
    if (!enabled) look = art::Look::Off;
    else if (ImGui::IsItemHovered() && look == art::Look::Blue) look = art::Look::Gold;
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    art::glossy(dl, from, to, px(9), look);
    art::centered(dl, fonts_.normal, std::min(size.y * 0.46f, px(26)), (from + to) * 0.5f, label,
                  enabled ? art::kWhite : IM_COL32(215, 222, 232, 255), px(2));
    if (!enabled) ImGui::EndDisabled();
    ImGui::PopID();
    return pressed;
}

void Maker::Impl::heading(const char* text) {
    ImGui::Dummy({0, px(4)});
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    dl->AddRectFilledMultiColor(a, {a.x + width, a.y + px(30)}, IM_COL32(60, 92, 190, 255), IM_COL32(60, 92, 190, 0),
                                IM_COL32(60, 92, 190, 0), IM_COL32(60, 92, 190, 255));
    art::text(dl, fonts_.normal, px(20), {a.x + px(8), a.y + px(4)}, text, art::kWhite, px(1.2f));
    ImGui::Dummy({width, px(32)});
}

void Maker::Impl::beginPanel(const char* id, ImVec2 pos, ImVec2 size) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, px(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(18), px(14)});
    ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
}

void Maker::Impl::endPanel() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void Maker::Impl::choices(int group, int count, View view, const std::function<void(Mii&, int)>& put,
                          const std::function<bool(int)>& chosen) {
    const float gap = px(12);
    const float width = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((width + gap) / (px(count > 12 ? 138 : 190) + gap)));
    const float size = std::floor((width - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    ImGui::PushID(group);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    for (int i = 0; i < count; ++i) {
        if (i % columns != 0) ImGui::SameLine();
        ImGui::PushID(i);
        const ImVec2 a = ImGui::GetCursorScreenPos(), b{a.x + size, a.y + size};
        const bool pressed = ImGui::InvisibleButton("##c", {size, size}, ImGuiButtonFlags_EnableNav);
        if (pressed) put(mii_, i);
        if (ImGui::IsItemVisible()) {
            ImDrawList* const dl = ImGui::GetWindowDrawList();
            const bool on = chosen(i), hovered = ImGui::IsItemHovered();
            art::gradientBox(dl, a, b, px(12), hovered ? IM_COL32(250, 252, 255, 255) : IM_COL32(214, 226, 246, 255),
                             hovered ? IM_COL32(206, 226, 255, 255) : IM_COL32(164, 186, 222, 255));
            Mii other = mii_;
            put(other, i);
            if (const ImTextureID face = host_.face(1 + group * 100 + i, other, view.turn, 256)) {
                const float inset = px(4);
                dl->AddImage(face, {a.x + inset, a.y + inset}, {b.x - inset, b.y - inset},
                             {0.5f - view.half, view.middle - view.half}, {0.5f + view.half, view.middle + view.half});
            }
            if (on) dl->AddRect(a, b, kYellow, px(12), 0, px(5));
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
}

void Maker::Impl::choices(Part part, View view) {
    int group = 0;  // a number of its own for every part
    while (mii::limits()[static_cast<std::size_t>(group)].field != part) ++group;
    choices(group, limitOf(part).max + 1, view, [part](Mii& m, int i) { m.*part = static_cast<std::uint8_t>(i); },
            [this, part](int i) { return mii_.*part == i; });
}

void Maker::Impl::swatches(const char* label, Part part, const std::vector<ImU32>& colors) {
    ImGui::PushID(label);
    const float size = px(46);
    const ImVec2 start = ImGui::GetCursorPos();
    ImGui::SetCursorPosY(start.y + (size - ImGui::GetTextLineHeight()) / 2);
    ImGui::TextUnformatted(label);
    for (std::size_t i = 0; i < colors.size(); ++i) {
        ImGui::SetCursorPos({start.x + px(190) + static_cast<float>(i) * px(58), start.y});
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 a = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##s", {size, size}, ImGuiButtonFlags_EnableNav)) mii_.*part = static_cast<std::uint8_t>(i);
        const bool on = mii_.*part == i;
        const ImVec2 middle{a.x + size / 2, a.y + size / 2};
        ImDrawList* const dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(middle, px(21), on ? kYellow : ImGui::IsItemHovered() ? art::kWhite : IM_COL32(120, 136, 170, 255));
        dl->AddCircleFilled(middle, on ? px(16) : px(19), colors[i]);
        ImGui::PopID();
    }
    ImGui::SetCursorPos({start.x, start.y + size});
    ImGui::Dummy({0, 0});
    ImGui::PopID();
}

void Maker::Impl::slider(const char* label, Part part, const char* less, const char* more, bool upwards) {
    const mii::Limit limit = limitOf(part);
    const float start = ImGui::GetCursorPosX();
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(start + px(190));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(178, 194, 222, 255));
    const float wide = px(76);
    ImGui::SetCursorPosX(start + px(190) + wide - ImGui::CalcTextSize(less).x);
    ImGui::TextUnformatted(less);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    // A Mii's heights count downwards.
    const int min = limit.min, max = part == &Mii::height || part == &Mii::build ? 127 : limit.max;
    int value = upwards ? min + max - mii_.*part : mii_.*part;
    ImGui::SetNextItemWidth(px(420));
    if (ImGui::SliderInt("##v", &value, min, max, "", ImGuiSliderFlags_NoInput)) {
        value = std::clamp(value, min, max);
        mii_.*part = static_cast<std::uint8_t>(upwards ? min + max - value : value);
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(178, 194, 222, 255));
    ImGui::TextUnformatted(more);
    ImGui::PopStyleColor();
    ImGui::PopID();
}

bool Maker::Impl::textField(const char* label, std::string& text, std::u16string& field) {
    const float start = ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(start + px(190));
    ImGui::SetNextItemWidth(px(420));
    ImGui::PushID(label);
    char buffer[4 * mii::kNameLength + 1];
    std::snprintf(buffer, sizeof buffer, "%s", text.c_str());
    // Whatever does not fit in a Mii goes away again at once.
    const auto cut = [](ImGuiInputTextCallbackData* data) {
        const std::string typed(data->Buf, static_cast<std::size_t>(data->BufTextLen));
        const std::string kept = mii::toUtf8(mii::fromUtf8(typed).substr(0, mii::kNameLength));
        if (kept.size() < typed.size())
            data->DeleteChars(static_cast<int>(kept.size()), static_cast<int>(typed.size() - kept.size()));
        return 0;
    };
    const bool changed = ImGui::InputText("##t", buffer, sizeof buffer, ImGuiInputTextFlags_CallbackEdit, cut);
    if (changed) {
        field = mii::fromUtf8(buffer).substr(0, mii::kNameLength);
        text = mii::toUtf8(field);
    }
    ImGui::PopID();
    return changed;
}

// ---------------------------------------------------------------- panels

void Maker::Impl::facePanel() {
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float side = std::min(room.x, room.y - px(150));
    const float left = a.x + (room.x - side) / 2;
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    const ImU32 color = mii_.favoriteColor < host_.favorite.size() ? host_.favorite[mii_.favoriteColor] : art::kWhite;
    art::gradientBox(dl, {left, a.y}, {left + side, a.y + side}, px(18), art::mix(color, art::kWhite, 0.75f),
                     art::mix(color, art::kWhite, 0.25f));
    if (const ImTextureID face = host_.face(0, mii_, turn_, 448))
        dl->AddImage(face, {left, a.y}, {left + side, a.y + side});
    ImGui::SetCursorScreenPos({left, a.y});
    ImGui::InvisibleButton("##face", {side, side});
    if (ImGui::IsItemActive()) turn_ = std::remainder(turn_ + ImGui::GetIO().MouseDelta.x / side * 3.0f, 6.2831853f);
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) turn_ = 0;

    ImGui::SetCursorScreenPos({a.x, a.y + side + px(16)});
    const std::string shown = name_.empty() ? "No name yet" : name_;
    art::centered(dl, fonts_.large, px(36), {a.x + room.x / 2, a.y + side + px(40)}, shown.c_str(),
                  name_.empty() ? IM_COL32(178, 194, 222, 255) : art::kWhite, px(2.4f));
    const ImVec2 size{(room.x - px(12)) / 2, px(54)};
    ImGui::SetCursorScreenPos({a.x, a.y + side + px(80)});
    if (button("Surprise me", size, art::Look::Orange)) {
        shuffle(mii_, random_);
        if (name_.empty()) pickName();
    }
    ImGui::SetCursorScreenPos({a.x + size.x + px(12), a.y + side + px(80)});
    if (button("Face forward", size, art::Look::Blue, turn_ != 0)) turn_ = 0;
}

void Maker::Impl::tabs() {
    const float gap = px(8);
    const float width = (ImGui::GetContentRegionAvail().x - gap * (kTabs - 1)) / static_cast<float>(kTabs);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, px(14)});
    for (int i = 0; i < kTabs; ++i) {
        if (i > 0) ImGui::SameLine();
        if (button(kTabNames[i], {width, px(48)}, tab_ == i ? art::Look::Gold : art::Look::Blue)) tab_ = static_cast<Tab>(i);
    }
    ImGui::PopStyleVar();
}

void Maker::Impl::aboutPanel() {
    ImGui::Dummy({0, px(6)});
    textField("Name", name_, mii_.name);
    ImGui::SameLine();
    // For players without a keyboard at hand.
    if (button("Pick one", {px(130), ImGui::GetFrameHeight()}, art::Look::Blue)) pickName();
    textField("Made by", creator_, mii_.creator);

    const float start = ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Birthday");
    ImGui::SameLine(start + px(190));
    static constexpr const char* kMonths[] = {"Not given", "January", "February", "March", "April", "May", "June",
                                              "July", "August", "September", "October", "November", "December"};
    static constexpr int kDays[] = {0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int month = std::min<int>(mii_.birthMonth, 12), day = mii_.birthDay;
    ImGui::SetNextItemWidth(px(250));
    bool changed = ImGui::Combo("##month", &month, kMonths, 13, 13);
    if (month > 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(px(162));
        changed |= ImGui::InputInt("##day", &day);
    }
    if (changed) {
        mii_.birthMonth = static_cast<std::uint8_t>(month);
        mii_.birthDay = static_cast<std::uint8_t>(month == 0 ? 0 : std::clamp(day, 1, kDays[month]));
    }

    ImGui::Dummy({0, px(2)});
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Gender");
    ImGui::SameLine(start + px(190));
    if (button("Male", {px(150), px(46)}, mii_.female ? art::Look::Blue : art::Look::Gold)) mii_.female = false;
    ImGui::SameLine();
    if (button("Female", {px(150), px(46)}, mii_.female ? art::Look::Gold : art::Look::Blue)) mii_.female = true;
    ImGui::Dummy({0, px(2)});
    swatches("Favorite color", &Mii::favoriteColor, host_.favorite);
    ImGui::Dummy({0, px(2)});
    slider("Height", &Mii::height, "Short", "Tall");
    slider("Build", &Mii::build, "Slim", "Wide");
}

void Maker::Impl::partPanel() {
    // The colors and sliders stay in place while the pictures below them scroll.
    switch (tab_) {
    case kFace: swatches("Skin", &Mii::skinColor, host_.skin); break;
    case kHair: {
        const ImVec2 row = ImGui::GetCursorPos();
        swatches("Color", &Mii::hairColor, host_.hair);
        ImGui::SetCursorPos({row.x + px(690), row.y});
        if (button("Flip", {px(130), px(46)}, mii_.hairFlipped ? art::Look::Gold : art::Look::Blue))
            mii_.hairFlipped = !mii_.hairFlipped;
        break;
    }
    case kBrows:
        swatches("Color", &Mii::browColor, host_.hair);
        slider("Position", &Mii::browY, "Lower", "Higher", true);
        slider("Spacing", &Mii::browX, "Close", "Apart");
        slider("Size", &Mii::browSize, "Small", "Large");
        slider("Angle", &Mii::browRotation, "Down", "Up");
        break;
    case kEyes:
        swatches("Color", &Mii::eyeColor, host_.eyes);
        slider("Position", &Mii::eyeY, "Lower", "Higher", true);
        slider("Spacing", &Mii::eyeX, "Close", "Apart");
        slider("Size", &Mii::eyeSize, "Small", "Large");
        slider("Angle", &Mii::eyeRotation, "Down", "Up");
        break;
    case kNose:
        slider("Position", &Mii::noseY, "Lower", "Higher", true);
        slider("Size", &Mii::noseSize, "Small", "Large");
        break;
    case kMouth:
        swatches("Color", &Mii::mouthColor, host_.mouth);
        slider("Position", &Mii::mouthY, "Lower", "Higher", true);
        slider("Size", &Mii::mouthSize, "Small", "Large");
        break;
    case kGlasses:
        swatches("Color", &Mii::glassesColor, host_.glasses);
        slider("Position", &Mii::glassesY, "Lower", "Higher", true);
        slider("Size", &Mii::glassesSize, "Small", "Large");
        break;
    case kBeard:
        swatches("Color", &Mii::facialHairColor, host_.hair);
        slider("Position", &Mii::mustacheY, "Lower", "Higher", true);
        slider("Mustache size", &Mii::mustacheSize, "Small", "Large");
        break;
    default: break;
    }
    ImGui::BeginChild(kTabNames[tab_], {0, 0}, ImGuiChildFlags_NavFlattened);
    switch (tab_) {
    case kAbout: aboutPanel(); break;
    case kFace:
        heading("Shape");
        choices(&Mii::faceShape, kHead);
        heading("Wrinkles and make-up");
        choices(&Mii::faceFeature, kHead);
        break;
    case kHair: choices(&Mii::hairType, kSide); break;
    case kBrows: choices(&Mii::browType, kUpper); break;
    case kEyes: choices(&Mii::eyeType, kUpper); break;
    case kNose: choices(&Mii::noseType, kNoseView); break;
    case kMouth: choices(&Mii::mouthType, kLower); break;
    case kGlasses: choices(&Mii::glassesType, kHead); break;
    case kBeard:
        heading("Mustache");
        choices(&Mii::mustacheType, kLower);
        heading("Beard");
        choices(&Mii::beardType, kHead);
        break;
    case kMole:
        choices(60, 2, kHead, [](Mii& m, int i) { m.mole = i != 0; }, [this](int i) { return mii_.mole == (i != 0); });
        ImGui::Dummy({0, px(6)});
        ImGui::BeginDisabled(!mii_.mole);
        slider("Up and down", &Mii::moleY, "Lower", "Higher", true);
        slider("Sideways", &Mii::moleX, "Left", "Right");
        slider("Size", &Mii::moleSize, "Small", "Large");
        ImGui::EndDisabled();
        break;
    default: break;
    }
    ImGui::EndChild();
}

void Maker::Impl::header(ImVec2 a, ImVec2 b) {
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    art::gradientBox(dl, a, b, 0, IM_COL32(226, 232, 250, 255), IM_COL32(250, 252, 255, 255));
    dl->AddRectFilled({a.x, b.y - px(6)}, b, kGreen);
    const ImVec2 p{a.x + px(64), a.y + px(22)}, q{a.x + px(610), a.y + px(70)};
    dl->AddRectFilled({p.x, p.y + px(3)}, {q.x, q.y + px(3)}, IM_COL32(0, 0, 0, 60), px(24));
    art::gradientBox(dl, p, q, px(24), IM_COL32(52, 196, 140, 255), IM_COL32(12, 128, 92, 255));
    // A round badge with a plain smiling face.
    const ImVec2 m{a.x + px(58), a.y + px(44)};
    dl->AddCircleFilled({m.x, m.y + px(3)}, px(35), IM_COL32(0, 0, 0, 60));
    dl->AddCircleFilled(m, px(35), art::kWhite);
    dl->AddCircleFilled(m, px(30), IM_COL32(255, 206, 60, 255));
    dl->AddCircleFilled({m.x - px(10), m.y - px(6)}, px(4), art::kInk);
    dl->AddCircleFilled({m.x + px(10), m.y - px(6)}, px(4), art::kInk);
    dl->PathArcTo({m.x, m.y + px(2)}, px(14), 0.35f, 2.79f);
    dl->PathStroke(art::kInk, 0, px(4));
    art::text(dl, fonts_.large, px(32), {a.x + px(106), a.y + px(26)}, "Mii Maker", art::kWhite, px(2.4f));

    float x = b.x - px(24);
    const auto next = [&](const char* label, float width, art::Look look, bool enabled = true) {
        x -= px(width);
        ImGui::SetCursorScreenPos({x, a.y + px(16)});
        x -= px(10);
        return button(label, {px(width), px(52)}, look, enabled);
    };
    if (next("Exit", 96, art::Look::Blue)) leave();
    if (next("Save", 110, art::Look::Orange, unsaved() || !changing_)) save();
    x -= px(14);
    if (next("Redo", 104, art::Look::Blue, now_ + 1 < history_.size())) go(1);
    if (next("Undo", 104, art::Look::Blue, now_ > 0)) go(-1);
}

void Maker::Impl::strip(ImVec2 a, ImVec2 b) {
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, IM_COL32(6, 10, 24, 235));
    const bool message = ImGui::GetTime() < messageUntil_;
    const ImU32 color = !message ? art::kWhite : messageBad_ ? IM_COL32(255, 150, 130, 255) : IM_COL32(170, 255, 190, 255);
    art::text(dl, fonts_.normal, px(23), {a.x + px(30), a.y + px(8)}, message ? message_.c_str() : kHelp[tab_], color);
}

void Maker::Impl::footer(ImVec2 a, ImVec2 b) {
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    art::gradientBox(dl, a, b, 0, IM_COL32(244, 248, 255, 255), IM_COL32(214, 224, 244, 255));
    dl->AddRectFilled(a, {b.x, a.y + px(5)}, kGreen);
    float x = a.x + px(24);
    const float y = a.y + px(16), size = px(18);
    const auto hint = [&](const char* key, const char* what) {
        const float k = fonts_.small->CalcTextSizeA(size, FLT_MAX, 0, key).x + px(16);
        const float w = fonts_.small->CalcTextSizeA(size, FLT_MAX, 0, what).x;
        dl->AddRectFilled({x, y}, {x + k + w + px(28), y + px(36)}, IM_COL32(150, 170, 200, 255), px(18));
        art::gradientBox(dl, {x + px(8), y + px(5)}, {x + px(8) + k, y + px(31)}, px(5), IM_COL32(255, 255, 255, 255),
                         IM_COL32(208, 214, 224, 255));
        art::centered(dl, fonts_.small, size, {x + px(8) + k / 2, y + px(18)}, key, art::kInk);
        art::text(dl, fonts_.small, size, {x + k + px(15), y + px(8)}, what, art::kWhite, px(1.6f));
        x += k + w + px(38);
    };
    hint("Drag the face", "Turn it");
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors;     // Dear ImGui sets it on a Mac
    hint(mac ? "Cmd+Z" : "Ctrl+Z", "Undo");
    hint(mac ? "Cmd+S" : "Ctrl+S", "Save");
    if ((ImGui::GetIO().BackendFlags & ImGuiBackendFlags_HasGamepad) == 0) return;
    hint("Shoulder buttons", "Next page");
    hint("Right face button", "Exit");
}

void Maker::Impl::question() {
    if (ask_) ImGui::OpenPopup("Unsaved");
    ask_ = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(24), px(20)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(14));
    asking_ = ImGui::BeginPopupModal("Unsaved", nullptr,
                                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    if (asking_) {
        ImGui::TextUnformatted("Save this Mii before you leave?");
        ImGui::Dummy({0, px(10)});
        const ImVec2 size{px(170), px(50)};
        if (button("Save", size, art::Look::Orange)) {
            if (save()) open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (button("Don't save", size, art::Look::Blue)) {
            open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (button("Cancel", size, art::Look::Blue) || (cancelPressed() && !ImGui::IsWindowAppearing())) {
            asking_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

// ---------------------------------------------------------------- changes

void Maker::Impl::pickName() {
    static constexpr const char* kNames[] = {"Alex", "Ariel", "Bailey", "Billie", "Casey", "Charlie", "Dana", "Eden",
                                             "Frankie", "Gale", "Harper", "Jamie", "Jordan", "Kai", "Lee", "Logan",
                                             "Morgan", "Noel", "Pat", "Quinn", "Riley", "Robin", "Sam", "Taylor"};
    const std::string before = name_;
    while (name_ == before) name_ = kNames[random_() % std::size(kNames)];
    mii_.name = mii::fromUtf8(name_);
}

void Maker::Impl::remember() {
    // A slider that is being dragged or a name that is being typed is one change.
    if (ImGui::IsAnyItemActive() || same(mii_, history_[now_])) return;
    history_.resize(now_ + 1);
    history_.push_back(mii_);
    constexpr std::size_t kMost = 200;
    if (history_.size() > kMost) history_.erase(history_.begin());
    now_ = history_.size() - 1;
}

void Maker::Impl::go(int step) {
    if ((step < 0 && now_ == 0) || (step > 0 && now_ + 1 >= history_.size())) return;
    now_ = step < 0 ? now_ - 1 : now_ + 1;
    const mii::MiiId id = mii_.id;
    mii_ = history_[now_];
    mii_.id = id;
    history_[now_].id = id;
    name_ = mii::toUtf8(mii_.name);
    creator_ = mii::toUtf8(mii_.creator);
}

bool Maker::Impl::save() {
    if (mii_.name.empty()) {
        tab_ = kAbout;
        say("Give your Mii a name first.", true);
        return false;
    }
    const std::string error = host_.save(mii_);
    if (!error.empty()) {
        say(error, true);
        return false;
    }
    history_[now_] = saved_ = mii_;
    changing_ = true;
    say("Saved. You can pick this Mii in \"Choose a Mii\" now.", false);
    return true;
}

void Maker::Impl::keys() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || asking_) return;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) tab_ = static_cast<Tab>((tab_ + kTabs - 1) % kTabs);
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) tab_ = static_cast<Tab>((tab_ + 1) % kTabs);
    if (cancelPressed() && !busy_) leave();
    if (!(io.KeyCtrl || io.KeySuper)) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Z)) go(io.KeyShift ? 1 : -1);
    if (ImGui::IsKeyPressed(ImGuiKey_Y)) go(1);
    if (ImGui::IsKeyPressed(ImGuiKey_S, false)) save();
}

bool Maker::Impl::draw() {
    const ImGuiViewport* const view = ImGui::GetMainViewport();
    const ImVec2 a = view->Pos, b = a + view->Size;
    u_ = std::min(view->Size.x / 1920, view->Size.y / 1080);

    ImGuiStyle& style = ImGui::GetStyle();
    const ImGuiStyle old = style;
    const float oldGlobal = ImGui::GetIO().FontGlobalScale;
    ImGui::GetIO().FontGlobalScale = u_ / fontScale_;   // the font may be for another size of window
    ImGui::PushFont(fonts_.normal); // after the scale, which it uses
    style = ImGuiStyle();
    ImGui::StyleColorsDark();
    style.WindowPadding = {0, 0};
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.FramePadding = {px(9), px(6)};
    style.ItemSpacing = {px(10), px(10)};
    style.ItemInnerSpacing = {px(6), px(6)};
    style.FrameRounding = px(7);
    style.PopupRounding = px(10);
    style.ScrollbarSize = px(16);
    style.ScrollbarRounding = px(8);
    style.GrabRounding = px(7);
    style.GrabMinSize = px(26);
    const auto color = [&style](ImGuiCol c, ImU32 v) { style.Colors[c] = ImGui::ColorConvertU32ToFloat4(v); };
    color(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    color(ImGuiCol_PopupBg, IM_COL32(18, 28, 60, 255));
    color(ImGuiCol_FrameBg, IM_COL32(44, 60, 112, 255));
    color(ImGuiCol_FrameBgHovered, IM_COL32(58, 80, 146, 255));
    color(ImGuiCol_FrameBgActive, IM_COL32(66, 92, 168, 255));
    color(ImGuiCol_Button, IM_COL32(24, 126, 196, 255));
    color(ImGuiCol_ButtonHovered, IM_COL32(40, 160, 226, 255));
    color(ImGuiCol_ButtonActive, IM_COL32(18, 100, 160, 255));
    color(ImGuiCol_Header, IM_COL32(24, 126, 196, 200));
    color(ImGuiCol_HeaderHovered, IM_COL32(40, 160, 226, 220));
    color(ImGuiCol_HeaderActive, IM_COL32(18, 100, 160, 255));
    color(ImGuiCol_SliderGrab, IM_COL32(255, 206, 60, 255));
    color(ImGuiCol_SliderGrabActive, IM_COL32(255, 226, 120, 255));
    color(ImGuiCol_NavCursor, art::kWhite);
    color(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    color(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 6, 24, 150));

    ImGui::SetNextWindowPos(a);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::Begin("Mii maker", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking);
    ImDrawList* const dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, IM_COL32(6, 10, 24, 255));
    const float headerEnd = std::round(a.y + px(kHeader)), top = std::round(a.y + px(kHeader + kStrip));
    const float bottom = std::round(b.y - px(kFooter)), gap = px(14);
    art::gradientBox(dl, {a.x, top}, {b.x, bottom}, 0, IM_COL32(34, 92, 150, 255), IM_COL32(20, 122, 128, 255));
    keys();
    const float height = bottom - top - 2 * gap;
    beginPanel("face", {a.x + gap, top + gap}, {px(kLeft), height});
    facePanel();
    endPanel();
    const float left = a.x + 2 * gap + px(kLeft);
    beginPanel("parts", {left, top + gap}, {b.x - gap - left, height});
    tabs();
    partPanel();
    endPanel();
    header(a, {b.x, headerEnd});
    strip({a.x, headerEnd}, {b.x, top});
    footer({a.x, bottom}, b);
    question();
    busy_ = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    ImGui::End();
    remember();

    style = old;
    ImGui::GetIO().FontGlobalScale = oldGlobal;
    ImGui::PopFont();
    return open_;
}

Maker::Maker(Host host, std::optional<Mii> mii) : impl_(std::make_unique<Impl>(std::move(host), std::move(mii))) {}
Maker::~Maker() = default;
void Maker::loadFonts(float scale) { impl_->loadFonts(scale); }
bool Maker::draw() { return impl_->draw(); }
void Maker::leave() { impl_->leave(); }
bool Maker::leaving() const { return impl_->leaving(); }
bool Maker::unsaved() const { return impl_->unsaved(); }

} // namespace miimaker
