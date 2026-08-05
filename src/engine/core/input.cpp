#include "engine/core/input.h"

#include "engine/core/logger.h"
#include "engine/core/window.h"

#include <GLFW/glfw3.h>
#include <ImGui/imgui.h>
#include <ImGui/imgui_impl_glfw.h>

namespace engine::core {

namespace {

ImGuiKey toImGuiKey(const int glfwKey) {
    switch (glfwKey) {
        case GLFW_KEY_ESCAPE:
            return ImGuiKey_Escape;
        case GLFW_KEY_W:
            return ImGuiKey_W;
        case GLFW_KEY_A:
            return ImGuiKey_A;
        case GLFW_KEY_S:
            return ImGuiKey_S;
        case GLFW_KEY_D:
            return ImGuiKey_D;
        case GLFW_KEY_C:
            return ImGuiKey_C;
        case GLFW_KEY_R:
            return ImGuiKey_R;
        case GLFW_KEY_SPACE:
            return ImGuiKey_Space;
        case GLFW_KEY_LEFT_CONTROL:
            return ImGuiKey_LeftCtrl;
        case GLFW_KEY_LEFT_SHIFT:
            return ImGuiKey_LeftShift;
        default:
            return ImGuiKey_None;
    }
}

bool hasImGuiInputState() {
    return ImGui::GetCurrentContext() != nullptr;
}

}  // namespace

void Input::attach(Window& window) {
    window.attachInput(this);

    GLFWwindow* nativeWindow = window.nativeHandle();
    glfwSetKeyCallback(nativeWindow, keyCallback);
    glfwSetWindowFocusCallback(nativeWindow, windowFocusCallback);
    glfwSetCursorEnterCallback(nativeWindow, cursorEnterCallback);
    glfwSetCursorPosCallback(nativeWindow, cursorPositionCallback);
    glfwSetMouseButtonCallback(nativeWindow, mouseButtonCallback);
    glfwSetScrollCallback(nativeWindow, scrollCallback);
    glfwSetCharCallback(nativeWindow, charCallback);
}

void Input::beginFrame() {
    mouseDeltaX_ = 0.0f;
    mouseDeltaY_ = 0.0f;
    scrollDelta_ = 0.0f;
}

bool Input::isKeyDown(const int key) const {
    // When scene input is enabled (cursor captured for the viewport), use the
    // native GLFW key state. ImGui's key state is unreliable while the cursor
    // is disabled / the app window doesn't have ImGui focus.
    if (sceneInputEnabled_) {
        return key >= 0 && key < static_cast<int>(keys_.size()) ? keys_[key] : false;
    }

    if (hasImGuiInputState()) {
        const ImGuiKey imguiKey = toImGuiKey(key);
        if (imguiKey != ImGuiKey_None) {
            return ImGui::IsKeyDown(imguiKey);
        }
    }

    return key >= 0 && key < static_cast<int>(keys_.size()) ? keys_[key] : false;
}

bool Input::isMouseButtonDown(const int button) const {
    const bool rawState =
        button >= 0 && button < static_cast<int>(mouseButtons_.size()) ? mouseButtons_[button] : false;

    if (hasImGuiInputState() && !sceneInputEnabled_) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool imguiState = button >= 0 && button < IM_ARRAYSIZE(io.MouseDown) ? io.MouseDown[button] : false;
        return rawState || imguiState;
    }

    return rawState;
}

float Input::mouseX() const {
    if (hasImGuiInputState() && !sceneInputEnabled_) {
        return ImGui::GetIO().MousePos.x;
    }

    return mouseX_;
}

float Input::mouseY() const {
    if (hasImGuiInputState() && !sceneInputEnabled_) {
        return ImGui::GetIO().MousePos.y;
    }

    return mouseY_;
}

