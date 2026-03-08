#include "engine/runtime/composite_outdoor_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>

namespace engine::runtime {

CompositeOutdoorScenario::CompositeOutdoorScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager),
      environmentRenderer_(assetManager) {}

const char* CompositeOutdoorScenario::getName() const {
    return "Composite Outdoor";
}

void CompositeOutdoorScenario::onAttach() {
    environmentState_.forceRecalculate();
    sceneProbe_.initialize();
    environmentRenderer_.initialize(width_, height_);
    sunRenderer_.initialize(width_, height_);
    sceneProbePass_.initialize(width_, height_);
    shadowPass_.initialize(width_, height_);
    ssaoPass_.initialize(width_, height_);
    hdrPass_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    viewportTarget_.initialize(width_, height_, "CompositeOutdoorViewport");

    compositeShader_ = &assetManager_.loadShader(
        "pass.final_composite",
        {
            engine::core::Paths::shader("passes/fullscreen_quad.vert"),
            engine::core::Paths::shader("passes/final_composite.frag"),
            {},
        });
}

void CompositeOutdoorScenario::onDetach() {
    viewportTarget_.shutdown();
    bloomPass_.shutdown();
    hdrPass_.shutdown();
    ssaoPass_.shutdown();
    shadowPass_.shutdown();
    sceneProbePass_.shutdown();
    sunRenderer_.shutdown();
    environmentRenderer_.shutdown();
    sceneProbe_.shutdown();
}

void CompositeOutdoorScenario::onUpdate(const float deltaTime) {
    environmentState_.update(deltaTime);
}

void CompositeOutdoorScenario::onRender(engine::renderer::RenderContext& context) {
    if (context.camera() == nullptr) {
        return;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneProbe(&sceneProbe_);

    sceneProbePass_.execute(context);
    shadowPass_.execute(context);
    ssaoPass_.execute(context);
    hdrPass_.execute(context);
    bloomPass_.execute(context);

    environmentRenderer_.render(*context.camera(), environmentState_);
    sunRenderer_.render(*context.camera(), environmentState_);

    context.registerTexture("environment.background", environmentRenderer_.textureId());
    context.registerTexture("environment.sun", sunRenderer_.textureId());

    viewportTarget_.bind();
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    compositeShader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, context.texture("environment.background"));
    compositeShader_->setInt("uEnvironmentBackground", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, context.texture("environment.sun"));
    compositeShader_->setInt("uSunOverlay", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, context.texture("scene.hdr"));
    compositeShader_->setInt("uSceneHdr", 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, context.texture("bloom.blur"));
    compositeShader_->setInt("uBloomBlur", 3);
    compositeShader_->setBool("uEnableHdr", environmentState_.enableHdr);
    compositeShader_->setBool("uEnableBloom", environmentState_.enableBloom);
    compositeShader_->setFloat("uExposure", environmentState_.exposure);
    compositeShader_->setFloat("uBloomStrength", environmentState_.bloomStrength);
    engine::renderer::Primitives::renderQuad();

    glEnable(GL_DEPTH_TEST);
    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("viewport.final", viewportTarget_.textureId());
    context.addDebugView({"Environment Background", environmentRenderer_.textureId()});
    context.addDebugView({"Sun Overlay", sunRenderer_.textureId()});
    context.addDebugView({"Final Composite", viewportTarget_.textureId()});
    context.setFinalOutputTexture(viewportTarget_.textureId());
}

void CompositeOutdoorScenario::onResize(const int width, const int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    viewportTarget_.resize(width_, height_);
    environmentRenderer_.resize(width_, height_);
    sunRenderer_.resize(width_, height_);
    sceneProbePass_.resize(width_, height_);
    shadowPass_.resize(width_, height_);
    ssaoPass_.resize(width_, height_);
    hdrPass_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
}

}  // namespace engine::runtime
