#include "engine/editor/panels/profiler_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/editor/editor_theme.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* ProfilerPanel::name() const {
    return "Profiler";
}

PanelId ProfilerPanel::panelId() const {
    return PanelId::Profiler;
}

void ProfilerPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    const bool usingMonoFont = theme::pushMonospaceFont();
    ImGui::Text("FPS: %.1f", context.framesPerSecond());
    ImGui::Text("Frame: %.2f ms", context.deltaTime() * 1000.0f);
    ImGui::Text("Time: %.2f s", context.totalTime());
    ImGui::Separator();

    const int count = context.frameTimeHistoryCount();
    if (count > 0) {
        ImGui::PlotLines(
            "Frame Time",
            context.frameTimeHistory().data(),
            count,
            0,
            nullptr,
            0.0f,
            40.0f,
            ImVec2(0.0f, 90.0f));
    } else {
        ImGui::TextUnformatted("Frame statistics are warming up.");
    }

    if (usingMonoFont) {
        theme::popFont();
    }
    ImGui::End();
}

}  // namespace engine::editor
