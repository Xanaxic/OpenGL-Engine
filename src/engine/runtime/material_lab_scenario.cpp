#include "engine/runtime/material_lab_scenario.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::runtime {

MaterialLabScenario::MaterialLabScenario(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager) {}

const char* MaterialLabScenario::getName() const {
    return "Material Lab";
}

void MaterialLabScenario::onAttach() {
    sceneContent_.initialize(assetManager_);
    viewportTarget_.initialize(width_, height_, "MaterialLabViewport");
    selectionPass_.initialize(width_, height_);
    normalShader_ = &assetManager_.loadShader(
        "scene.material_lab.normal",
        {
            engine::core::Paths::shader("scene/normal_mapping.vert"),
            engine::core::Paths::shader("scene/normal_mapping.frag"),
            {},
        });
    parallaxShader_ = &assetManager_.loadShader(
        "scene.material_lab.parallax",
        {
            engine::core::Paths::shader("scene/parallax_mapping.vert"),
            engine::core::Paths::shader("scene/parallax_mapping.frag"),
            {},
        });
}

void MaterialLabScenario::onDetach() {
    selectionPass_.shutdown();
    viewportTarget_.shutdown();
    sceneContent_.shutdown();
}

void MaterialLabScenario::onUpdate(const float deltaTime) {
    sceneContent_.update(deltaTime);
}

void MaterialLabScenario::onRender(engine::renderer::RenderContext& context) {
    auto* camera = context.camera();
    if (camera == nullptr) {
        return;
    }

    context.setSceneContent(&sceneContent_);
    selectionPass_.execute(context);

    viewportTarget_.bind();
    glViewport(0, 0, width_, height_);
    glClearColor(0.06f, 0.06f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    Shader* shader = sceneContent_.mode() == engine::scene::MaterialLabContent::Mode::Parallax
        ? parallaxShader_
        : normalShader_;
    shader->use();
    shader->setMat4(
        "projection",
        glm::perspective(glm::radians(camera->Zoom), static_cast<float>(width_) / static_cast<float>(height_), 0.1f, 100.0f));
    shader->setMat4("view", camera->GetViewMatrix());
    shader->setMat4("model", sceneContent_.quadTransform().matrix());
    shader->setVec3("lightPos", sceneContent_.lightPosition());
    shader->setVec3("viewPos", camera->Position);
    shader->setFloat("heightScale", sceneContent_.heightScale());
    sceneContent_.render(engine::scene::SceneRenderMode::ForwardOpaque, *shader);

    engine::renderer::Framebuffer::bindDefault();

    context.registerTexture("viewport.final", viewportTarget_.textureId());
    context.addDebugView({"Material Lab", viewportTarget_.textureId()});
    context.setFinalOutputTexture(viewportTarget_.textureId());
}

void MaterialLabScenario::onResize(const int width, const int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    viewportTarget_.resize(width_, height_);
    selectionPass_.resize(width_, height_);
}

const std::vector<SceneNodeInfo>& MaterialLabScenario::sceneNodes() const {
    return sceneContent_.sceneNodes();
}

std::vector<InspectorEntry> MaterialLabScenario::inspectorData(const int nodeId) const {
    return sceneContent_.inspectorData(nodeId);
}

bool MaterialLabScenario::canEditTransform(const int nodeId) const {
    return sceneContent_.canEditTransform(nodeId);
}

bool MaterialLabScenario::getNodeTransform(const int nodeId, engine::scene::Transform& transform) const {
    return sceneContent_.getNodeTransform(nodeId, transform);
}

bool MaterialLabScenario::setNodeTransform(const int nodeId, const engine::scene::Transform& transform) {
    return sceneContent_.setNodeTransform(nodeId, transform);
}

void MaterialLabScenario::buildControls(ScenarioControlsBuilder& builder) const {
    builder.addChoice(
        "lab_mode",
        "Technique",
        sceneContent_.mode() == engine::scene::MaterialLabContent::Mode::Parallax ? 1 : 0,
        {"Normal Mapping", "Parallax Mapping"});
    if (sceneContent_.mode() == engine::scene::MaterialLabContent::Mode::Parallax) {
        builder.addSliderFloat("height_scale", "Height Scale", sceneContent_.heightScale(), 0.0f, 0.25f);
    }
}

void MaterialLabScenario::applyControlChange(const ScenarioControlChange& change) {
    if (change.id == "lab_mode") {
        sceneContent_.setMode(change.intValue == 1
            ? engine::scene::MaterialLabContent::Mode::Parallax
            : engine::scene::MaterialLabContent::Mode::Normal);
    } else if (change.id == "height_scale") {
        sceneContent_.setHeightScale(change.floatValue);
    }
}

}  // namespace engine::runtime
