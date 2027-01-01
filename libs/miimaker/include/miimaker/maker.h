// The Mii maker's screen, drawn with Dear ImGui.
#pragma once

#include <imgui.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "miimaker/faces.h"

namespace miimaker {

// What the maker needs from the program it runs in.
struct Host {
    // The picture to show at `place` (0 is the large one), or 0 while there is none. `turn` is in radians.
    std::function<ImTextureID(int place, const mii::Mii& mii, float turn, int size)> face;
    // Saves the Mii, and fills in its ID if it has none. Returns an empty string on success, otherwise the error.
    std::function<std::string(mii::Mii& mii)> save;
    std::vector<ImU32> skin, hair, eyes, mouth, glasses, favorite;  // colors, in the order of a Mii's numbers
};

class Maker {
public:
    // Changes `mii`, or makes a new one.
    Maker(Host host, std::optional<mii::Mii> mii);
    ~Maker();

    // Adds the maker's fonts to ImGui. Call it between frames, and again after a change of `scale` (1 for a
    // window with 1920x1080 pixels).
    void loadFonts(float scale);

    bool draw();        // one frame over the whole ImGui viewport; false once the player has left
    void leave();       // as the "Exit" button does: at once, or after a question about unsaved changes
    bool leaving() const;
    bool unsaved() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace miimaker
