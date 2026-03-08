#include "engine/editor/panels/scene_hierarchy_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/scenario_registry.h"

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

    const engine::runtime::IScenario* activeScenario = nullptr;
    if (auto* registry = context.scenarioRegistry(); registry != nullptr) {
        activeScenario = registry->activeScenario();
    }

    if (activeScenario == nullptr) {
        ImGui::TextUnformatted("No active scenario.");
        ImGui::End();
        return;
    }

    ImGui::Text("Current Scene: %s", activeScenario->getName());
    ImGui::Separator();

    const auto& nodes = activeScenario->sceneNodes();
    if (nodes.empty()) {
        ImGui::TextUnformatted("This scenario does not expose scene nodes.");
        ImGui::End();
        return;
    }

    for (const auto& node : nodes) {
        const bool selected = context.selectedEntityId() == node.id;
        if (ImGui::Selectable(node.label.c_str(), selected)) {
            context.setSelectedEntityId(node.id);
            context.setSelectedAssetPath({});
        }
        if (node.editableTransform) {
            ImGui::SameLine();
            ImGui::TextDisabled("[editable]");
        }
        if (!node.description.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("- %s", node.description.c_str());
        }
    }
    ImGui::End();
}

}  // namespace engine::editor
