#pragma once

#include "engine/renderer/render_pass.h"

class Shader;

namespace engine::renderer {

class HdrPass : public IRenderPass {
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

    unsigned int framebuffer_ = 0;
    unsigned int colorTexture_ = 0;
    unsigned int brightnessTexture_ = 0;
    unsigned int depthRenderbuffer_ = 0;
    int width_ = 1;
    int height_ = 1;
    Shader* shader_ = nullptr;
    PassIODeclaration io_{{"shadow.cascade0", "shadow.cascade1", "shadow.cascade2", "shadow.cascade3", "gbuffer.position", "gbuffer.normal", "gbuffer.albedo", "ssao.occlusion"}, {"scene.hdr", "scene.brightness"}};
    std::vector<PassDebugView> debugViews_{{"HDR Scene", 0}, {"Brightness", 0}};
};

}  // namespace engine::renderer
