#pragma once

#include "engine/renderer/render_pass.h"
#include "engine/renderer/render_target.h"

#include <glm/vec3.hpp>

class Shader;

namespace engine::renderer {

class PointShadowPass : public IRenderPass {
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
    void renderPreview();

    unsigned int framebuffer_ = 0;
    unsigned int depthCubemap_ = 0;
    int width_ = 1024;
    int height_ = 1024;
    Shader* depthShader_ = nullptr;
    Shader* previewShader_ = nullptr;
    RenderTarget previewTarget_;
    glm::vec3 lightPosition_{0.0f, 3.0f, 0.0f};
    float farPlane_ = 25.0f;
    PassIODeclaration io_{{}, {"shadow.point", "shadow.point.preview"}};
    std::vector<PassDebugView> debugViews_{{"Point Shadow Preview", 0}};
};

}  // namespace engine::renderer
