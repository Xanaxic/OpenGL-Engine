#include "engine/renderer/passes/gbuffer_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/scene_content.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::renderer {

const char* GBufferPass::getName() const {
    return "GBufferPass";
}

void GBufferPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void GBufferPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void GBufferPass::execute(RenderContext& context) {
    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.gbuffer",
            {
                engine::core::Paths::shader("passes/scene_probe_gbuffer.vert"),
                engine::core::Paths::shader("passes/scene_probe_gbuffer.frag"),
                {},
            });
    }

    auto* sceneContent = context.sceneContent();
    auto* camera = context.camera();
    if (sceneContent == nullptr || camera == nullptr) {
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const glm::mat4 projection = glm::perspective(
        glm::radians(camera->Zoom),
        static_cast<float>(width_) / static_cast<float>(height_),
        0.1f,
        120.0f);

    shader_->use();
    shader_->setMat4("uProjection", projection);
    shader_->setMat4("uView", camera->GetViewMatrix());
    sceneContent->render(engine::scene::SceneRenderMode::GBuffer, *shader_);

    Framebuffer::bindDefault();

    context.registerTexture("gbuffer.position", positionTexture_);
    context.registerTexture("gbuffer.normal", normalTexture_);
    context.registerTexture("gbuffer.albedo", albedoTexture_);

    debugViews_[0].textureId = positionTexture_;
    debugViews_[1].textureId = normalTexture_;
    debugViews_[2].textureId = albedoTexture_;
    context.addDebugView(debugViews_[0]);
    context.addDebugView(debugViews_[1]);
    context.addDebugView(debugViews_[2]);
}

const PassIODeclaration& GBufferPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& GBufferPass::getDebugViews() const {
    return debugViews_;
}

void GBufferPass::shutdown() {
    if (positionTexture_ != 0) {
        glDeleteTextures(1, &positionTexture_);
        positionTexture_ = 0;
    }
    if (normalTexture_ != 0) {
        glDeleteTextures(1, &normalTexture_);
        normalTexture_ = 0;
    }
    if (albedoTexture_ != 0) {
        glDeleteTextures(1, &albedoTexture_);
        albedoTexture_ = 0;
    }
    if (depthRenderbuffer_ != 0) {
        glDeleteRenderbuffers(1, &depthRenderbuffer_);
        depthRenderbuffer_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
}

void GBufferPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);

    glGenTextures(1, &positionTexture_);
    glBindTexture(GL_TEXTURE_2D, positionTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, positionTexture_, 0);

    glGenTextures(1, &normalTexture_);
    glBindTexture(GL_TEXTURE_2D, normalTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normalTexture_, 0);

    glGenTextures(1, &albedoTexture_);
    glBindTexture(GL_TEXTURE_2D, albedoTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, albedoTexture_, 0);

    const unsigned int attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2};
    glDrawBuffers(3, attachments);

    glGenRenderbuffers(1, &depthRenderbuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRenderbuffer_);

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
