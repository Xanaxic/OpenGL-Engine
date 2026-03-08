#include "engine/renderer/passes/point_shadow_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/scene_content.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <array>

namespace engine::renderer {

const char* PointShadowPass::getName() const {
    return "PointShadowPass";
}

void PointShadowPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
    previewTarget_.initialize(512, 512, "PointShadowPreview");
}

void PointShadowPass::resize(int, int) {
    previewTarget_.resize(512, 512);
}

void PointShadowPass::execute(RenderContext& context) {
    auto* sceneContent = context.sceneContent();
    auto* camera = context.camera();
    if (sceneContent == nullptr || camera == nullptr) {
        return;
    }

    if (depthShader_ == nullptr) {
        depthShader_ = &context.assets()->loadShader(
            "pass.shadow.point_depth",
            {
                engine::core::Paths::shader("passes/point_shadow_depth.vert"),
                engine::core::Paths::shader("passes/point_shadow_depth.frag"),
                engine::core::Paths::shader("passes/point_shadow_depth.geom"),
            });
        previewShader_ = &context.assets()->loadShader(
            "pass.shadow.point_preview",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("passes/point_shadow_preview.frag"),
                {},
            });
    }

    lightPosition_ = camera->Position + glm::vec3(0.0f, 2.8f, 0.0f);

    const glm::mat4 shadowProjection = glm::perspective(glm::radians(90.0f), 1.0f, 0.5f, farPlane_);
    const std::array<glm::mat4, 6> shadowMatrices = {
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)),
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)),
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        shadowProjection * glm::lookAt(lightPosition_, lightPosition_ + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
    };

    glViewport(0, 0, width_, height_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glCullFace(GL_FRONT);

    depthShader_->use();
    for (int index = 0; index < 6; ++index) {
        depthShader_->setMat4("uShadowMatrices[" + std::to_string(index) + "]", shadowMatrices[index]);
    }
    depthShader_->setVec3("uLightPos", lightPosition_);
    depthShader_->setFloat("uFarPlane", farPlane_);
    sceneContent->render(engine::scene::SceneRenderMode::PointShadow, *depthShader_);

    glCullFace(GL_BACK);
    Framebuffer::bindDefault();

    renderPreview();

    context.registerTexture("shadow.point", depthCubemap_);
    context.registerTexture("shadow.point.preview", previewTarget_.textureId());
    context.setPointShadowData(depthCubemap_, lightPosition_, farPlane_);
    context.setShadowMode(ShadowMode::Point);
    debugViews_[0].textureId = previewTarget_.textureId();
    context.addDebugView(debugViews_[0]);
}

const PassIODeclaration& PointShadowPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& PointShadowPass::getDebugViews() const {
    return debugViews_;
}

void PointShadowPass::shutdown() {
    previewTarget_.shutdown();
    if (depthCubemap_ != 0) {
        glDeleteTextures(1, &depthCubemap_);
        depthCubemap_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
}

void PointShadowPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glGenTextures(1, &depthCubemap_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, depthCubemap_);
    for (int face = 0; face < 6; ++face) {
        glTexImage2D(
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            0,
            GL_DEPTH_COMPONENT24,
            width_,
            height_,
            0,
            GL_DEPTH_COMPONENT,
            GL_FLOAT,
            nullptr);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depthCubemap_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    Framebuffer::bindDefault();
}

void PointShadowPass::renderPreview() {
    previewTarget_.bind();
    glViewport(0, 0, previewTarget_.width(), previewTarget_.height());
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    previewShader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, depthCubemap_);
    previewShader_->setInt("uDepthCubemap", 0);
    previewShader_->setFloat("uFarPlane", farPlane_);
    Primitives::renderQuad();

    glEnable(GL_DEPTH_TEST);
    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
