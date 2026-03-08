#include "engine/editor/editor_context.h"

#include <utility>

namespace engine::editor {

void EditorContext::setScenarioRegistry(engine::runtime::ScenarioRegistry* registry) {
    scenarioRegistry_ = registry;
}

engine::runtime::ScenarioRegistry* EditorContext::scenarioRegistry() const {
    return scenarioRegistry_;
}

void EditorContext::setRenderContext(engine::renderer::RenderContext* context) {
    renderContext_ = context;
}

engine::renderer::RenderContext* EditorContext::renderContext() const {
    return renderContext_;
}

void EditorContext::setViewportTexture(const unsigned int textureId) {
    viewportTexture_ = textureId;
}

unsigned int EditorContext::viewportTexture() const {
    return viewportTexture_;
}

void EditorContext::setViewportSize(const int width, const int height) {
    viewportWidth_ = width;
    viewportHeight_ = height;
}

int EditorContext::viewportWidth() const {
    return viewportWidth_;
}

int EditorContext::viewportHeight() const {
    return viewportHeight_;
}

void EditorContext::setViewportHovered(const bool hovered) {
    viewportHovered_ = hovered;
}

bool EditorContext::viewportHovered() const {
    return viewportHovered_;
}

void EditorContext::setViewportFocused(const bool focused) {
    viewportFocused_ = focused;
}

bool EditorContext::viewportFocused() const {
    return viewportFocused_;
}

void EditorContext::setViewportPlatformHandle(void* handle) {
    viewportPlatformHandle_ = handle;
}

void* EditorContext::viewportPlatformHandle() const {
    return viewportPlatformHandle_;
}

void EditorContext::markViewportResized(const bool resized) {
    viewportResized_ = resized;
}

bool EditorContext::viewportResized() const {
    return viewportResized_;
}

bool* EditorContext::panelVisibility(const PanelId panelId) {
    switch (panelId) {
        case PanelId::Viewport:
            return &showViewport_;
        case PanelId::SceneHierarchy:
            return &showSceneHierarchy_;
        case PanelId::AssetBrowser:
            return &showAssetBrowser_;
        case PanelId::Inspector:
            return &showInspector_;
        case PanelId::RendererSettings:
            return &showRendererSettings_;
        case PanelId::Scenario:
            return &showScenario_;
        case PanelId::Console:
            return &showConsole_;
        case PanelId::Profiler:
            return &showProfiler_;
        case PanelId::RenderDebug:
            return &showRenderDebug_;
    }

    return nullptr;
}

bool EditorContext::isPanelVisible(const PanelId panelId) const {
    switch (panelId) {
        case PanelId::Viewport:
            return showViewport_;
        case PanelId::SceneHierarchy:
            return showSceneHierarchy_;
        case PanelId::AssetBrowser:
            return showAssetBrowser_;
        case PanelId::Inspector:
            return showInspector_;
        case PanelId::RendererSettings:
            return showRendererSettings_;
        case PanelId::Scenario:
            return showScenario_;
        case PanelId::Console:
            return showConsole_;
        case PanelId::Profiler:
            return showProfiler_;
        case PanelId::RenderDebug:
            return showRenderDebug_;
    }

    return false;
}

void EditorContext::requestLayoutReset() {
    layoutResetRequested_ = true;
}

void EditorContext::clearLayoutResetRequest() {
    layoutResetRequested_ = false;
}

bool EditorContext::layoutResetRequested() const {
    return layoutResetRequested_;
}

void EditorContext::setTopChromeHeight(const float height) {
    topChromeHeight_ = height;
}

float EditorContext::topChromeHeight() const {
    return topChromeHeight_;
}

void EditorContext::setSelectedEntityId(const int entityId) {
    selectedEntityId_ = entityId;
}

int EditorContext::selectedEntityId() const {
    return selectedEntityId_;
}

void EditorContext::setSelectedAssetPath(std::string path) {
    selectedAssetPath_ = std::move(path);
}

const std::string& EditorContext::selectedAssetPath() const {
    return selectedAssetPath_;
}

void EditorContext::setFrameStats(const float deltaTime, const double totalTime) {
    deltaTime_ = deltaTime;
    totalTime_ = totalTime;
    framesPerSecond_ = deltaTime > 0.0f ? 1.0f / deltaTime : 0.0f;

    frameTimeHistory_[frameTimeHistoryWriteIndex_] = deltaTime * 1000.0f;
    frameTimeHistoryWriteIndex_ = (frameTimeHistoryWriteIndex_ + 1) % static_cast<int>(frameTimeHistory_.size());
    if (frameTimeHistoryCount_ < static_cast<int>(frameTimeHistory_.size())) {
        ++frameTimeHistoryCount_;
    }
}

float EditorContext::deltaTime() const {
    return deltaTime_;
}

double EditorContext::totalTime() const {
    return totalTime_;
}

float EditorContext::framesPerSecond() const {
    return framesPerSecond_;
}

const std::array<float, 120>& EditorContext::frameTimeHistory() const {
    return frameTimeHistory_;
}

int EditorContext::frameTimeHistoryCount() const {
    return frameTimeHistoryCount_;
}

}  // namespace engine::editor
