#include "engine/editor/panels/scenario_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/scenario_registry.h"

#include <algorithm>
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
                if (registry->setActiveIndex(index)) {
                    context.setSelectedEntityId(-1);
                    context.setSelectedAssetPath({});
                    context.commandStack().clear();
                    context.clearTransformEditSessions();
                }
            }
        }

        if (auto* activeScenario = registry->activeScenario(); activeScenario != nullptr) {
            engine::runtime::ScenarioControlsBuilder builder;
            activeScenario->buildControls(builder);
            const auto& controls = builder.controls();

            if (!controls.empty()) {
                ImGui::Separator();
            }

            for (const auto& control : controls) {
                using engine::runtime::ScenarioControlType;
                if (control.type == ScenarioControlType::Toggle) {
                    bool value = control.boolValue;
                    if (ImGui::Checkbox(control.label.c_str(), &value)) {
                        activeScenario->applyControlChange({control.id, control.type, value, 0.0f, 0});
                    }
                } else if (control.type == ScenarioControlType::SliderFloat) {
                    float value = control.floatValue;
                    if (ImGui::SliderFloat(
                            control.label.c_str(),
                            &value,
                            control.minValue,
                            control.maxValue)) {
                        activeScenario->applyControlChange({control.id, control.type, false, value, 0});
                    }
                } else if (control.type == ScenarioControlType::Choice) {
                    const int clampedIndex = control.options.empty()
                        ? 0
                        : std::clamp(control.intValue, 0, static_cast<int>(control.options.size()) - 1);
                    const char* preview = control.options.empty() ? "None" : control.options[clampedIndex].c_str();
                    if (ImGui::BeginCombo(control.label.c_str(), preview)) {
                        for (int index = 0; index < static_cast<int>(control.options.size()); ++index) {
                            const bool selected = index == clampedIndex;
                            if (ImGui::Selectable(control.options[index].c_str(), selected)) {
                                activeScenario->applyControlChange({control.id, control.type, false, 0.0f, index});
                            }
                            if (selected) {
                                ImGui::SetItemDefaultFocus();
                            }
                        }
                        ImGui::EndCombo();
                    }
                }
            }
        }
    }

    ImGui::End();
}

}  // namespace engine::editor
