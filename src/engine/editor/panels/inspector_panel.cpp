#include "engine/editor/panels/inspector_panel.h"

#include "engine/editor/commands/transform_command.h"
#include "engine/editor/editor_context.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/scenario_registry.h"

#include <ImGui/imgui.h>

#include <memory>

namespace engine::editor {

namespace {

void maybeBeginTransformEditSession(
    EditorContext& context,
    engine::runtime::IScenario* scenario,
    const std::string& commandLabel,
    const engine::scene::Transform& before) {
    if (!ImGui::IsItemActivated()) {
        return;
    }

    TransformEditSession& session = context.inspectorTransformSession();
    session.active = true;
    session.scenario = scenario;
    session.nodeId = context.selectedEntityId();
    session.commandLabel = commandLabel;
    session.before = before;
}

void maybeCommitTransformEditSession(
    EditorContext& context,
    const engine::scene::Transform& after) {
    if (!ImGui::IsItemDeactivatedAfterEdit()) {
        return;
    }

    TransformEditSession& session = context.inspectorTransformSession();
    if (!session.active || session.scenario == nullptr || session.nodeId < 0) {
        session = {};
        return;
    }

    if (TransformCommand::hasMeaningfulChange(session.before, after)) {
        context.commandStack().push(std::make_unique<TransformCommand>(
            session.scenario,
            session.nodeId,
            session.commandLabel,
            session.before,
            after));
    }

    session = {};
}

void renderTransformEditor(
    EditorContext& context,
    engine::runtime::IScenario* scenario,
    engine::scene::Transform& transform) {
    const std::string selectedLabel = context.selectedEntityLabel();

    {
        const engine::scene::Transform before = transform;
        const bool changed = ImGui::DragFloat3("Position", &transform.translation.x, 0.05f);
        maybeBeginTransformEditSession(context, scenario, "Move " + selectedLabel, before);
        if (changed) {
            scenario->setNodeTransform(context.selectedEntityId(), transform);
        }
        maybeCommitTransformEditSession(context, transform);
    }

    {
        const engine::scene::Transform before = transform;
        glm::vec3 rotationEulerDegrees = transform.rotationEulerDegrees();
        const bool changed = ImGui::DragFloat3("Rotation", &rotationEulerDegrees.x, 0.25f);
        maybeBeginTransformEditSession(context, scenario, "Rotate " + selectedLabel, before);
        if (changed) {
            transform.setRotationEulerDegrees(rotationEulerDegrees);
            scenario->setNodeTransform(context.selectedEntityId(), transform);
        }
        maybeCommitTransformEditSession(context, transform);
    }

    {
        const engine::scene::Transform before = transform;
        const bool changed = ImGui::DragFloat3("Scale", &transform.scale.x, 0.01f, 0.01f, 100.0f);
        maybeBeginTransformEditSession(context, scenario, "Scale " + selectedLabel, before);
        if (changed) {
            scenario->setNodeTransform(context.selectedEntityId(), transform);
        }
        maybeCommitTransformEditSession(context, transform);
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
        if (activeScenario->canEditTransform(context.selectedEntityId()) &&
            activeScenario->getNodeTransform(context.selectedEntityId(), transform)) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextUnformatted("Transform");
            renderTransformEditor(context, activeScenario, transform);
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
