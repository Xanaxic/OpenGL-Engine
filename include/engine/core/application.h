#pragma once

#include "engine/asset/asset_manager.h"
#include "engine/core/input.h"
#include "engine/core/time.h"
#include "engine/core/window.h"
#include "engine/editor/editor_context.h"
#include "engine/editor/imgui_layer.h"
#include "engine/editor/panel_registry.h"
#include "engine/renderer/render_context.h"
#include "engine/runtime/camera_controller.h"
#include "engine/runtime/scenario_registry.h"

namespace engine::core {

class Application {
public:
    void initialize();
    void run();
    void shutdown();

    Window& getWindow();
    Input& getInput();
    Time& getTime();
    engine::editor::EditorContext& getEditor();
    engine::runtime::ScenarioRegistry& getScenarioRegistry();

private:
    void beginFrame();
    void update();
    void render();
    void endFrame();
    void handleResize(int width, int height);
    void handleEditorShortcuts();
    void routeSceneInput();
    void renderEditorChrome();
    void renderDockSpaceRoot();

    Window window_;
    Input input_;
    Time time_;
    engine::editor::ImGuiLayer imguiLayer_;
    engine::editor::EditorContext editorContext_;
    engine::editor::PanelRegistry panelRegistry_;
    engine::renderer::RenderContext renderContext_;
    engine::asset::AssetManager assetManager_;
    engine::runtime::ScenarioRegistry scenarioRegistry_;
    engine::runtime::CameraController cameraController_;
    GLFWwindow* activeSceneInputWindow_ = nullptr;
    bool running_ = false;
};

}  // namespace engine::core
