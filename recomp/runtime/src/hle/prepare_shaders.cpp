// Prepares every shader on the player's list before the game starts, so that none has to be compiled
// in the middle of play. Aurora queues the list at startup: the shaders this copy has met before, and
// those in initial_pipeline_cache.db beside the program (see tools/shader_list.py).
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <imgui.h>

#include "aurora_events.h"
#include "prepare_shaders.h"
#include "runtime_log.h"

namespace {
void DrawProgress(uint32_t done, uint32_t total) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 size(viewport->Size.x * 0.5f, 0.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size);
    if (ImGui::Begin("Preparing graphics", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                                        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings)) {
        char count[32];
        std::snprintf(count, sizeof(count), "%u / %u", done, total);
        ImGui::SetWindowFontScale(std::max(1.0f, viewport->Size.y / 480.0f));
        ImGui::TextUnformatted("Preparing graphics...");
        ImGui::ProgressBar(static_cast<float>(done) / static_cast<float>(total), ImVec2(-1.0f, 0.0f), count);
    }
    ImGui::End();
}
} // namespace


void FS_PrepareShaders() {
    using Clock = std::chrono::steady_clock;
    // A shader that never finishes must not keep the game from starting. It is waited for when used.
    constexpr auto kLimit = std::chrono::minutes(3);
    const uint32_t total = aurora_get_queued_pipeline_count();
    if (total == 0) return;
    const auto start = Clock::now();
    uint32_t left = total;
    while (left != 0 && Clock::now() - start < kLimit) {
        UpdateAuroraAndProcessEvents();
        if (aurora_begin_frame()) {
            DrawProgress(total - left, total);
            aurora_end_frame();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        left = std::min(aurora_get_queued_pipeline_count(), total);
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    RT_LOG(RT_TAG_RUNTIME) << "prepared " << total - left << " of " << total << " shaders in " << ms << " ms" << std::endl;
}
