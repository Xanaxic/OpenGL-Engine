#include "engine/editor/panels/viewport_panel.h"

#include "engine/editor/commands/transform_command.h"
#include "engine/editor/editor_context.h"
#include "engine/renderer/render_context.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/scenario_registry.h"
#include "engine/scene/transform.h"

#include "camera.h"

#include <ImGui/imgui.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <array>
#include <cmath>
#include <algorithm>
#include <memory>
#include <string>

#if EDITOR_ENABLE_GIZMO
#include <vendor/ImGuizmo/ImGuizmo.h>
#endif

namespace engine::editor {

namespace {

#if EDITOR_ENABLE_GIZMO

ImGuizmo::OPERATION toImGuizmoOperation(const GizmoOperation operation) {
    switch (operation) {
        case GizmoOperation::Translate:
            return ImGuizmo::TRANSLATE;
        case GizmoOperation::Rotate:
            return ImGuizmo::ROTATE;
        case GizmoOperation::Scale:
            return ImGuizmo::SCALE;
    }

    return ImGuizmo::TRANSLATE;
}

ImGuizmo::MODE toImGuizmoMode(const GizmoMode mode) {
    switch (mode) {
        case GizmoMode::Local:
            return ImGuizmo::LOCAL;
        case GizmoMode::World:
            return ImGuizmo::WORLD;
    }

    return ImGuizmo::LOCAL;
}

std::string gizmoCommandLabel(const EditorContext& context) {
    const std::string selectedLabel = context.selectedEntityLabel();
    switch (context.gizmoOperation()) {
        case GizmoOperation::Translate:
            return "Move " + selectedLabel;
        case GizmoOperation::Rotate:
            return "Rotate " + selectedLabel;
        case GizmoOperation::Scale:
            return "Scale " + selectedLabel;
    }

    return "Edit " + selectedLabel;
}

#endif

bool tryGetEditableSelection(
    EditorContext& context,
    engine::runtime::IScenario*& scenario,
    engine::scene::Transform& transform) {
    scenario = nullptr;

    auto* registry = context.scenarioRegistry();
    if (registry == nullptr) {
        return false;
    }

    scenario = registry->activeScenario();
    if (scenario == nullptr) {
        return false;
    }

    const int selectedEntityId = context.selectedEntityId();
    if (selectedEntityId < 0 || !scenario->canEditTransform(selectedEntityId)) {
        return false;
    }

    return scenario->getNodeTransform(selectedEntityId, transform);
}

#if EDITOR_ENABLE_GIZMO

void applyGizmoShortcuts(EditorContext& context) {
    if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        return;
    }
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive()) {
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_T, false)) {
        context.setGizmoOperation(GizmoOperation::Translate);
    } else if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
        context.setGizmoOperation(GizmoOperation::Rotate);
    } else if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
        context.setGizmoOperation(GizmoOperation::Scale);
    }

    if (context.gizmoOperation() == GizmoOperation::Scale && context.gizmoMode() == GizmoMode::World) {
        context.setGizmoMode(GizmoMode::Local);
    }
}

void renderGizmo(EditorContext& context, const ImVec2& imageMin, const ImVec2& imageSize) {
    TransformEditSession& session = context.gizmoTransformSession();
    engine::runtime::IScenario* activeScenario = nullptr;
    engine::scene::Transform transform;
    if (!tryGetEditableSelection(context, activeScenario, transform)) {
        session = {};
        return;
    }

    auto* renderContext = context.renderContext();
    if (renderContext == nullptr || renderContext->camera() == nullptr || imageSize.x <= 0.0f || imageSize.y <= 0.0f) {
        session = {};
        return;
    }

    const engine::scene::Transform beforeManipulate = transform;
    Camera* camera = renderContext->camera();
    const glm::mat4 view = camera->GetViewMatrix();
    const glm::mat4 projection = glm::perspective(
        glm::radians(camera->Zoom),
        imageSize.x / imageSize.y,
        0.1f,
        500.0f);
    glm::mat4 model = transform.matrix();

    std::array<float, 3> rotationSnap = {
        context.gizmoSnap().rotationDegrees,
        0.0f,
        0.0f,
    };

    const float* snapValues = nullptr;
    if (context.gizmoSnap().enabled) {
        if (context.gizmoOperation() == GizmoOperation::Translate) {
            snapValues = context.gizmoSnap().translation.data();
        } else if (context.gizmoOperation() == GizmoOperation::Rotate) {
            snapValues = rotationSnap.data();
        } else {
            snapValues = context.gizmoSnap().scale.data();
        }
    }

    ImGuizmo::SetOrthographic(false);
    ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
    ImGuizmo::SetRect(imageMin.x, imageMin.y, imageSize.x, imageSize.y);
    ImGuizmo::Enable(context.viewportFocused() || context.viewportHovered());

    ImGuizmo::PushID(context.selectedEntityId());
    const bool changed = ImGuizmo::Manipulate(
        glm::value_ptr(view),
        glm::value_ptr(projection),
        toImGuizmoOperation(context.gizmoOperation()),
        toImGuizmoMode(context.gizmoMode()),
        glm::value_ptr(model),
        nullptr,
        snapValues);
    const bool isUsing = ImGuizmo::IsUsing();
    const bool isOver = ImGuizmo::IsOver();
    ImGuizmo::PopID();

    if (!session.active && !session.wasUsingLastFrame && isUsing) {
        session.active = true;
        session.scenario = activeScenario;
        session.nodeId = context.selectedEntityId();
        session.commandLabel = gizmoCommandLabel(context);
        session.before = beforeManipulate;
    }

    if (changed) {
        activeScenario->setNodeTransform(context.selectedEntityId(), engine::scene::Transform::fromMatrix(model));
    }

    if (session.active && session.wasUsingLastFrame && !isUsing) {
        engine::scene::Transform after;
        if (session.scenario != nullptr &&
            session.scenario->getNodeTransform(session.nodeId, after) &&
            TransformCommand::hasMeaningfulChange(session.before, after)) {
            context.commandStack().push(std::make_unique<TransformCommand>(
                session.scenario,
                session.nodeId,
                session.commandLabel,
                session.before,
                after));
        }
        session = {};
        return;
    }

    session.wasUsingLastFrame = isUsing;
    session.gizmoIsOver = isOver;
    session.gizmoIsUsing = isUsing;
}

