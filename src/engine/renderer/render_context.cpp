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
    lightSpaceMatrix_ = glm::mat4(1.0f);
    finalOutputTexture_ = 0;
}

void RenderContext::endFrame() {
    camera_ = nullptr;
    assets_ = nullptr;
    sceneProbe_ = nullptr;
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

void RenderContext::setSceneProbe(SceneProbe* sceneProbe) {
    sceneProbe_ = sceneProbe;
}

SceneProbe* RenderContext::sceneProbe() const {
    return sceneProbe_;
}

void RenderContext::setEnvironmentState(engine::scene::EnvironmentState* environmentState) {
    environmentState_ = environmentState;
}

engine::scene::EnvironmentState* RenderContext::environmentState() const {
    return environmentState_;
}

void RenderContext::setLightSpaceMatrix(const glm::mat4& lightSpaceMatrix) {
    lightSpaceMatrix_ = lightSpaceMatrix;
}

const glm::mat4& RenderContext::lightSpaceMatrix() const {
    return lightSpaceMatrix_;
}

void RenderContext::setFinalOutputTexture(const unsigned int textureId) {
    finalOutputTexture_ = textureId;
}

unsigned int RenderContext::finalOutputTexture() const {
    return finalOutputTexture_;
}

}  // namespace engine::renderer
