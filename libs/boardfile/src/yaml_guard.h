#pragma once
// Looks at a YAML text before anything is built from it. An alias ("*name") repeats what an anchor ("&name") marks, so
// a text of a few hundred KB can stand for terabytes. Aliases may be used, but what they stand for counts in full.
#include <cstddef>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/yaml.h>

namespace boardfile {

class YamlGuard : YAML::EventHandler {
public:
    // Why the text must not be read, or an empty text. Throws YAML::Exception if it is not valid YAML.
    static std::string problem(const std::string& yaml) {
        std::istringstream stream(yaml);
        YamlGuard guard;
        try {
            YAML::Parser(stream).HandleNextDocument(guard);
        } catch (const Refused& refused) {
            return refused.why;
        }
        return {};
    }

private:
    // The largest known board settings hold about 42 KB of text.
    static constexpr std::size_t kMostItems = 50000, kMostText = 4u << 20, kLongestKey = 1000, kDeepest = 32;

    struct Refused { const char* why; };
    struct Size { std::size_t items = 0, text = 0; };
    struct Open {
        YAML::anchor_t anchor;
        Size before;         // of everything ahead of it
        bool map;
        bool keyNext = true;
    };

    void add(const Size& size) {
        total_.items += size.items;
        total_.text += size.text;
        if (total_.items > kMostItems || total_.text > kMostText) throw Refused{"The file holds too much."};
        // Every place in the file that is reported names the keys that lead to it.
        if (open_.empty() || !open_.back().map) return;
        if (open_.back().keyNext && size.text > kLongestKey) throw Refused{"The file has a name that is too long."};
        open_.back().keyNext = !open_.back().keyNext;
    }
    void scalar(YAML::anchor_t anchor, std::size_t length) {
        const Size size{1, length};
        if (anchor) anchors_[anchor] = size;
        add(size);
    }
    void begin(YAML::anchor_t anchor, bool map) {
        if (open_.size() >= kDeepest) throw Refused{"The file is nested too deeply."};
        open_.push_back({anchor, total_, map});
    }
    void end() {
        const Open done = open_.back();
        open_.pop_back();
        const Size size{total_.items - done.before.items + 1, total_.text - done.before.text};
        if (done.anchor) anchors_[done.anchor] = size;
        total_ = done.before;
        add(size);
    }

    void OnDocumentStart(const YAML::Mark&) override {}
    void OnDocumentEnd() override {}
    void OnNull(const YAML::Mark&, YAML::anchor_t anchor) override { scalar(anchor, 0); }
    void OnAlias(const YAML::Mark&, YAML::anchor_t anchor) override {
        const auto known = anchors_.find(anchor);
        if (known == anchors_.end()) throw Refused{"The file has a part that contains itself."};
        add(known->second);
    }
    void OnScalar(const YAML::Mark&, const std::string&, YAML::anchor_t anchor, const std::string& value) override {
        scalar(anchor, value.size());
    }
    void OnSequenceStart(const YAML::Mark&, const std::string&, YAML::anchor_t anchor, YAML::EmitterStyle::value) override {
        begin(anchor, false);
    }
    void OnSequenceEnd() override { end(); }
    void OnMapStart(const YAML::Mark&, const std::string&, YAML::anchor_t anchor, YAML::EmitterStyle::value) override {
        begin(anchor, true);
    }
    void OnMapEnd() override { end(); }

    Size total_;
    std::vector<Open> open_;
    std::map<YAML::anchor_t, Size> anchors_;
};

} // namespace boardfile
