#include "engine/editor/panels/scenario_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/runtime/scenario_registry.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* ScenarioPanel::name() const {
    return "Scenario";
}

PanelId ScenarioPanel::panelId() const {
    return PanelId::Scenario;
}

void ScenarioPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    if (auto* registry = context.scenarioRegistry(); registry != nullptr) {
        if (const auto* activeScenario = registry->activeScenario(); activeScenario != nullptr) {
            ImGui::Text("Active: %s", activeScenario->getName());
        }
        ImGui::Text("Scenario Count: %d", static_cast<int>(registry->scenarios().size()));
        ImGui::Separator();

        for (int index = 0; index < static_cast<int>(registry->scenarios().size()); ++index) {
            const bool selected = index == registry->activeIndex();
            if (ImGui::Selectable(registry->scenarios()[index]->getName(), selected)) {
                registry->setActiveIndex(index);
            }
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Scenario-specific structured controls will be added here.");

    ImGui::End();
}

}  // namespace engine::editor
