#pragma once

#include "engine/renderer/render_pass.h"

class Shader;

namespace engine::renderer {

class SceneProbePass : public IRenderPass {
public:
    const char* getName() const override;
    void initialize(int width, int height) override;
    void resize(int width, int height) override;
    void execute(RenderContext& context) override;
    const PassIODeclaration& getIODeclaration() const override;
    const std::vector<PassDebugView>& getDebugViews() const override;
    void shutdown() override;

    unsigned int positionTexture() const;
    unsigned int normalTexture() const;
    unsigned int albedoTexture() const;

private:
    void rebuild();

    unsigned int framebuffer_ = 0;
    unsigned int positionTexture_ = 0;
    unsigned int normalTexture_ = 0;
    unsigned int albedoTexture_ = 0;
    unsigned int depthRenderbuffer_ = 0;
    int width_ = 1;
    int height_ = 1;
    Shader* shader_ = nullptr;
    PassIODeclaration io_{{}, {"gbuffer.position", "gbuffer.normal", "gbuffer.albedo"}};
    std::vector<PassDebugView> debugViews_{
        {"GBuffer Position", 0},
        {"GBuffer Normal", 0},
        {"GBuffer Albedo", 0},
    };
};

}  // namespace engine::renderer
