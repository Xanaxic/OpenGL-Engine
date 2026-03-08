#pragma once

#include "engine/editor/editor_command_stack.h"
#include "engine/editor/editor_types.h"
#include "engine/scene/transform.h"

#include <array>
#include <string>

namespace engine::renderer {
class RenderContext;
}

namespace engine::runtime {
class IScenario;
class ScenarioRegistry;
}

namespace engine::editor {

class NodeGraphDocument;
class SequencerModel;

struct TransformEditSession {
    bool active = false;
    bool wasUsingLastFrame = false;
    bool gizmoIsOver = false;
    bool gizmoIsUsing = false;
    engine::runtime::IScenario* scenario = nullptr;
    int nodeId = -1;
    std::string commandLabel;
    engine::scene::Transform before{};
};

enum class PanelId {
    Viewport,
    SceneHierarchy,
    AssetBrowser,
    Inspector,
    RendererSettings,
    Scenario,
    Console,
    Profiler,
    RenderDebug,
    NodeGraph,
    Sequencer,
};

class EditorContext {
public:
    void setScenarioRegistry(engine::runtime::ScenarioRegistry* registry);
    engine::runtime::ScenarioRegistry* scenarioRegistry() const;

    void setRenderContext(engine::renderer::RenderContext* context);
    engine::renderer::RenderContext* renderContext() const;

    void setViewportTexture(unsigned int textureId);
    unsigned int viewportTexture() const;

    void setViewportSize(int width, int height);
    int viewportWidth() const;
    int viewportHeight() const;

    void setViewportHovered(bool hovered);
    bool viewportHovered() const;

    void setViewportFocused(bool focused);
    bool viewportFocused() const;

    void setViewportPlatformHandle(void* handle);
    void* viewportPlatformHandle() const;

    void markViewportResized(bool resized);
    bool viewportResized() const;

    bool* panelVisibility(PanelId panelId);
    bool isPanelVisible(PanelId panelId) const;

    void requestLayoutReset();
    void clearLayoutResetRequest();
    bool layoutResetRequested() const;

    void setTopChromeHeight(float height);
    float topChromeHeight() const;

    void setSelectedEntityId(int entityId);
    int selectedEntityId() const;
    std::string selectedEntityLabel() const;

    void setSelectedAssetPath(std::string path);
    const std::string& selectedAssetPath() const;

    void setGizmoOperation(GizmoOperation operation);
    GizmoOperation gizmoOperation() const;

    void setGizmoMode(GizmoMode mode);
    GizmoMode gizmoMode() const;

    GizmoSnapSettings& gizmoSnap();
    const GizmoSnapSettings& gizmoSnap() const;

    GridSettings& gridSettings();
    const GridSettings& gridSettings() const;

    void setNodeGraph(NodeGraphDocument* nodeGraph);
    NodeGraphDocument* nodeGraph() const;

    void setSequencer(SequencerModel* sequencer);
    SequencerModel* sequencer() const;

    EditorCommandStack& commandStack();
    const EditorCommandStack& commandStack() const;

    TransformEditSession& gizmoTransformSession();
    const TransformEditSession& gizmoTransformSession() const;
    TransformEditSession& inspectorTransformSession();
    const TransformEditSession& inspectorTransformSession() const;
    void clearTransformEditSessions();

    void setFrameStats(float deltaTime, double totalTime);
    float deltaTime() const;
    double totalTime() const;
    float framesPerSecond() const;
    const std::array<float, 120>& frameTimeHistory() const;
    int frameTimeHistoryCount() const;

private:
    engine::runtime::ScenarioRegistry* scenarioRegistry_ = nullptr;
    engine::renderer::RenderContext* renderContext_ = nullptr;
    unsigned int viewportTexture_ = 0;
    int viewportWidth_ = 1280;
    int viewportHeight_ = 720;
    bool viewportHovered_ = false;
    bool viewportFocused_ = false;
    bool viewportResized_ = false;
    void* viewportPlatformHandle_ = nullptr;

    bool showViewport_ = true;
    bool showSceneHierarchy_ = true;
    bool showAssetBrowser_ = true;
    bool showInspector_ = true;
    bool showRendererSettings_ = true;
    bool showScenario_ = true;
    bool showConsole_ = true;
    bool showProfiler_ = true;
    bool showRenderDebug_ = true;
    bool showNodeGraph_ = true;
    bool showSequencer_ = true;

    bool layoutResetRequested_ = true;
    float topChromeHeight_ = 0.0f;
    int selectedEntityId_ = -1;
    std::string selectedAssetPath_;
    GizmoOperation gizmoOperation_ = GizmoOperation::Translate;
    GizmoMode gizmoMode_ = GizmoMode::Local;
    GizmoSnapSettings gizmoSnap_{};
    GridSettings gridSettings_{};
    NodeGraphDocument* nodeGraph_ = nullptr;
    SequencerModel* sequencer_ = nullptr;
    EditorCommandStack commandStack_{};
    TransformEditSession gizmoTransformSession_{};
    TransformEditSession inspectorTransformSession_{};

    float deltaTime_ = 0.0f;
    double totalTime_ = 0.0;
    float framesPerSecond_ = 0.0f;
    std::array<float, 120> frameTimeHistory_{};
    int frameTimeHistoryCount_ = 0;
    int frameTimeHistoryWriteIndex_ = 0;
};

}  // namespace engine::editor
