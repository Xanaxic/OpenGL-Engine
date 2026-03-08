#include "engine/runtime/composite_outdoor_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/renderer/render_context.h"

#include "camera.h"

namespace engine::runtime {

CompositeOutdoorScenario::CompositeOutdoorScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager),
      environmentRenderer_(assetManager) {}

const char* CompositeOutdoorScenario::getName() const {
    return "Composite Outdoor";
}

void CompositeOutdoorScenario::onAttach() {
    environmentState_.forceRecalculate();
    sceneContent_.initialize(assetManager_);
    environmentRenderer_.initialize(width_, height_);
    sunRenderer_.initialize(width_, height_);
    gBufferPass_.initialize(width_, height_);
    selectionPass_.initialize(width_, height_);
    cascadeShadowPass_.initialize(2048, 2048);
    ssaoPass_.initialize(width_, height_);
    hdrPass_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    finalCompositePass_.initialize(width_, height_);
}

void CompositeOutdoorScenario::onDetach() {
    finalCompositePass_.shutdown();
    bloomPass_.shutdown();
    hdrPass_.shutdown();
    ssaoPass_.shutdown();
    cascadeShadowPass_.shutdown();
    selectionPass_.shutdown();
    gBufferPass_.shutdown();
    sunRenderer_.shutdown();
    environmentRenderer_.shutdown();
    sceneContent_.shutdown();
}

void CompositeOutdoorScenario::onUpdate(const float deltaTime) {
    environmentState_.update(deltaTime);
    sceneContent_.update(deltaTime);
}

void CompositeOutdoorScenario::onRender(engine::renderer::RenderContext& context) {
    if (context.camera() == nullptr) {
        return;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&sceneContent_);

    selectionPass_.execute(context);
    gBufferPass_.execute(context);
    cascadeShadowPass_.execute(context);
    ssaoPass_.execute(context);
    hdrPass_.execute(context);
    bloomPass_.execute(context);

    environmentRenderer_.render(*context.camera(), environmentState_);
    sunRenderer_.render(*context.camera(), environmentState_);
    context.registerTexture("environment.background", environmentRenderer_.textureId());
    context.registerTexture("environment.sun", sunRenderer_.textureId());
    context.addDebugView({"Environment Background", environmentRenderer_.textureId()});
    context.addDebugView({"Sun Overlay", sunRenderer_.textureId()});

    finalCompositePass_.execute(context);
}

void CompositeOutdoorScenario::onResize(const int width, const int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    environmentRenderer_.resize(width_, height_);
    sunRenderer_.resize(width_, height_);
    gBufferPass_.resize(width_, height_);
    selectionPass_.resize(width_, height_);
    ssaoPass_.resize(width_, height_);
    hdrPass_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
    finalCompositePass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& CompositeOutdoorScenario::sceneNodes() const {
    return sceneContent_.sceneNodes();
}

std::vector<InspectorEntry> CompositeOutdoorScenario::inspectorData(const int nodeId) const {
    return sceneContent_.inspectorData(nodeId);
}

bool CompositeOutdoorScenario::canEditTransform(const int nodeId) const {
    return sceneContent_.canEditTransform(nodeId);
}

bool CompositeOutdoorScenario::getNodeTransform(const int nodeId, engine::scene::Transform& transform) const {
    return sceneContent_.getNodeTransform(nodeId, transform);
}

bool CompositeOutdoorScenario::setNodeTransform(const int nodeId, const engine::scene::Transform& transform) {
    return sceneContent_.setNodeTransform(nodeId, transform);
}

void CompositeOutdoorScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addToggle("animate_time", "Animate Time", environmentState_.animateTime);
    builder.addSliderFloat("time_scale", "Scenario Time Scale", environmentState_.timeScale, 0.0f, 0.10f);
    builder.addSliderFloat("sun_intensity", "Scenario Sun Intensity", environmentState_.sunIntensity, 0.10f, 3.0f);
}

void CompositeOutdoorScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "animate_time") {
        environmentState_.animateTime = change.boolValue;
    } else if (change.id == "time_scale") {
        environmentState_.timeScale = change.floatValue;
    } else if (change.id == "sun_intensity") {
        environmentState_.sunIntensity = change.floatValue;
        environmentState_.forceRecalculate();
    }
}

}  // namespace engine::runtime
