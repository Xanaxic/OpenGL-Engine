#include "engine/runtime/shadow_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::runtime {

ShadowScenario::ShadowScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager) {}

const char* ShadowScenario::getName() const {
    return "Shadow Study";
}

void ShadowScenario::onAttach() {
    environmentState_.enableBloom = true;
    environmentState_.enableHdr = true;
    environmentState_.enableSsao = true;
    environmentState_.ambientStrength = 0.14f;
    environmentState_.sunIntensity = 1.1f;
    environmentState_.forceRecalculate();

    sceneContent_.initialize(assetManager_);
    gBufferPass_.initialize(width_, height_);
    selectionPass_.initialize(width_, height_);
    cascadeShadowPass_.initialize(2048, 2048);
    pointShadowPass_.initialize(1024, 1024);
    ssaoPass_.initialize(width_, height_);
    hdrPass_.initialize(width_, height_);
    bloomPass_.initialize(width_, height_);
    hdrSceneBuffer_.initialize(width_, height_);
    finalCompositePass_.initialize(width_, height_);

    pointLightingShader_ = &assetManager_.loadShader(
        "scene.shadow.point_lit",
        {
            engine::core::Paths::shader("scene/point_shadow_lit.vert"),
            engine::core::Paths::shader("scene/point_shadow_lit.frag"),
            {},
        });
}

void ShadowScenario::onDetach() {
    finalCompositePass_.shutdown();
    hdrSceneBuffer_.shutdown();
    bloomPass_.shutdown();
    hdrPass_.shutdown();
    ssaoPass_.shutdown();
    pointShadowPass_.shutdown();
    cascadeShadowPass_.shutdown();
    selectionPass_.shutdown();
    gBufferPass_.shutdown();
    sceneContent_.shutdown();
}

void ShadowScenario::onUpdate(const float deltaTime) {
    sceneContent_.update(deltaTime);
}

void ShadowScenario::onRender(engine::renderer::RenderContext& context) {
    if (context.camera() == nullptr) {
        return;
    }

    context.setEnvironmentState(&environmentState_);
    context.setSceneContent(&sceneContent_);
    selectionPass_.execute(context);

    if (mode_ == Mode::DirectionalCascade) {
        gBufferPass_.execute(context);
        cascadeShadowPass_.execute(context);
        ssaoPass_.execute(context);
        hdrPass_.execute(context);
        bloomPass_.execute(context);
        finalCompositePass_.execute(context);
        return;
    }

    pointShadowPass_.execute(context);
    renderPointShadowScene(context);
    bloomPass_.execute(context);
    finalCompositePass_.execute(context);
}

void ShadowScenario::onResize(const int width, const int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    gBufferPass_.resize(width_, height_);
    selectionPass_.resize(width_, height_);
    ssaoPass_.resize(width_, height_);
    hdrPass_.resize(width_, height_);
    hdrSceneBuffer_.resize(width_, height_);
    bloomPass_.resize(width_, height_);
    finalCompositePass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& ShadowScenario::sceneNodes() const {
    return sceneContent_.sceneNodes();
}

std::vector<InspectorEntry> ShadowScenario::inspectorData(const int nodeId) const {
    return sceneContent_.inspectorData(nodeId);
}

bool ShadowScenario::canEditTransform(const int nodeId) const {
    return sceneContent_.canEditTransform(nodeId);
}

bool ShadowScenario::getNodeTransform(const int nodeId, engine::scene::Transform& transform) const {
    return sceneContent_.getNodeTransform(nodeId, transform);
}

bool ShadowScenario::setNodeTransform(const int nodeId, const engine::scene::Transform& transform) {
    return sceneContent_.setNodeTransform(nodeId, transform);
}

void ShadowScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addChoice(
        "shadow_mode",
        "Shadow Mode",
        mode_ == Mode::DirectionalCascade ? 0 : 1,
        {"Directional CSM", "Point Shadow"});
    builder.addToggle("shadow_bloom", "Enable Bloom", environmentState_.enableBloom);
    builder.addSliderFloat("shadow_exposure", "Exposure", environmentState_.exposure, 0.25f, 2.5f);
}

void ShadowScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "shadow_mode") {
        mode_ = change.intValue == 1 ? Mode::PointShadow : Mode::DirectionalCascade;
    } else if (change.id == "shadow_bloom") {
        environmentState_.enableBloom = change.boolValue;
    } else if (change.id == "shadow_exposure") {
        environmentState_.exposure = change.floatValue;
    }
}

void ShadowScenario::renderPointShadowScene(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    hdrSceneBuffer_.bind();
    glViewport(0, 0, width_, height_);
    glClearColor(0.02f, 0.02f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    pointLightingShader_->use();
    pointLightingShader_->setMat4(
        "uProjection",
        glm::perspective(glm::radians(camera->Zoom), static_cast<float>(width_) / static_cast<float>(height_), 0.1f, 120.0f));
    pointLightingShader_->setMat4("uView", camera->GetViewMatrix());
    pointLightingShader_->setVec3("uViewPos", camera->Position);
    pointLightingShader_->setVec3("uLightPos", context.pointLightPosition());
    pointLightingShader_->setFloat("uFarPlane", context.pointShadowFarPlane());
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, context.pointShadowTexture());
    pointLightingShader_->setInt("uPointShadowMap", 0);
    sceneContent_.render(engine::scene::SceneRenderMode::ForwardOpaque, *pointLightingShader_);

    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("scene.hdr", hdrSceneBuffer_.sceneColorTexture());
    context.registerTexture("scene.brightness", hdrSceneBuffer_.brightnessTexture());
    context.addDebugView({"Shadow Scene HDR", hdrSceneBuffer_.sceneColorTexture()});
    context.addDebugView({"Shadow Scene Brightness", hdrSceneBuffer_.brightnessTexture()});
}

}  // namespace engine::runtime
