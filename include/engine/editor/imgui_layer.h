#pragma once

struct GLFWwindow;

namespace engine::editor {

class ImGuiLayer {
public:
    void initialize(GLFWwindow* window);
    void beginFrame();
    void endFrame();
    void shutdown();
};

}  // namespace engine::editor
