#include "engine/renderer/passes/cascade_shadow_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/environment_state.h"
#include "engine/scene/scene_content.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <limits>
#include <vector>

namespace engine::renderer {

namespace {

std::vector<glm::vec4> getFrustumCornersWorldSpace(const glm::mat4& projection, const glm::mat4& view) {
    const glm::mat4 inverse = glm::inverse(projection * view);
    std::vector<glm::vec4> corners;
    corners.reserve(8);

    for (int x = 0; x < 2; ++x) {
        for (int y = 0; y < 2; ++y) {
            for (int z = 0; z < 2; ++z) {
                const glm::vec4 point = inverse * glm::vec4(
                    2.0f * static_cast<float>(x) - 1.0f,
                    2.0f * static_cast<float>(y) - 1.0f,
                    2.0f * static_cast<float>(z) - 1.0f,
                    1.0f);
                corners.push_back(point / point.w);
            }
        }
    }

    return corners;
}

glm::mat4 buildCascadeMatrix(
    const Camera& camera,
    const glm::vec3& sunDirectionToLight,
    const float aspectRatio,
    const float cascadeFar,
    const float cascadeNear) {
    const glm::mat4 projection = glm::perspective(
        glm::radians(camera.Zoom),
        aspectRatio,
        cascadeNear,
        cascadeFar);
    const std::vector<glm::vec4> corners = getFrustumCornersWorldSpace(projection, camera.GetViewMatrix());

    glm::vec3 center(0.0f);
    for (const glm::vec4& corner : corners) {
        center += glm::vec3(corner);
    }
    center /= static_cast<float>(corners.size());

    const glm::vec3 lightDirection = glm::normalize(sunDirectionToLight);
    const glm::vec3 up =
        std::abs(glm::dot(lightDirection, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.98f
            ? glm::vec3(0.0f, 0.0f, 1.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::mat4 lightView = glm::lookAt(center + lightDirection, center, up);

    float minX = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    float minZ = std::numeric_limits<float>::max();
    float maxZ = std::numeric_limits<float>::lowest();

    for (const glm::vec4& corner : corners) {
        const glm::vec4 transformed = lightView * corner;
        minX = std::min(minX, transformed.x);
        maxX = std::max(maxX, transformed.x);
        minY = std::min(minY, transformed.y);
        maxY = std::max(maxY, transformed.y);
        minZ = std::min(minZ, transformed.z);
        maxZ = std::max(maxZ, transformed.z);
    }

    constexpr float zMultiplier = 10.0f;
    minZ = minZ < 0.0f ? minZ * zMultiplier : minZ / zMultiplier;
    maxZ = maxZ < 0.0f ? maxZ / zMultiplier : maxZ * zMultiplier;

    const glm::mat4 lightProjection = glm::ortho(minX, maxX, minY, maxY, minZ, maxZ);
    return lightProjection * lightView;
}

}  // namespace

const char* CascadeShadowPass::getName() const {
    return "CascadeShadowPass";
}

void CascadeShadowPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void CascadeShadowPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void CascadeShadowPass::execute(RenderContext& context) {
    auto* sceneContent = context.sceneContent();
    auto* environmentState = context.environmentState();
    auto* camera = context.camera();
    if (sceneContent == nullptr || environmentState == nullptr || camera == nullptr) {
        return;
    }

    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.shadow.cascade",
            {
                engine::core::Paths::shader("passes/shadow_depth.vert"),
                engine::core::Paths::shader("passes/shadow_depth.frag"),
                {},
            });
    }

    const std::vector<float> splitDistances = {12.0f, 26.0f, 48.0f, 92.0f};
    std::vector<glm::mat4> lightMatrices;
    lightMatrices.reserve(splitDistances.size());
    const float aspectRatio = static_cast<float>(context.viewportWidth()) / static_cast<float>(context.viewportHeight());

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glCullFace(GL_FRONT);

    float cascadeNear = 0.1f;
    for (int cascadeIndex = 0; cascadeIndex < kCascadeCount; ++cascadeIndex) {
        const float cascadeFar = splitDistances[cascadeIndex];
        const glm::mat4 lightSpaceMatrix =
            buildCascadeMatrix(*camera, environmentState->sunDirection, aspectRatio, cascadeFar, cascadeNear);
        lightMatrices.push_back(lightSpaceMatrix);

        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTextures_[cascadeIndex], 0);
        glClear(GL_DEPTH_BUFFER_BIT);

        shader_->use();
        shader_->setMat4("uLightSpaceMatrix", lightSpaceMatrix);
        sceneContent->render(engine::scene::SceneRenderMode::DirectionalShadow, *shader_);

        cascadeNear = cascadeFar;
        debugViews_[cascadeIndex].textureId = depthTextures_[cascadeIndex];
        context.addDebugView(debugViews_[cascadeIndex]);
        context.registerTexture("shadow.cascade" + std::to_string(cascadeIndex), depthTextures_[cascadeIndex]);
    }

    glCullFace(GL_BACK);
    Framebuffer::bindDefault();

    context.setCascadeShadowData(depthTextures_[0], lightMatrices, splitDistances);
    context.setShadowMode(ShadowMode::Cascade);
}

const PassIODeclaration& CascadeShadowPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& CascadeShadowPass::getDebugViews() const {
    return debugViews_;
}

void CascadeShadowPass::shutdown() {
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
    glDeleteTextures(kCascadeCount, depthTextures_.data());
    depthTextures_.fill(0);
}

void CascadeShadowPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glGenTextures(kCascadeCount, depthTextures_.data());

    for (unsigned int& texture : depthTextures_) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width_, height_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