#endif

void handleViewportSelection(
    EditorContext& context,
    const ImVec2& imageMin,
    const ImVec2& imageSize,
    const bool imageHovered) {
    auto* renderContext = context.renderContext();
    if (renderContext == nullptr || !imageHovered || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        return;
    }
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        return;
    }
#if EDITOR_ENABLE_GIZMO
    const auto& gizmoSession = context.gizmoTransformSession();
    if (gizmoSession.active || gizmoSession.wasUsingLastFrame ||
        gizmoSession.gizmoIsOver || gizmoSession.gizmoIsUsing) {
        return;
    }
#endif

    const ImVec2 mousePos = ImGui::GetMousePos();
    const float localX = mousePos.x - imageMin.x;
    const float localY = mousePos.y - imageMin.y;
    if (localX < 0.0f || localY < 0.0f || localX > imageSize.x || localY > imageSize.y) {
        return;
    }

    const int pixelX = std::clamp(
        static_cast<int>((localX / imageSize.x) * static_cast<float>(context.viewportWidth())),
        0,
        std::max(context.viewportWidth() - 1, 0));
    const int pixelY = std::clamp(
        static_cast<int>(((imageSize.y - localY) / imageSize.y) * static_cast<float>(context.viewportHeight())),
        0,
        std::max(context.viewportHeight() - 1, 0));
    const int objectId = renderContext->readSelectionObjectId(pixelX, pixelY);

    context.setSelectedAssetPath({});
    context.setSelectedEntityId(objectId > 0 ? objectId : -1);
}

}  // namespace

const char* ViewportPanel::name() const {
    return "Viewport";
}

PanelId ViewportPanel::panelId() const {
    return PanelId::Viewport;
}

void ViewportPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        context.setViewportHovered(false);
        context.setViewportFocused(false);
        context.setViewportPlatformHandle(nullptr);
        ImGui::End();
        return;
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const int viewportWidth = static_cast<int>(available.x > 1.0f ? available.x : 1.0f);
    const int viewportHeight = static_cast<int>(available.y > 1.0f ? available.y : 1.0f);
    const bool resized =
        viewportWidth != context.viewportWidth() ||
        viewportHeight != context.viewportHeight();

    context.markViewportResized(resized);
    if (resized) {
        context.setViewportSize(viewportWidth, viewportHeight);
    }

    // Use AllowWhenBlockedByActiveItem so the viewport stays "hovered" while
    // a mouse button is held down (e.g. right-drag for camera look). Without
    // it, IsWindowHovered() returns false during drags, which disables scene
    // input the moment you press the button.
    context.setViewportHovered(
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem));
    context.setViewportFocused(
        ImGui::IsWindowFocused() || ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem));
    if (ImGuiViewport* viewport = ImGui::GetWindowViewport(); viewport != nullptr) {
        context.setViewportPlatformHandle(viewport->PlatformHandle);
    } else {
        context.setViewportPlatformHandle(nullptr);
    }

#if EDITOR_ENABLE_GIZMO
    applyGizmoShortcuts(context);
#endif

    if (context.viewportTexture() != 0) {
        ImGui::Image(
            reinterpret_cast<ImTextureID>(static_cast<intptr_t>(context.viewportTexture())),
            available,
            ImVec2(0.0f, 1.0f),
            ImVec2(1.0f, 0.0f));

        const ImVec2 imageMin = ImGui::GetItemRectMin();
        const ImVec2 imageSize = ImGui::GetItemRectSize();
        const bool imageHovered = ImGui::IsItemHovered();

        handleViewportSelection(context, imageMin, imageSize, imageHovered);

#if EDITOR_ENABLE_GIZMO
        renderGizmo(context, imageMin, imageSize);
#endif
    } else {
        ImGui::TextUnformatted("No viewport output yet.");
    }

    ImGui::End();
}

}  // namespace engine::editor
