#include "engine/renderer/passes/final_composite_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/environment_state.h"

#include "shader.h"

#include <glad/glad.h>

namespace engine::renderer {

const char* FinalCompositePass::getName() const {
    return "FinalCompositePass";
}

void FinalCompositePass::initialize(const int width, const int height) {
    target_.initialize(width, height, "FinalComposite");
}

void FinalCompositePass::resize(const int width, const int height) {
    target_.resize(width, height);
}

void FinalCompositePass::execute(RenderContext& context) {
    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.final_composite",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/final_composite.frag"),
                {},
            });
    }

    ensureFallbackTextures();
    auto* environmentState = context.environmentState();
    const bool enableHdr = environmentState != nullptr ? environmentState->enableHdr : true;
    const bool enableBloom = environmentState != nullptr ? environmentState->enableBloom : true;
    const float exposure = environmentState != nullptr ? environmentState->exposure : 1.0f;
    const float bloomStrength = environmentState != nullptr ? environmentState->bloomStrength : 0.75f;

    target_.bind();
    glViewport(0, 0, target_.width(), target_.height());
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    shader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, context.texture("environment.background") != 0 ? context.texture("environment.background") : blackTexture_);
    shader_->setInt("uEnvironmentBackground", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, context.texture("environment.sun") != 0 ? context.texture("environment.sun") : transparentTexture_);
    shader_->setInt("uSunOverlay", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, context.texture("scene.hdr") != 0 ? context.texture("scene.hdr") : blackTexture_);
    shader_->setInt("uSceneHdr", 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, context.texture("bloom.blur") != 0 ? context.texture("bloom.blur") : blackTexture_);
    shader_->setInt("uBloomBlur", 3);
    shader_->setBool("uEnableHdr", enableHdr);
    shader_->setBool("uEnableBloom", enableBloom);
    shader_->setFloat("uExposure", exposure);
    shader_->setFloat("uBloomStrength", bloomStrength);
    shader_->setBool("uLinearSceneColor", linearSceneColor_);
    Primitives::renderQuad();

    glEnable(GL_DEPTH_TEST);
    Framebuffer::bindDefault();

    context.registerTexture("viewport.final", target_.textureId());
    context.setFinalOutputTexture(target_.textureId());
    debugViews_[0].textureId = target_.textureId();
    context.addDebugView(debugViews_[0]);
}

const PassIODeclaration& FinalCompositePass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& FinalCompositePass::getDebugViews() const {
    return debugViews_;
}

void FinalCompositePass::shutdown() {
    target_.shutdown();
    if (blackTexture_ != 0) {
        glDeleteTextures(1, &blackTexture_);
        blackTexture_ = 0;
    }
    if (transparentTexture_ != 0) {
        glDeleteTextures(1, &transparentTexture_);
        transparentTexture_ = 0;
    }
}

unsigned int FinalCompositePass::textureId() const {
    return target_.textureId();
}

void FinalCompositePass::ensureFallbackTextures() {
    if (blackTexture_ == 0) {
        glGenTextures(1, &blackTexture_);
        glBindTexture(GL_TEXTURE_2D, blackTexture_);
        const unsigned char blackPixel[] = {0, 0, 0, 255};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, blackPixel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    if (transparentTexture_ == 0) {
        glGenTextures(1, &transparentTexture_);
        glBindTexture(GL_TEXTURE_2D, transparentTexture_);
        const unsigned char transparentPixel[] = {0, 0, 0, 0};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, transparentPixel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
}

}  // namespace engine::renderer
