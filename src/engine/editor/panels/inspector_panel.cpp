#include "engine/editor/panels/inspector_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/scenario_registry.h"

#include <ImGui/imgui.h>

namespace engine::editor {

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

    engine::runtime::IScenario* activeScenario = nullptr;
    if (auto* registry = context.scenarioRegistry(); registry != nullptr) {
        activeScenario = registry->activeScenario();
    }

    if (activeScenario != nullptr && context.selectedEntityId() >= 0) {
        const auto inspectorEntries = activeScenario->inspectorData(context.selectedEntityId());
        ImGui::Text("Selection: %d", context.selectedEntityId());
        ImGui::Separator();
        if (inspectorEntries.empty()) {
            ImGui::TextUnformatted("No inspector data for this node.");
        } else {
            for (const auto& entry : inspectorEntries) {
                ImGui::Text("%s", entry.label.c_str());
                ImGui::SameLine(140.0f);
                ImGui::TextWrapped("%s", entry.value.c_str());
            }
        }

        engine::scene::Transform transform;
        if (activeScenario->getNodeTransform(context.selectedEntityId(), transform)) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Transform");

            bool changed = false;
            changed |= ImGui::DragFloat3("Position", &transform.translation.x, 0.05f);
            changed |= ImGui::DragFloat3("Rotation", &transform.rotationDegrees.x, 0.25f);
            changed |= ImGui::DragFloat3("Scale", &transform.scale.x, 0.01f, 0.01f, 100.0f);

            if (changed) {
                activeScenario->setNodeTransform(context.selectedEntityId(), transform);
            }
        }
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
