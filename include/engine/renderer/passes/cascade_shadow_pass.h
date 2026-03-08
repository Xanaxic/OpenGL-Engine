#pragma once

#include "engine/renderer/render_pass.h"

#include <glm/mat4x4.hpp>

#include <array>
#include <vector>

class Shader;

namespace engine::renderer {

class CascadeShadowPass : public IRenderPass {
public:
    const char* getName() const override;
    void initialize(int width, int height) override;
    void resize(int width, int height) override;
    void execute(RenderContext& context) override;
    const PassIODeclaration& getIODeclaration() const override;
    const std::vector<PassDebugView>& getDebugViews() const override;
    void shutdown() override;

private:
    void rebuild();

    static constexpr int kCascadeCount = 4;

    unsigned int framebuffer_ = 0;
    std::array<unsigned int, kCascadeCount> depthTextures_{};
    int width_ = 2048;
    int height_ = 2048;
    Shader* shader_ = nullptr;
    PassIODeclaration io_{{}, {"shadow.cascade0", "shadow.cascade1", "shadow.cascade2", "shadow.cascade3"}};
    std::vector<PassDebugView> debugViews_{
        {"Cascade 0", 0},
        {"Cascade 1", 0},
        {"Cascade 2", 0},
        {"Cascade 3", 0},
    };
};

}  // namespace engine::renderer
