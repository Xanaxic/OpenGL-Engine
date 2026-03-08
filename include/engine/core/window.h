#pragma once

#include <functional>
#include <string>

struct GLFWwindow;

namespace engine::core {

class Input;

enum class CursorMode {
    Normal,
    Disabled,
};

struct WindowSpecification {
    int width = 1600;
    int height = 900;
    std::string title = "OpenGL Engine Prototype";
    bool vsync = true;
};

class Window {
public:
    Window() = default;
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void initialize(const WindowSpecification& specification);
    void shutdown();

    void pollEvents() const;
    void swapBuffers() const;
    bool shouldClose() const;
    void close() const;

    void setVSync(bool enabled);
    bool isVSyncEnabled() const;
    void setCursorMode(CursorMode mode);
    CursorMode cursorMode() const;

    void setResizeCallback(std::function<void(int, int)> callback);
    void attachInput(Input* input);

    GLFWwindow* nativeHandle() const;
    int width() const;
    int height() const;

private:
    friend class Input;
    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);

    GLFWwindow* handle_ = nullptr;
    Input* input_ = nullptr;
    std::function<void(int, int)> resizeCallback_;
    int width_ = 0;
    int height_ = 0;
    bool vsyncEnabled_ = true;
    CursorMode cursorMode_ = CursorMode::Normal;
};

}  // namespace engine::core
