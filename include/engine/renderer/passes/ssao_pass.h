#pragma once

#include "engine/renderer/render_pass.h"

#include <glm/vec3.hpp>

class Shader;

namespace engine::renderer {

class SsaoPass : public IRenderPass {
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
    void ensureNoiseTexture();

    unsigned int framebuffer_ = 0;
    unsigned int blurFramebuffer_ = 0;
    unsigned int occlusionTexture_ = 0;
    unsigned int blurTexture_ = 0;
    unsigned int noiseTexture_ = 0;
    int width_ = 1;
    int height_ = 1;
    Shader* shader_ = nullptr;
    Shader* blurShader_ = nullptr;
    std::vector<glm::vec3> kernel_;
    PassIODeclaration io_{{"gbuffer.position", "gbuffer.normal"}, {"ssao.occlusion"}};
    std::vector<PassDebugView> debugViews_{{"SSAO Raw", 0}, {"SSAO Blur", 0}};
};

}  // namespace engine::renderer
