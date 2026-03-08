#include "engine/editor/panels/scene_hierarchy_panel.h"

#include "engine/editor/editor_context.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* SceneHierarchyPanel::name() const {
    return "Scene Hierarchy";
}

PanelId SceneHierarchyPanel::panelId() const {
    return PanelId::SceneHierarchy;
}

void SceneHierarchyPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    struct SceneNode {
        int id;
        const char* label;
    };

    static const SceneNode nodes[] = {
        {1, "Camera"},
        {2, "Lights"},
        {3, "Skybox / Environment"},
        {4, "Static Models"},
        {5, "Transparent Objects"},
        {6, "Debug Helpers"},
    };

    ImGui::TextUnformatted("Current Scene");
    ImGui::Separator();
    for (const SceneNode& node : nodes) {
        const bool selected = context.selectedEntityId() == node.id;
        if (ImGui::Selectable(node.label, selected)) {
            context.setSelectedEntityId(node.id);
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Scenario-backed object data will replace these placeholders.");
    ImGui::End();
}

}  // namespace engine::editor
