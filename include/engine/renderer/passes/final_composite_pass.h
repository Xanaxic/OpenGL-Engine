#pragma once

#include "engine/renderer/render_pass.h"
#include "engine/renderer/render_target.h"

class Shader;

namespace engine::renderer {

class FinalCompositePass : public IRenderPass {
public:
    const char* getName() const override;
    void initialize(int width, int height) override;
    void resize(int width, int height) override;
    void execute(RenderContext& context) override;
    const PassIODeclaration& getIODeclaration() const override;
    const std::vector<PassDebugView>& getDebugViews() const override;
    void shutdown() override;

    unsigned int textureId() const;
    // Opt in for scenes authored in linear light; existing scenes retain their output.
    void setLinearSceneColor(bool enabled) { linearSceneColor_ = enabled; }

private:
    void ensureFallbackTextures();

    RenderTarget target_;
    Shader* shader_ = nullptr;
    unsigned int blackTexture_ = 0;
    unsigned int transparentTexture_ = 0;
    bool linearSceneColor_ = false;
    PassIODeclaration io_{
        {"environment.background", "environment.sun", "scene.hdr", "bloom.blur"},
        {"viewport.final"},
    };
    std::vector<PassDebugView> debugViews_{{"Final Composite", 0}};
};

}  // namespace engine::renderer
