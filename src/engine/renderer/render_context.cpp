#include "engine/renderer/render_context.h"

namespace engine::renderer {

void RenderContext::beginFrame(
    const int viewportWidth,
    const int viewportHeight,
    Camera* camera,
    engine::asset::AssetManager* assets) {
    viewportWidth_ = viewportWidth;
    viewportHeight_ = viewportHeight;
    camera_ = camera;
    assets_ = assets;
    textures_.clear();
    debugViews_.clear();
    cascadeLightMatrices_.clear();
    cascadeSplitDistances_.clear();
    cascadeShadowTexture_ = 0;
    pointShadowTexture_ = 0;
    pointLightPosition_ = glm::vec3(0.0f);
    pointShadowFarPlane_ = 25.0f;
    shadowMode_ = ShadowMode::None;
    finalOutputTexture_ = 0;
}

void RenderContext::endFrame() {
    camera_ = nullptr;
    assets_ = nullptr;
    sceneContent_ = nullptr;
    environmentState_ = nullptr;
}

void RenderContext::registerTexture(const std::string& slot, const unsigned int textureId) {
    textures_[slot] = textureId;
}

unsigned int RenderContext::texture(const std::string& slot) const {
    const auto found = textures_.find(slot);
    return found == textures_.end() ? 0 : found->second;
}

void RenderContext::addDebugView(const PassDebugView& view) {
    debugViews_.push_back(view);
}

const std::vector<PassDebugView>& RenderContext::debugViews() const {
    return debugViews_;
}

int RenderContext::viewportWidth() const {
    return viewportWidth_;
}

int RenderContext::viewportHeight() const {
    return viewportHeight_;
}

Camera* RenderContext::camera() const {
    return camera_;
}

engine::asset::AssetManager* RenderContext::assets() const {
    return assets_;
}

void RenderContext::setSceneContent(engine::scene::ISceneContent* sceneContent) {
    sceneContent_ = sceneContent;
}

engine::scene::ISceneContent* RenderContext::sceneContent() const {
    return sceneContent_;
}

void RenderContext::setEnvironmentState(engine::scene::EnvironmentState* environmentState) {
    environmentState_ = environmentState;
}

engine::scene::EnvironmentState* RenderContext::environmentState() const {
    return environmentState_;
}

void RenderContext::setCascadeShadowData(
    const unsigned int textureId,
    std::vector<glm::mat4> lightMatrices,
    std::vector<float> splitDistances) {
    cascadeShadowTexture_ = textureId;
    cascadeLightMatrices_ = std::move(lightMatrices);
    cascadeSplitDistances_ = std::move(splitDistances);
}

unsigned int RenderContext::cascadeShadowTexture() const {
    return cascadeShadowTexture_;
}

const std::vector<glm::mat4>& RenderContext::cascadeLightMatrices() const {
    return cascadeLightMatrices_;
}

const std::vector<float>& RenderContext::cascadeSplitDistances() const {
    return cascadeSplitDistances_;
}

void RenderContext::setPointShadowData(const unsigned int textureId, const glm::vec3& lightPosition, const float farPlane) {
    pointShadowTexture_ = textureId;
    pointLightPosition_ = lightPosition;
    pointShadowFarPlane_ = farPlane;
}

unsigned int RenderContext::pointShadowTexture() const {
    return pointShadowTexture_;
}

const glm::vec3& RenderContext::pointLightPosition() const {
    return pointLightPosition_;
}

float RenderContext::pointShadowFarPlane() const {
    return pointShadowFarPlane_;
}

void RenderContext::setShadowMode(const ShadowMode mode) {
    shadowMode_ = mode;
}

ShadowMode RenderContext::shadowMode() const {
    return shadowMode_;
}

void RenderContext::setFinalOutputTexture(const unsigned int textureId) {
    finalOutputTexture_ = textureId;
}

unsigned int RenderContext::finalOutputTexture() const {
    return finalOutputTexture_;
}

}  // namespace engine::renderer
