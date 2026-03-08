#pragma once

#include "engine/renderer/render_pass.h"

#include <glm/mat4x4.hpp>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class Camera;

namespace engine::asset {
class AssetManager;
}

namespace engine::renderer {
class SceneProbe;
}

namespace engine::scene {
class EnvironmentState;
}

namespace engine::renderer {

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
    void setSceneProbe(SceneProbe* sceneProbe);
    SceneProbe* sceneProbe() const;
    void setEnvironmentState(engine::scene::EnvironmentState* environmentState);
    engine::scene::EnvironmentState* environmentState() const;
    void setLightSpaceMatrix(const glm::mat4& lightSpaceMatrix);
    const glm::mat4& lightSpaceMatrix() const;

    void setFinalOutputTexture(unsigned int textureId);
    unsigned int finalOutputTexture() const;

private:
    int viewportWidth_ = 1;
    int viewportHeight_ = 1;
    Camera* camera_ = nullptr;
    engine::asset::AssetManager* assets_ = nullptr;
    SceneProbe* sceneProbe_ = nullptr;
    engine::scene::EnvironmentState* environmentState_ = nullptr;
    std::unordered_map<std::string, unsigned int> textures_;
    std::vector<PassDebugView> debugViews_;
    glm::mat4 lightSpaceMatrix_{1.0f};
    unsigned int finalOutputTexture_ = 0;
};

}  // namespace engine::renderer
