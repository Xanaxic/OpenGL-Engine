#include "engine/editor/panels/inspector_panel.h"

#include "engine/editor/editor_context.h"

#include <ImGui/imgui.h>

namespace engine::editor {

namespace {

const char* entityLabel(const int entityId) {
    switch (entityId) {
        case 1:
            return "Camera";
        case 2:
            return "Lights";
        case 3:
            return "Skybox / Environment";
        case 4:
            return "Static Models";
        case 5:
            return "Transparent Objects";
        case 6:
            return "Debug Helpers";
        default:
            return nullptr;
    }
}

}  // namespace

const char* InspectorPanel::name() const {
    return "Inspector";
}

PanelId InspectorPanel::panelId() const {
    return PanelId::Inspector;
}

void InspectorPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    if (const char* selectedEntity = entityLabel(context.selectedEntityId()); selectedEntity != nullptr) {
        ImGui::Text("Selection: %s", selectedEntity);
        ImGui::Separator();
        ImGui::TextUnformatted("Structured component inspection will be provided by the scene layer.");
    } else if (!context.selectedAssetPath().empty()) {
        ImGui::TextUnformatted("Selected Asset");
        ImGui::Separator();
        ImGui::TextWrapped("%s", context.selectedAssetPath().c_str());
    } else {
        ImGui::TextUnformatted("Nothing selected.");
        ImGui::Separator();
        ImGui::TextUnformatted("Select a scene node or asset to inspect details here.");
    }

    ImGui::End();
}

}  // namespace engine::editor
