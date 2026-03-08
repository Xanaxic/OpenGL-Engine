#pragma once

#include "engine/renderer/render_target.h"

#include <vector>

class Camera;
class Shader;

namespace engine::asset {
class AssetManager;
struct CubemapTexture;
}

namespace engine::scene {
class EnvironmentState;
}

namespace engine::renderer {

class EnvironmentRenderer {
public:
    explicit EnvironmentRenderer(engine::asset::AssetManager& assetManager);

    void initialize(int width, int height);
    void resize(int width, int height);
    void render(const Camera& camera, const engine::scene::EnvironmentState& environmentState);
    void shutdown();

    unsigned int textureId() const;

private:
    void ensureResourcesLoaded();

    engine::asset::AssetManager& assetManager_;
    RenderTarget target_;
    Shader* shader_ = nullptr;
    std::vector<engine::asset::CubemapTexture*> cubemaps_;
    bool initialized_ = false;
};

}  // namespace engine::renderer
