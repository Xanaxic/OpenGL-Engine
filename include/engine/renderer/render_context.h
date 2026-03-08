#pragma once

#include "engine/renderer/render_pass.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <string>
#include <unordered_map>
#include <vector>

class Camera;

namespace engine::asset {
class AssetManager;
}

namespace engine::scene {
class EnvironmentState;
class ISceneContent;
}

namespace engine::renderer {

enum class ShadowMode {
    None,
    Cascade,
    Point,
};

class RenderContext {
public:
    void beginFrame(int viewportWidth, int viewportHeight, Camera* camera, engine::asset::AssetManager* assets);
    void endFrame();

    void registerTexture(const std::string& slot, unsigned int textureId);
    unsigned int texture(const std::string& slot) const;

    void addDebugView(const PassDebugView& view);
    const std::vector<PassDebugView>& debugViews() const;

    int viewportWidth() const;
    int viewportHeight() const;
    Camera* camera() const;
    engine::asset::AssetManager* assets() const;
    void setSceneContent(engine::scene::ISceneContent* sceneContent);
    engine::scene::ISceneContent* sceneContent() const;
    void setEnvironmentState(engine::scene::EnvironmentState* environmentState);
    engine::scene::EnvironmentState* environmentState() const;

    void setCascadeShadowData(
        unsigned int textureId,
        std::vector<glm::mat4> lightMatrices,
        std::vector<float> splitDistances);
    unsigned int cascadeShadowTexture() const;
    const std::vector<glm::mat4>& cascadeLightMatrices() const;
    const std::vector<float>& cascadeSplitDistances() const;

    void setPointShadowData(unsigned int textureId, const glm::vec3& lightPosition, float farPlane);
    unsigned int pointShadowTexture() const;
    const glm::vec3& pointLightPosition() const;
    float pointShadowFarPlane() const;

    void setShadowMode(ShadowMode mode);
    ShadowMode shadowMode() const;

    void setSelectionReadback(unsigned int framebufferId, unsigned int textureId, int width, int height);
    unsigned int selectionObjectIdTexture() const;
    int readSelectionObjectId(int pixelX, int pixelY) const;

    void setFinalOutputTexture(unsigned int textureId);
    unsigned int finalOutputTexture() const;

private:
    int viewportWidth_ = 1;
    int viewportHeight_ = 1;
    Camera* camera_ = nullptr;
    engine::asset::AssetManager* assets_ = nullptr;
    engine::scene::ISceneContent* sceneContent_ = nullptr;
    engine::scene::EnvironmentState* environmentState_ = nullptr;
    std::unordered_map<std::string, unsigned int> textures_;
    std::vector<PassDebugView> debugViews_;
    std::vector<glm::mat4> cascadeLightMatrices_;
    std::vector<float> cascadeSplitDistances_;
    unsigned int cascadeShadowTexture_ = 0;
    unsigned int pointShadowTexture_ = 0;
    glm::vec3 pointLightPosition_{0.0f, 0.0f, 0.0f};
    float pointShadowFarPlane_ = 25.0f;
    ShadowMode shadowMode_ = ShadowMode::None;
    unsigned int selectionFramebuffer_ = 0;
    unsigned int selectionObjectIdTexture_ = 0;
    int selectionWidth_ = 0;
    int selectionHeight_ = 0;
    unsigned int finalOutputTexture_ = 0;
};

}  // namespace engine::renderer
