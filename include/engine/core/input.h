#pragma once

#include <array>

struct GLFWwindow;

namespace engine::core {

class Window;

class Input {
public:
    void attach(Window& window);
    void beginFrame();

    bool isKeyDown(int key) const;
    bool isMouseButtonDown(int button) const;

    float mouseX() const;
    float mouseY() const;
    float mouseDeltaX() const;
    float mouseDeltaY() const;
    float scrollDelta() const;

    void setSceneInputEnabled(bool enabled);
    bool isSceneInputEnabled() const;
    void resetPointerState();

private:
    friend class Window;

    static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void windowFocusCallback(GLFWwindow* window, int focused);
    static void cursorEnterCallback(GLFWwindow* window, int entered);
    static void cursorPositionCallback(GLFWwindow* window, double xpos, double ypos);
    static void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void scrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void charCallback(GLFWwindow* window, unsigned int codepoint);

    std::array<bool, 512> keys_{};
    std::array<bool, 16> mouseButtons_{};
    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    float mouseDeltaX_ = 0.0f;
    float mouseDeltaY_ = 0.0f;
    float scrollDelta_ = 0.0f;
    bool firstMouseEvent_ = true;
    bool sceneInputEnabled_ = false;
};

}  // namespace engine::core
