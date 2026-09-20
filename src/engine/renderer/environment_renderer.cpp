#include "engine/renderer/environment_renderer.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/scene/environment_state.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>

namespace engine::renderer {

EnvironmentRenderer::EnvironmentRenderer(engine::asset::AssetManager& assetManager)
    : assetManager_(assetManager) {}

void EnvironmentRenderer::initialize(const int width, const int height) {
    target_.initialize(width, height, "EnvironmentBackground");
    initialized_ = true;
}

void EnvironmentRenderer::resize(const int width, const int height) {
    target_.resize(width, height);
}

void EnvironmentRenderer::render(const Camera& camera, const engine::scene::EnvironmentState& environmentState) {
    if (!initialized_) {
        return;
    }

    ensureResourcesLoaded();

    const GLboolean cullFaceEnabled = glIsEnabled(GL_CULL_FACE);
    if (cullFaceEnabled == GL_TRUE) {
        glDisable(GL_CULL_FACE);
    }

    target_.bind();
    glViewport(0, 0, target_.width(), target_.height());
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);

    const glm::mat4 projection = glm::perspective(
        glm::radians(camera.Zoom),
        static_cast<float>(target_.width()) / static_cast<float>(target_.height()),
        0.1f,
        250.0f);
    const glm::mat4 view = glm::mat4(glm::mat3(camera.GetViewMatrix()));

    shader_->use();
    shader_->setMat4("uProjection", projection);
    shader_->setMat4("uView", view);
    shader_->setFloat("uBlendFactor", environmentState.skyboxBlendFactor);

    activeCubemapId_ = cubemaps_[environmentState.currentSkyboxIndex]->id;
    nextCubemapId_ = cubemaps_[environmentState.nextSkyboxIndex]->id;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemaps_[environmentState.currentSkyboxIndex]->id);
    shader_->setInt("uSkyboxA", 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemaps_[environmentState.nextSkyboxIndex]->id);
    shader_->setInt("uSkyboxB", 1);

    Primitives::renderCube();

    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    if (cullFaceEnabled == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    }
    Framebuffer::bindDefault();
}

void EnvironmentRenderer::shutdown() {
    target_.shutdown();
}

unsigned int EnvironmentRenderer::textureId() const {
    return target_.textureId();
}

unsigned int EnvironmentRenderer::currentCubemapId() const {
    return activeCubemapId_;
}

void EnvironmentRenderer::ensureResourcesLoaded() {
    if (shader_ != nullptr) {
        return;
    }

    shader_ = &assetManager_.loadShader(
        "environment.skybox",
        {
            engine::core::Paths::shader("environment/skybox.vert"),
            engine::core::Paths::shader("environment/skybox.frag"),
            {},
        });

    constexpr std::array<const char*, 6> phases = {"5am", "8am", "12pm", "15pm", "18pm", "12am"};
    cubemaps_.reserve(phases.size());
    for (const char* phase : phases) {
        std::vector<std::filesystem::path> faces;
        faces.reserve(6);
        for (int faceIndex = 0; faceIndex < 6; ++faceIndex) {
            faces.push_back(engine::core::Paths::cubemapFace(phase, faceIndex));
        }
        cubemaps_.push_back(&assetManager_.loadCubemap(std::string("skybox.") + phase, faces));
    }
}

}  // namespace engine::renderer
