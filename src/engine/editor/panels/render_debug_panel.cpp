#include "engine/editor/panels/render_debug_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/editor/editor_theme.h"
#include "engine/renderer/render_context.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* RenderDebugPanel::name() const {
    return "Render Debug";
}

PanelId RenderDebugPanel::panelId() const {
    return PanelId::RenderDebug;
}

void RenderDebugPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    const bool usingMonoFont = theme::pushMonospaceFont();
    auto* renderContext = context.renderContext();
    if (renderContext != nullptr) {
        const auto& views = renderContext->debugViews();
        static int selectedIndex = 0;
        if (views.empty()) {
            ImGui::TextUnformatted("No debug textures registered.");
        } else {
            if (selectedIndex >= static_cast<int>(views.size())) {
                selectedIndex = 0;
            }

            if (ImGui::BeginCombo("View", views[selectedIndex].name.c_str())) {
                for (int index = 0; index < static_cast<int>(views.size()); ++index) {
                    const bool selected = index == selectedIndex;
                    if (ImGui::Selectable(views[index].name.c_str(), selected)) {
                        selectedIndex = index;
                    }
                    if (selected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            const auto& activeView = views[selectedIndex];
            if (activeView.textureId != 0) {
                ImGui::Image(
                    reinterpret_cast<ImTextureID>(static_cast<intptr_t>(activeView.textureId)),
                    ImVec2(360.0f, 220.0f),
                    ImVec2(0.0f, 1.0f),
                    ImVec2(1.0f, 0.0f));
            }

            ImGui::Separator();
            for (int index = 0; index < static_cast<int>(views.size()); ++index) {
                if (ImGui::Selectable(views[index].name.c_str(), index == selectedIndex)) {
                    selectedIndex = index;
                }
            }
        }
    }

    if (usingMonoFont) {
        theme::popFont();
    }
    ImGui::End();
}

}  // namespace engine::editor
