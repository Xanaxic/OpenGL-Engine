#include "engine/core/application.h"

#include "engine/core/logger.h"
#include "engine/editor/editor_theme.h"
#include "engine/editor/panels/asset_browser_panel.h"
#include "engine/editor/panels/console_panel.h"
#include "engine/editor/panels/inspector_panel.h"
#include "engine/editor/panels/profiler_panel.h"
#include "engine/editor/panels/render_debug_panel.h"
#include "engine/editor/panels/renderer_settings_panel.h"
#include "engine/editor/panels/scenario_panel.h"
#include "engine/editor/panels/scene_hierarchy_panel.h"
#include "engine/editor/panels/viewport_panel.h"
#include "engine/renderer/primitives.h"
#include "engine/runtime/composite_outdoor_scenario.h"
#include "engine/runtime/material_lab_scenario.h"
#include "engine/runtime/post_process_scenario.h"
#include "engine/runtime/scenario.h"
#include "engine/runtime/shadow_scenario.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <ImGui/imgui.h>
#include <ImGui/imgui_internal.h>

#include <memory>

namespace engine::core {

namespace {

float renderMainMenuBar(
    engine::editor::EditorContext& editorContext,
    engine::editor::PanelRegistry& panelRegistry,
    engine::runtime::ScenarioRegistry& scenarioRegistry,
    Window& window,
    bool& shouldClose) {
    float height = 0.0f;
    if (!ImGui::BeginMainMenuBar()) {
        return height;
    }

    height = ImGui::GetWindowSize().y;

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Exit")) {
            shouldClose = true;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View")) {
        for (const auto& panel : panelRegistry.panels()) {
            const bool visible = editorContext.isPanelVisible(panel->panelId());
            if (ImGui::MenuItem(panel->name(), nullptr, visible)) {
                if (bool* panelVisibility = editorContext.panelVisibility(panel->panelId()); panelVisibility != nullptr) {
                    *panelVisibility = !visible;
                }
            }
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Scenario")) {
        for (int index = 0; index < static_cast<int>(scenarioRegistry.scenarios().size()); ++index) {
            const bool active = index == scenarioRegistry.activeIndex();
            if (ImGui::MenuItem(scenarioRegistry.scenarios()[index]->getName(), nullptr, active)) {
                scenarioRegistry.setActiveIndex(index);
            }
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Renderer")) {
        const bool vsyncEnabled = window.isVSyncEnabled();
        if (ImGui::MenuItem("VSync", nullptr, vsyncEnabled)) {
            window.setVSync(!vsyncEnabled);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Layout")) {
        if (ImGui::MenuItem("Reset Layout")) {
            editorContext.requestLayoutReset();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Tools")) {
        if (ImGui::MenuItem("Reload Shaders")) {
            Logger::info("Shader reload is not implemented yet.");
        }
        if (ImGui::MenuItem("Reset Render Targets")) {
            Logger::info("Render target reset will be wired through the render pass system.");
        }
        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();
    return height;
}

constexpr float kToolbarHeight = 34.0f;

void renderToolbarContents(
    engine::editor::EditorContext& editorContext,
    engine::runtime::ScenarioRegistry& scenarioRegistry,
    Window& window) {
    const bool usingSmallFont = engine::editor::theme::pushSmallFont();

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Scenario");
    ImGui::SameLine(0.0f, 8.0f);
    const char* activeScenarioName = "None";
    if (const auto* activeScenario = scenarioRegistry.activeScenario(); activeScenario != nullptr) {
        activeScenarioName = activeScenario->getName();
    }

    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("##ScenarioSelector", activeScenarioName)) {
        for (int index = 0; index < static_cast<int>(scenarioRegistry.scenarios().size()); ++index) {
            const bool selected = index == scenarioRegistry.activeIndex();
            if (ImGui::Selectable(scenarioRegistry.scenarios()[index]->getName(), selected)) {
                scenarioRegistry.setActiveIndex(index);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginDisabled();
    ImGui::Button("Play");
    ImGui::SameLine();
    ImGui::Button("Pause");
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 16.0f);
    ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::TextDisabled("Stats");
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::Text("FPS %.1f", editorContext.framesPerSecond());
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::Text("Frame %.2f ms", editorContext.deltaTime() * 1000.0f);
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::Text("Viewport %d x %d", editorContext.viewportWidth(), editorContext.viewportHeight());
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::Text("VSync %s", window.isVSyncEnabled() ? "On" : "Off");

    if (usingSmallFont) {
        engine::editor::theme::popFont();
    }
}

}  // namespace

void Application::initialize() {
    window_.initialize({});
    input_.attach(window_);
    time_.reset();
    imguiLayer_.initialize(window_.nativeHandle());

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    editorContext_.setScenarioRegistry(&scenarioRegistry_);
    editorContext_.setRenderContext(&renderContext_);

    panelRegistry_.add(std::make_unique<engine::editor::ViewportPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::SceneHierarchyPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::AssetBrowserPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::InspectorPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::RendererSettingsPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::ScenarioPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::ConsolePanel>());
    panelRegistry_.add(std::make_unique<engine::editor::ProfilerPanel>());
    panelRegistry_.add(std::make_unique<engine::editor::RenderDebugPanel>());

    scenarioRegistry_.add(std::make_unique<engine::runtime::CompositeOutdoorScenario>(assetManager_));
    scenarioRegistry_.add(std::make_unique<engine::runtime::MaterialLabScenario>(assetManager_));
    scenarioRegistry_.add(std::make_unique<engine::runtime::ShadowScenario>(assetManager_));
    scenarioRegistry_.add(std::make_unique<engine::runtime::PostProcessScenario>(assetManager_));
    scenarioRegistry_.initialize();

    window_.setResizeCallback([this](const int width, const int height) { handleResize(width, height); });
    running_ = true;

    Logger::info("Application initialized.");
}

void Application::run() {
    while (running_ && !window_.shouldClose()) {
        beginFrame();
        update();
        render();
        endFrame();
    }
}

void Application::shutdown() {
    if (!running_) {
        return;
    }

    running_ = false;
    engine::renderer::Primitives::shutdown();
    imguiLayer_.shutdown();
    window_.shutdown();
}

Window& Application::getWindow() {
    return window_;
}

Input& Application::getInput() {
    return input_;
}

Time& Application::getTime() {
    return time_;
}

engine::editor::EditorContext& Application::getEditor() {
    return editorContext_;
}

engine::runtime::ScenarioRegistry& Application::getScenarioRegistry() {
    return scenarioRegistry_;
}

void Application::beginFrame() {
    input_.beginFrame();
    window_.pollEvents();
    time_.update(glfwGetTime());
    editorContext_.setFrameStats(time_.deltaTime(), time_.totalTime());
    imguiLayer_.beginFrame();
    renderEditorChrome();
    routeSceneInput();
    cameraController_.update(input_, time_.deltaTime());
}

void Application::update() {
    if (input_.isKeyDown(GLFW_KEY_ESCAPE)) {
        window_.close();
        return;
    }

    if (auto* scenario = scenarioRegistry_.activeScenario(); scenario != nullptr) {
        scenario->onUpdate(time_.deltaTime());
    }
}

void Application::render() {
    const int viewportWidth = editorContext_.viewportWidth() > 0 ? editorContext_.viewportWidth() : 1280;
    const int viewportHeight = editorContext_.viewportHeight() > 0 ? editorContext_.viewportHeight() : 720;

    renderContext_.beginFrame(viewportWidth, viewportHeight, &cameraController_.camera(), &assetManager_);

    if (auto* scenario = scenarioRegistry_.activeScenario(); scenario != nullptr) {
        scenario->onRender(renderContext_);
    }

    editorContext_.setViewportTexture(renderContext_.finalOutputTexture());

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, window_.width(), window_.height());
    glClearColor(0.05f, 0.05f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    renderDockSpaceRoot();
    panelRegistry_.renderAll(editorContext_);
    editorContext_.clearLayoutResetRequest();

    if (editorContext_.viewportResized()) {
        if (auto* scenario = scenarioRegistry_.activeScenario(); scenario != nullptr) {
            scenario->onResize(editorContext_.viewportWidth(), editorContext_.viewportHeight());
        }
        editorContext_.markViewportResized(false);
    }

    renderContext_.endFrame();
}

void Application::endFrame() {
    imguiLayer_.endFrame();
    window_.swapBuffers();
}

void Application::handleResize(const int width, const int height) {
    glViewport(0, 0, width, height);
}

void Application::routeSceneInput() {
    auto setCursorModeForWindow = [](GLFWwindow* targetWindow, const int cursorMode) {
        if (targetWindow == nullptr) {
            return;
        }

        glfwSetInputMode(targetWindow, GLFW_CURSOR, cursorMode);
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(
                targetWindow,
                GLFW_RAW_MOUSE_MOTION,
                cursorMode == GLFW_CURSOR_DISABLED ? GLFW_TRUE : GLFW_FALSE);
        }
    };

    const bool viewportActive =
        editorContext_.isPanelVisible(engine::editor::PanelId::Viewport) &&
        (editorContext_.viewportHovered() || editorContext_.viewportFocused());
    const bool rightMouseDown = input_.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT);
    const bool continueSceneInput =
        input_.isSceneInputEnabled() &&
        rightMouseDown &&
        activeSceneInputWindow_ != nullptr;
    const bool enableSceneInput = continueSceneInput || (viewportActive && rightMouseDown);

    auto restoreCursor = [this, &setCursorModeForWindow](GLFWwindow* targetWindow) {
        if (targetWindow == nullptr) {
            return;
        }

        if (targetWindow == window_.nativeHandle()) {
            window_.setCursorMode(CursorMode::Normal);
            return;
        }

        if (ImGui::FindViewportByPlatformHandle(targetWindow) != nullptr) {
            setCursorModeForWindow(targetWindow, GLFW_CURSOR_NORMAL);
        }
    };

    GLFWwindow* targetWindow = nullptr;
    if (enableSceneInput) {
        if (continueSceneInput) {
            targetWindow = activeSceneInputWindow_;
        } else {
            targetWindow = static_cast<GLFWwindow*>(editorContext_.viewportPlatformHandle());
            if (targetWindow == nullptr || ImGui::FindViewportByPlatformHandle(targetWindow) == nullptr) {
                targetWindow = window_.nativeHandle();
            }
        }
    }

    if (activeSceneInputWindow_ != nullptr && activeSceneInputWindow_ != targetWindow) {
        restoreCursor(activeSceneInputWindow_);
    }

    const bool sceneInputChanged = input_.isSceneInputEnabled() != enableSceneInput;
    input_.setSceneInputEnabled(enableSceneInput);
    cameraController_.setEnabled(enableSceneInput);

    if (!enableSceneInput) {
        window_.setCursorMode(CursorMode::Normal);
        if (activeSceneInputWindow_ != nullptr) {
            restoreCursor(activeSceneInputWindow_);
        }
        if (sceneInputChanged) {
            input_.resetPointerState();
        }
        activeSceneInputWindow_ = nullptr;
        return;
    }

    if (sceneInputChanged) {
        input_.resetPointerState();
    }

    if (targetWindow == window_.nativeHandle()) {
        window_.setCursorMode(CursorMode::Disabled);
    } else {
        window_.setCursorMode(CursorMode::Normal);
        setCursorModeForWindow(targetWindow, GLFW_CURSOR_DISABLED);
    }

    activeSceneInputWindow_ = targetWindow;
}

void Application::renderEditorChrome() {
    bool shouldClose = false;
    const float menuBarHeight =
        renderMainMenuBar(editorContext_, panelRegistry_, scenarioRegistry_, window_, shouldClose);
    editorContext_.setTopChromeHeight(menuBarHeight);

    if (shouldClose) {
        window_.close();
    }
}

void Application::renderDockSpaceRoot() {
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 dockspacePosition = ImVec2(viewport->Pos.x, viewport->Pos.y + editorContext_.topChromeHeight());
    const ImVec2 dockspaceSize = ImVec2(viewport->Size.x, viewport->Size.y - editorContext_.topChromeHeight());

    ImGui::SetNextWindowPos(dockspacePosition);
    ImGui::SetNextWindowSize(dockspaceSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    constexpr ImGuiWindowFlags dockspaceWindowFlags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_NoDocking;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("DockSpaceRoot", nullptr, dockspaceWindowFlags);
    ImGui::PopStyleVar(3);

    engine::editor::theme::pushHostToolbarStyle();
    ImGui::BeginChild(
        "HostToolbar",
        ImVec2(0.0f, kToolbarHeight),
        ImGuiChildFlags_Border,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    renderToolbarContents(editorContext_, scenarioRegistry_, window_);
    ImGui::EndChild();
    engine::editor::theme::popHostToolbarStyle();

    const ImGuiID dockspaceId = ImGui::GetID("EditorDockSpace");
    const ImVec2 availableDockspace = ImGui::GetContentRegionAvail();
    ImGui::DockSpace(dockspaceId, availableDockspace, ImGuiDockNodeFlags_None);

    if (editorContext_.layoutResetRequested() || ImGui::DockBuilderGetNode(dockspaceId) == nullptr) {
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodePos(dockspaceId, ImVec2(dockspacePosition.x, dockspacePosition.y + kToolbarHeight));
        ImGui::DockBuilderSetNodeSize(dockspaceId, availableDockspace);

        ImGuiID leftNode = 0;
        ImGuiID rightNode = 0;
        ImGuiID bottomNode = 0;
        ImGuiID centerNode = dockspaceId;

        ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Left, 0.18f, &leftNode, &centerNode);
        ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Right, 0.23f, &rightNode, &centerNode);
        ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Down, 0.27f, &bottomNode, &centerNode);

        ImGuiID leftBottomNode = 0;
        ImGui::DockBuilderSplitNode(leftNode, ImGuiDir_Down, 0.38f, &leftBottomNode, &leftNode);

        ImGuiID rightBottomTabsNode = 0;
        ImGui::DockBuilderSplitNode(rightNode, ImGuiDir_Down, 0.34f, &rightBottomTabsNode, &rightNode);

        ImGuiID bottomRightNode = 0;
        ImGuiID bottomLeftNode = 0;
        ImGui::DockBuilderSplitNode(bottomNode, ImGuiDir_Right, 0.46f, &bottomRightNode, &bottomLeftNode);

        ImGui::DockBuilderDockWindow("Viewport", centerNode);
        ImGui::DockBuilderDockWindow("Scene Hierarchy", leftNode);
        ImGui::DockBuilderDockWindow("Asset Browser", leftBottomNode);
        ImGui::DockBuilderDockWindow("Inspector", rightNode);
        ImGui::DockBuilderDockWindow("Scenario", rightBottomTabsNode);
        ImGui::DockBuilderDockWindow("Renderer Settings", rightBottomTabsNode);
        ImGui::DockBuilderDockWindow("Console", bottomLeftNode);
        ImGui::DockBuilderDockWindow("Profiler", bottomLeftNode);
        ImGui::DockBuilderDockWindow("Render Debug", bottomRightNode);
        ImGui::DockBuilderDockWindow("Node Graph", bottomRightNode);
        ImGui::DockBuilderDockWindow("Sequencer", bottomRightNode);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::End();
}

}  // namespace engine::core
