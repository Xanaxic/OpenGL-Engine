#include "engine/renderer/passes/hdr_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/scene_content.h"
#include "engine/scene/environment_state.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>

namespace engine::renderer {

const char* HdrPass::getName() const {
    return "HdrPass";
}

void HdrPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void HdrPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void HdrPass::execute(RenderContext& context) {
    auto* environmentState = context.environmentState();
    auto* camera = context.camera();
    if (environmentState == nullptr || camera == nullptr) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.hdr_lighting",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/hdr_lighting.frag"),
                {},
            });
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    shader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, context.texture("gbuffer.position"));
    shader_->setInt("uPosition", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, context.texture("gbuffer.normal"));
    shader_->setInt("uNormal", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, context.texture("gbuffer.albedo"));
    shader_->setInt("uAlbedo", 2);

    for (int index = 0; index < 4; ++index) {
        glActiveTexture(GL_TEXTURE3 + index);
        glBindTexture(GL_TEXTURE_2D, context.texture("shadow.cascade" + std::to_string(index)));
        shader_->setInt("uCascadeShadowMaps[" + std::to_string(index) + "]", 3 + index);
    }

    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_2D, context.texture("ssao.occlusion"));
    shader_->setInt("uSsao", 7);
    shader_->setVec3("uCameraPos", camera->Position);
    shader_->setVec3("uLightDirection", -environmentState->sunDirection);
    shader_->setVec3("uLightColor", environmentState->lightColor);
    shader_->setVec3("uAmbientColor", environmentState->ambientColor);
    shader_->setMat4("uView", camera->GetViewMatrix());

    const auto& lightMatrices = context.cascadeLightMatrices();
    const auto& cascadeSplits = context.cascadeSplitDistances();
    shader_->setInt("uCascadeCount", static_cast<int>(lightMatrices.size()));
    for (int index = 0; index < 4; ++index) {
        if (index < static_cast<int>(lightMatrices.size())) {
            shader_->setMat4("uLightSpaceMatrices[" + std::to_string(index) + "]", lightMatrices[index]);
            shader_->setFloat("uCascadeSplits[" + std::to_string(index) + "]", cascadeSplits[index]);
        } else {
            shader_->setMat4("uLightSpaceMatrices[" + std::to_string(index) + "]", glm::mat4(1.0f));
            shader_->setFloat("uCascadeSplits[" + std::to_string(index) + "]", 1000.0f);
        }
    }
    Primitives::renderQuad();

    Framebuffer::bindDefault();

    context.registerTexture("scene.hdr", colorTexture_);
    context.registerTexture("scene.brightness", brightnessTexture_);
    debugViews_[0].textureId = colorTexture_;
    debugViews_[1].textureId = brightnessTexture_;
    context.addDebugView(debugViews_[0]);
    context.addDebugView(debugViews_[1]);
}

const PassIODeclaration& HdrPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& HdrPass::getDebugViews() const {
    return debugViews_;
}

void HdrPass::shutdown() {
    if (colorTexture_ != 0) {
        glDeleteTextures(1, &colorTexture_);
        colorTexture_ = 0;
    }
    if (brightnessTexture_ != 0) {
        glDeleteTextures(1, &brightnessTexture_);
        brightnessTexture_ = 0;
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

void HdrPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);

    glGenTextures(1, &colorTexture_);
    glBindTexture(GL_TEXTURE_2D, colorTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture_, 0);

    glGenTextures(1, &brightnessTexture_);
    glBindTexture(GL_TEXTURE_2D, brightnessTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, brightnessTexture_, 0);

    const unsigned int attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, attachments);

    glGenRenderbuffers(1, &depthRenderbuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRenderbuffer_);

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
