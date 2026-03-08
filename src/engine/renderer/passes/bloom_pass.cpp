#include "engine/renderer/passes/bloom_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/environment_state.h"

#include "shader.h"

#include <glad/glad.h>

namespace engine::renderer {

const char* BloomPass::getName() const {
    return "BloomPass";
}

void BloomPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void BloomPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void BloomPass::execute(RenderContext& context) {
    auto* environmentState = context.environmentState();
    if (environmentState == nullptr) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.bloom_blur",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/bloom_blur.frag"),
                {},
            });
    }

    if (!environmentState->enableBloom) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_[0]);
        glViewport(0, 0, width_, height_);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        Framebuffer::bindDefault();
        context.registerTexture("bloom.blur", blurTextures_[0]);
        debugViews_[0].textureId = blurTextures_[0];
        context.addDebugView(debugViews_[0]);
        return;
    }

    bool horizontal = true;
    bool firstIteration = true;
    constexpr int passes = 8;

    shader_->use();
    for (int pass = 0; pass < passes; ++pass) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_[horizontal ? 1 : 0]);
        glViewport(0, 0, width_, height_);
        glClear(GL_COLOR_BUFFER_BIT);
        shader_->setBool("uHorizontal", horizontal);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, firstIteration ? context.texture("scene.brightness") : blurTextures_[horizontal ? 0 : 1]);
        shader_->setInt("uImage", 0);
        Primitives::renderQuad();
        horizontal = !horizontal;
        if (firstIteration) {
            firstIteration = false;
        }
    }

    Framebuffer::bindDefault();

    const unsigned int resultTexture = blurTextures_[horizontal ? 0 : 1];
    context.registerTexture("bloom.blur", resultTexture);
    debugViews_[0].textureId = resultTexture;
    context.addDebugView(debugViews_[0]);
}

const PassIODeclaration& BloomPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& BloomPass::getDebugViews() const {
    return debugViews_;
}

void BloomPass::shutdown() {
    glDeleteFramebuffers(2, framebuffers_);
    glDeleteTextures(2, blurTextures_);
    framebuffers_[0] = 0;
    framebuffers_[1] = 0;
    blurTextures_[0] = 0;
    blurTextures_[1] = 0;
}

void BloomPass::rebuild() {
    if (framebuffers_[0] != 0 || framebuffers_[1] != 0) {
        glDeleteFramebuffers(2, framebuffers_);
        glDeleteTextures(2, blurTextures_);
        framebuffers_[0] = 0;
        framebuffers_[1] = 0;
        blurTextures_[0] = 0;
        blurTextures_[1] = 0;
    }

    glGenFramebuffers(2, framebuffers_);
    glGenTextures(2, blurTextures_);

    for (int index = 0; index < 2; ++index) {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers_[index]);
        glBindTexture(GL_TEXTURE_2D, blurTextures_[index]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blurTextures_[index], 0);
    }

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
