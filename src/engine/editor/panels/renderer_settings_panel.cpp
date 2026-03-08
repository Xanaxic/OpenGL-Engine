#include "engine/editor/panels/renderer_settings_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/environment_state.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* RendererSettingsPanel::name() const {
    return "Renderer Settings";
}

PanelId RendererSettingsPanel::panelId() const {
    return PanelId::RendererSettings;
}

void RendererSettingsPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    ImGui::Text("Viewport: %d x %d", context.viewportWidth(), context.viewportHeight());
    ImGui::Text("Scene input: %s", context.viewportFocused() || context.viewportHovered() ? "viewport" : "editor");

    if (auto* renderContext = context.renderContext(); renderContext != nullptr) {
        if (auto* environmentState = renderContext->environmentState(); environmentState != nullptr) {
            ImGui::Separator();
            ImGui::TextUnformatted("General");
            ImGui::Checkbox("Animate Time", &environmentState->animateTime);
            ImGui::SliderFloat("Time Of Day", &environmentState->timeOfDayNormalized, 0.0f, 1.0f);
            ImGui::SliderFloat("Time Scale", &environmentState->timeScale, 0.0f, 0.10f);
            ImGui::Separator();
            ImGui::TextUnformatted("HDR / Bloom");
            ImGui::SliderFloat("Exposure", &environmentState->exposure, 0.25f, 2.5f);
            ImGui::Checkbox("Enable HDR", &environmentState->enableHdr);
            ImGui::Checkbox("Enable Bloom", &environmentState->enableBloom);
            ImGui::SliderFloat("Bloom Strength", &environmentState->bloomStrength, 0.0f, 2.0f);
            ImGui::Separator();
            ImGui::TextUnformatted("Environment");
            ImGui::SliderFloat("Ambient", &environmentState->ambientStrength, 0.05f, 0.60f);
            ImGui::SliderFloat("Sun Intensity", &environmentState->sunIntensity, 0.10f, 3.0f);
            ImGui::Checkbox("Enable SSAO", &environmentState->enableSsao);
            environmentState->forceRecalculate();
        } else {
            ImGui::Separator();
            ImGui::TextUnformatted("Renderer state is not available for this frame.");
        }
    }

    ImGui::End();
}

}  // namespace engine::editor
