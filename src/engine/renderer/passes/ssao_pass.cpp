#include "engine/renderer/passes/ssao_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/environment_state.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/common.hpp>
#include <glm/ext/matrix_clip_space.hpp>

#include <random>

namespace engine::renderer {

const char* SsaoPass::getName() const {
    return "SsaoPass";
}

void SsaoPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
    ensureNoiseTexture();
}

void SsaoPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void SsaoPass::execute(RenderContext& context) {
    auto* environmentState = context.environmentState();
    if (environmentState == nullptr) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.ssao",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/ssao.frag"),
                {},
            });
        blurShader_ = &context.assets()->loadShader(
            "pass.ssao_blur",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/ssao_blur.frag"),
                {},
            });
    }

    if (!environmentState->enableSsao) {
        glBindFramebuffer(GL_FRAMEBUFFER, blurFramebuffer_);
        glViewport(0, 0, width_, height_);
        glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        Framebuffer::bindDefault();
        context.registerTexture("ssao.occlusion", blurTexture_);
        debugViews_[0].textureId = occlusionTexture_;
        debugViews_[1].textureId = blurTexture_;
        context.addDebugView(debugViews_[0]);
        context.addDebugView(debugViews_[1]);
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glClear(GL_COLOR_BUFFER_BIT);
    shader_->use();
    for (size_t index = 0; index < kernel_.size(); ++index) {
        shader_->setVec3("uSamples[" + std::to_string(index) + "]", kernel_[index]);
    }
    shader_->setMat4("uProjection", glm::perspective(
        glm::radians(context.camera()->Zoom),
        static_cast<float>(context.viewportWidth()) / static_cast<float>(context.viewportHeight()),
        0.1f,
        100.0f));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, context.texture("gbuffer.position"));
    shader_->setInt("uPosition", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, context.texture("gbuffer.normal"));
    shader_->setInt("uNormal", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, noiseTexture_);
    shader_->setInt("uNoise", 2);
    shader_->setVec2("uNoiseScale", static_cast<float>(width_) / 4.0f, static_cast<float>(height_) / 4.0f);
    Primitives::renderQuad();

    glBindFramebuffer(GL_FRAMEBUFFER, blurFramebuffer_);
    glClear(GL_COLOR_BUFFER_BIT);
    blurShader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, occlusionTexture_);
    blurShader_->setInt("uSsaoInput", 0);
    Primitives::renderQuad();

    Framebuffer::bindDefault();

    context.registerTexture("ssao.occlusion", blurTexture_);
    debugViews_[0].textureId = occlusionTexture_;
    debugViews_[1].textureId = blurTexture_;
    context.addDebugView(debugViews_[0]);
    context.addDebugView(debugViews_[1]);
}

const PassIODeclaration& SsaoPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& SsaoPass::getDebugViews() const {
    return debugViews_;
}

void SsaoPass::shutdown() {
    if (noiseTexture_ != 0) {
        glDeleteTextures(1, &noiseTexture_);
        noiseTexture_ = 0;
    }
    if (occlusionTexture_ != 0) {
        glDeleteTextures(1, &occlusionTexture_);
        occlusionTexture_ = 0;
    }
    if (blurTexture_ != 0) {
        glDeleteTextures(1, &blurTexture_);
        blurTexture_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
    if (blurFramebuffer_ != 0) {
        glDeleteFramebuffers(1, &blurFramebuffer_);
        blurFramebuffer_ = 0;
    }
}

void SsaoPass::rebuild() {
    if (occlusionTexture_ != 0) {
        glDeleteTextures(1, &occlusionTexture_);
    }
    if (blurTexture_ != 0) {
        glDeleteTextures(1, &blurTexture_);
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
    }
    if (blurFramebuffer_ != 0) {
        glDeleteFramebuffers(1, &blurFramebuffer_);
    }

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glGenTextures(1, &occlusionTexture_);
    glBindTexture(GL_TEXTURE_2D, occlusionTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width_, height_, 0, GL_RED, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, occlusionTexture_, 0);

    glGenFramebuffers(1, &blurFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, blurFramebuffer_);
    glGenTextures(1, &blurTexture_);
    glBindTexture(GL_TEXTURE_2D, blurTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width_, height_, 0, GL_RED, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blurTexture_, 0);

    Framebuffer::bindDefault();
}

void SsaoPass::ensureNoiseTexture() {
    if (!kernel_.empty()) {
        return;
    }

    std::uniform_real_distribution<float> randomFloats(0.0f, 1.0f);
    std::default_random_engine generator;

    for (unsigned int index = 0; index < 64; ++index) {
        glm::vec3 sample(
            randomFloats(generator) * 2.0f - 1.0f,
            randomFloats(generator) * 2.0f - 1.0f,
            randomFloats(generator));
        sample = glm::normalize(sample);
        sample *= randomFloats(generator);
        float scale = static_cast<float>(index) / 64.0f;
        scale = glm::mix(0.1f, 1.0f, scale * scale);
        sample *= scale;
        kernel_.push_back(sample);
    }

    std::vector<glm::vec3> noise;
    noise.reserve(16);
    for (int index = 0; index < 16; ++index) {
        noise.emplace_back(
            randomFloats(generator) * 2.0f - 1.0f,
            randomFloats(generator) * 2.0f - 1.0f,
            0.0f);
    }

    glGenTextures(1, &noiseTexture_);
    glBindTexture(GL_TEXTURE_2D, noiseTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, 4, 4, 0, GL_RGB, GL_FLOAT, noise.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

}  // namespace engine::renderer
