#include "engine/renderer/sun_renderer.h"

#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/scene/environment_state.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace engine::renderer {

void SunRenderer::initialize(const int width, const int height) {
    target_.initialize(width, height, "SunOverlay");
    initialized_ = true;
}

void SunRenderer::resize(const int width, const int height) {
    target_.resize(width, height);
}

void SunRenderer::render(const Camera& camera, const engine::scene::EnvironmentState& environmentState) {
    if (!initialized_) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = new Shader(
            engine::core::Paths::shader("passes/fullscreen_quad.vert").string().c_str(),
            engine::core::Paths::shader("environment/sun_overlay.frag").string().c_str());
    }

    const glm::mat4 projection = glm::perspective(
        glm::radians(camera.Zoom),
        static_cast<float>(target_.width()) / static_cast<float>(target_.height()),
        0.1f,
        250.0f);
    const glm::mat4 view = camera.GetViewMatrix();
    const glm::vec3 sunPosition = environmentState.sunDirection * 60.0f;
    const glm::vec4 clipPosition = projection * view * glm::vec4(sunPosition, 1.0f);

    glm::vec2 screenPosition(2.0f, 2.0f);
    float visibility = 0.0f;
    if (clipPosition.w > 0.0f) {
        screenPosition = glm::vec2(clipPosition) / clipPosition.w * 0.5f + 0.5f;
        visibility = glm::clamp(environmentState.sunDirection.y * 0.85f + 0.15f, 0.0f, 1.0f);
    }

    target_.bind();
    glViewport(0, 0, target_.width(), target_.height());
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);

    shader_->use();
    shader_->setVec2("uSunScreenPos", screenPosition);
    shader_->setVec3("uSunColor", environmentState.sunColor);
    shader_->setFloat("uVisibility", visibility);
    shader_->setFloat("uRadius", 0.075f);

    Primitives::renderQuad();

    glEnable(GL_DEPTH_TEST);
    Framebuffer::bindDefault();
}

void SunRenderer::shutdown() {
    target_.shutdown();
    delete shader_;
    shader_ = nullptr;
}

unsigned int SunRenderer::textureId() const {
    return target_.textureId();
}

}  // namespace engine::renderer
