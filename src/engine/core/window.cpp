#include "engine/core/window.h"

#include "engine/core/input.h"
#include "engine/core/logger.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <stdexcept>

namespace engine::core {

Window::~Window() {
    shutdown();
}

void Window::initialize(const WindowSpecification& specification) {
    if (!glfwInit()) {
        throw std::runtime_error("Failed to initialize GLFW.");
    }

    // OpenGL 4.5 is required for the FFT ocean pipeline: 4.3 compute shaders
    // (spectrum/FFT passes) plus 4.5 DSA texture APIs (glGetTextureSubImage
    // used for spectrum validation, glTextureStorage* later). Existing shaders
    // target 4.10 core and remain fully compatible.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    width_ = specification.width;
    height_ = specification.height;
    vsyncEnabled_ = specification.vsync;

    handle_ = glfwCreateWindow(width_, height_, specification.title.c_str(), nullptr, nullptr);
    if (handle_ == nullptr) {
        glfwTerminate();
        throw std::runtime_error("Failed to create GLFW window.");
    }

    glfwMakeContextCurrent(handle_);
    glfwSetWindowUserPointer(handle_, this);
    glfwSetFramebufferSizeCallback(handle_, framebufferSizeCallback);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        throw std::runtime_error("Failed to initialize GLAD.");
    }

    setVSync(vsyncEnabled_);
    setCursorMode(CursorMode::Normal);

    Logger::info("Window initialized.");
}

void Window::shutdown() {
    if (handle_ != nullptr) {
        glfwDestroyWindow(handle_);
        handle_ = nullptr;
        glfwTerminate();
    }
}

void Window::pollEvents() const {
    glfwPollEvents();
}

void Window::swapBuffers() const {
    glfwSwapBuffers(handle_);
}

bool Window::shouldClose() const {
    return glfwWindowShouldClose(handle_) != 0;
}

void Window::close() const {
    glfwSetWindowShouldClose(handle_, GLFW_TRUE);
}

void Window::setVSync(const bool enabled) {
    vsyncEnabled_ = enabled;
    glfwSwapInterval(enabled ? 1 : 0);
}

bool Window::isVSyncEnabled() const {
    return vsyncEnabled_;
}

void Window::setCursorMode(const CursorMode mode) {
    if (handle_ == nullptr || cursorMode_ == mode) {
        return;
    }

    cursorMode_ = mode;
    glfwSetInputMode(handle_, GLFW_CURSOR, mode == CursorMode::Disabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (input_ != nullptr) {
        input_->resetPointerState();
    }
}

CursorMode Window::cursorMode() const {
    return cursorMode_;
}

void Window::setResizeCallback(std::function<void(int, int)> callback) {
    resizeCallback_ = std::move(callback);
}

void Window::attachInput(Input* input) {
    input_ = input;
}

GLFWwindow* Window::nativeHandle() const {
    return handle_;
}

int Window::width() const {
    return width_;
}

int Window::height() const {
    return height_;
}

void Window::framebufferSizeCallback(GLFWwindow* window, const int width, const int height) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self == nullptr) {
        return;
    }

    self->width_ = width;
    self->height_ = height;

    glViewport(0, 0, width, height);

    if (self->resizeCallback_) {
        self->resizeCallback_(width, height);
    }
}

}  // namespace engine::core
