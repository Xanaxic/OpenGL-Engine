#include "engine/renderer/passes/shadow_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/renderer/scene_probe.h"
#include "engine/scene/environment_state.h"

#include "shader.h"

#include <glad/glad.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

namespace engine::renderer {

const char* ShadowPass::getName() const {
    return "ShadowPass";
}

void ShadowPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void ShadowPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void ShadowPass::execute(RenderContext& context) {
    auto* probe = context.sceneProbe();
    auto* environmentState = context.environmentState();
    if (probe == nullptr || environmentState == nullptr) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.shadow.depth",
            {
                engine::core::Paths::shader("passes/shadow_depth.vert"),
                engine::core::Paths::shader("passes/shadow_depth.frag"),
                {},
            });
    }

    const glm::vec3 lightPosition = environmentState->sunDirection * 18.0f;
    const glm::mat4 lightProjection = glm::ortho(-14.0f, 14.0f, -14.0f, 14.0f, 1.0f, 40.0f);
    const glm::mat4 lightView = glm::lookAt(lightPosition, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 lightSpaceMatrix = lightProjection * lightView;

    glViewport(0, 0, width_, height_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glCullFace(GL_FRONT);

    shader_->use();
    shader_->setMat4("uLightSpaceMatrix", lightSpaceMatrix);
    probe->render(*shader_);

    glCullFace(GL_BACK);
    Framebuffer::bindDefault();

    context.setLightSpaceMatrix(lightSpaceMatrix);
    context.registerTexture("shadow.depth", depthTexture_);
    debugViews_[0].textureId = depthTexture_;
    context.addDebugView(debugViews_[0]);
}

const PassIODeclaration& ShadowPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& ShadowPass::getDebugViews() const {
    return debugViews_;
}

void ShadowPass::shutdown() {
    if (depthTexture_ != 0) {
        glDeleteTextures(1, &depthTexture_);
        depthTexture_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
}

void ShadowPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glGenTextures(1, &depthTexture_);
    glBindTexture(GL_TEXTURE_2D, depthTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width_, height_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTexture_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