float Input::mouseDeltaX() const {
    // While scene input is enabled the cursor is disabled (GLFW_CURSOR_DISABLED),
    // so ImGui stops updating MouseDelta. Use the raw GLFW cursor-position
    // deltas tracked by our own callback instead.
    if (hasImGuiInputState() && !sceneInputEnabled_) {
        return ImGui::GetIO().MouseDelta.x;
    }

    return mouseDeltaX_;
}

float Input::mouseDeltaY() const {
    if (hasImGuiInputState() && !sceneInputEnabled_) {
        return -ImGui::GetIO().MouseDelta.y;
    }

    return mouseDeltaY_;
}

float Input::scrollDelta() const {
    if (hasImGuiInputState()) {
        return ImGui::GetIO().MouseWheel;
    }

    return scrollDelta_;
}

void Input::setSceneInputEnabled(const bool enabled) {
    sceneInputEnabled_ = enabled;
}

bool Input::isSceneInputEnabled() const {
    return sceneInputEnabled_;
}

void Input::resetPointerState() {
    mouseDeltaX_ = 0.0f;
    mouseDeltaY_ = 0.0f;
    firstMouseEvent_ = true;
}

void Input::keyCallback(GLFWwindow* window, const int key, const int scancode, const int action, const int mods) {
    ImGui_ImplGlfw_KeyCallback(window, key, scancode, action, mods);

    auto* owner = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (owner == nullptr || owner->input_ == nullptr || key < 0) {
        return;
    }

    // --- Temporary diagnostics: log WASD key events ---
    if (key == GLFW_KEY_W || key == GLFW_KEY_A || key == GLFW_KEY_S || key == GLFW_KEY_D) {
        engine::core::Logger::info(
            "KeyEvent key=" + std::to_string(key) + " action=" + std::to_string(action));
    }

    if (key < static_cast<int>(owner->input_->keys_.size())) {
        owner->input_->keys_[key] = action != GLFW_RELEASE;
    }
}

void Input::windowFocusCallback(GLFWwindow* window, const int focused) {
    ImGui_ImplGlfw_WindowFocusCallback(window, focused);
}

void Input::cursorEnterCallback(GLFWwindow* window, const int entered) {
    ImGui_ImplGlfw_CursorEnterCallback(window, entered);
}

void Input::cursorPositionCallback(GLFWwindow* window, const double xpos, const double ypos) {
    ImGui_ImplGlfw_CursorPosCallback(window, xpos, ypos);

    auto* owner = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (owner == nullptr || owner->input_ == nullptr) {
        return;
    }

    auto& input = *owner->input_;
    if (input.firstMouseEvent_) {
        input.mouseX_ = static_cast<float>(xpos);
        input.mouseY_ = static_cast<float>(ypos);
        input.firstMouseEvent_ = false;
    }

    input.mouseDeltaX_ += static_cast<float>(xpos) - input.mouseX_;
    input.mouseDeltaY_ += input.mouseY_ - static_cast<float>(ypos);
    input.mouseX_ = static_cast<float>(xpos);
    input.mouseY_ = static_cast<float>(ypos);
}

void Input::mouseButtonCallback(GLFWwindow* window, const int button, const int action, const int mods) {
    ImGui_ImplGlfw_MouseButtonCallback(window, button, action, mods);

    auto* owner = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (owner == nullptr || owner->input_ == nullptr || button < 0) {
        return;
    }

    if (button < static_cast<int>(owner->input_->mouseButtons_.size())) {
        owner->input_->mouseButtons_[button] = action != GLFW_RELEASE;
    }
}

void Input::scrollCallback(GLFWwindow* window, const double xoffset, const double yoffset) {
    ImGui_ImplGlfw_ScrollCallback(window, xoffset, yoffset);

    auto* owner = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (owner == nullptr || owner->input_ == nullptr) {
        return;
    }

    owner->input_->scrollDelta_ += static_cast<float>(yoffset);
}

void Input::charCallback(GLFWwindow* window, const unsigned int codepoint) {
    ImGui_ImplGlfw_CharCallback(window, codepoint);
}

}  // namespace engine::core
