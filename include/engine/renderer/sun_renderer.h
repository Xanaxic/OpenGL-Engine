#pragma once

#include "engine/renderer/render_target.h"

#include <glm/glm.hpp>

class Camera;
class Shader;

namespace engine::scene {
class EnvironmentState;
}

namespace engine::renderer {

class SunRenderer {
public:
    SunRenderer() = default;

    void initialize(int width, int height);
    void resize(int width, int height);
    void render(const Camera& camera, const engine::scene::EnvironmentState& environmentState);
    void shutdown();

    unsigned int textureId() const;

private:
    RenderTarget target_;
    Shader* shader_ = nullptr;
    bool initialized_ = false;
};

}  // namespace engine::renderer
