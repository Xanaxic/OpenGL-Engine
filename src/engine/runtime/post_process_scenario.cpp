#include "engine/runtime/post_process_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::runtime {

PostProcessScenario::PostProcessScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager) {}

const char* PostProcessScenario::getName() const {
    return "Post Process";
}

void PostProcessScenario::onAttach() {
    environmentState_.enableHdr = true;
    environmentState_.enableBloom = true;
    environmentState_.exposure = 1.0f;
    sceneContent_.initialize(assetManager_);
    hdrSceneBuffer_.initialize(width_, height_);
    selectionPass_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    finalCompositePass_.initialize(width_, height_);

    forwardShader_ = &assetManager_.loadShader(
        "scene.post_process.forward",
        {
            engine::core::Paths::shader("scene/hdr_forward.vert"),
            engine::core::Paths::shader("scene/hdr_forward.frag"),
            {},
        });
}

void PostProcessScenario::onDetach() {
    finalCompositePass_.shutdown();
    bloomPass_.shutdown();
    selectionPass_.shutdown();
    hdrSceneBuffer_.shutdown();
    sceneContent_.shutdown();
}

void PostProcessScenario::onUpdate(const float deltaTime) {
    sceneContent_.update(deltaTime);
}

void PostProcessScenario::onRender(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&sceneContent_);
    selectionPass_.execute(context);

    hdrSceneBuffer_.bind();
    glViewport(0, 0, width_, height_);
    glClearColor(0.03f, 0.03f, 0.04f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    forwardShader_->use();
    forwardShader_->setMat4(
        "uProjection",
        glm::perspective(glm::radians(camera->Zoom), static_cast<float>(width_) / static_cast<float>(height_), 0.1f, 120.0f));
    forwardShader_->setMat4("uView", camera->GetViewMatrix());
    forwardShader_->setVec3("uViewPos", camera->Position);
    const auto& lightPositions = sceneContent_.lightPositions();
    const auto& lightColors = sceneContent_.lightColors();
    forwardShader_->setInt("uLightCount", static_cast<int>(lightPositions.size()));
    for (int index = 0; index < static_cast<int>(lightPositions.size()); ++index) {
        forwardShader_->setVec3("uLights[" + std::to_string(index) + "].position", lightPositions[index]);
        forwardShader_->setVec3("uLights[" + std::to_string(index) + "].color", lightColors[index]);
    }
    sceneContent_.render(engine::scene::SceneRenderMode::ForwardOpaque, *forwardShader_);

    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("scene.hdr", hdrSceneBuffer_.sceneColorTexture());
    context.registerTexture("scene.brightness", hdrSceneBuffer_.brightnessTexture());
    context.addDebugView({"Post HDR Scene", hdrSceneBuffer_.sceneColorTexture()});
    context.addDebugView({"Post Brightness", hdrSceneBuffer_.brightnessTexture()});

    bloomPass_.execute(context);
    finalCompositePass_.execute(context);
}

void PostProcessScenario::onResize(const int width, const int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    hdrSceneBuffer_.resize(width_, height_);
    selectionPass_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
    finalCompositePass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& PostProcessScenario::sceneNodes() const {
    return sceneContent_.sceneNodes();
}

std::vector<InspectorEntry> PostProcessScenario::inspectorData(const int nodeId) const {
    return sceneContent_.inspectorData(nodeId);
}

bool PostProcessScenario::canEditTransform(const int nodeId) const {
    return sceneContent_.canEditTransform(nodeId);
}

bool PostProcessScenario::getNodeTransform(const int nodeId, engine::scene::Transform& transform) const {
    return sceneContent_.getNodeTransform(nodeId, transform);
}

bool PostProcessScenario::setNodeTransform(const int nodeId, const engine::scene::Transform& transform) {
    return sceneContent_.setNodeTransform(nodeId, transform);
}

void PostProcessScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addToggle("post_hdr", "Enable HDR", environmentState_.enableHdr);
    builder.addToggle("post_bloom", "Enable Bloom", environmentState_.enableBloom);
    builder.addSliderFloat("post_exposure", "Exposure", environmentState_.exposure, 0.25f, 2.5f);
    builder.addSliderFloat("post_bloom_strength", "Bloom Strength", environmentState_.bloomStrength, 0.0f, 2.0f);
}

void PostProcessScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "post_hdr") {
        environmentState_.enableHdr = change.boolValue;
    } else if (change.id == "post_bloom") {
        environmentState_.enableBloom = change.boolValue;
    } else if (change.id == "post_exposure") {
        environmentState_.exposure = change.floatValue;
    } else if (change.id == "post_bloom_strength") {
        environmentState_.bloomStrength = change.floatValue;
    }
}

}  // namespace engine::runtime
