#pragma once

#include "engine/renderer/render_pass.h"

class Shader;

namespace engine::renderer {

class BloomPass : public IRenderPass {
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

    unsigned int framebuffers_[2] = {0, 0};
    unsigned int blurTextures_[2] = {0, 0};
    int width_ = 1;
    int height_ = 1;
    Shader* shader_ = nullptr;
    PassIODeclaration io_{{"scene.brightness"}, {"bloom.blur"}};
    std::vector<PassDebugView> debugViews_{{"Bloom", 0}};
};

}  // namespace engine::renderer
