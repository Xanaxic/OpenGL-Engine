#include "engine/editor/viewport_compositor.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/primitives.h"
#include "engine/renderer/render_context.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace engine::editor {

void ViewportCompositor::compose(engine::renderer::RenderContext& renderContext, const GridSettings& settings) {
    ensureInitialized(renderContext);

    const int viewportWidth = renderContext.viewportWidth() > 0 ? renderContext.viewportWidth() : 1;
    const int viewportHeight = renderContext.viewportHeight() > 0 ? renderContext.viewportHeight() : 1;

    if (target_.textureId() == 0) {
        target_.initialize(viewportWidth, viewportHeight, "EditorViewportComposite");
    } else {
        target_.resize(viewportWidth, viewportHeight);
    }

    Camera* camera = renderContext.camera();
    const glm::mat4 view = camera != nullptr ? camera->GetViewMatrix() : glm::mat4(1.0f);
    const glm::mat4 projection = camera != nullptr
        ? glm::perspective(glm::radians(camera->Zoom), static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight), 0.1f, 200.0f)
        : glm::mat4(1.0f);
    const glm::mat4 inverseView = glm::inverse(view);
    const glm::mat4 inverseProjection = glm::inverse(projection);
    const glm::vec3 cameraPosition = camera != nullptr ? camera->Position : glm::vec3(0.0f, 1.0f, 0.0f);

    target_.bind();
    glViewport(0, 0, viewportWidth, viewportHeight);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.03f, 0.04f, 0.05f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    shader_->use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, renderContext.finalOutputTexture() != 0 ? renderContext.finalOutputTexture() : fallbackTexture_);
    shader_->setInt("uSceneTexture", 0);
    shader_->setBool("uEnableGrid", settings.enabled);
    shader_->setMat4("uInverseView", inverseView);
    shader_->setMat4("uInverseProjection", inverseProjection);
    shader_->setVec3("uCameraPosition", cameraPosition);
    shader_->setFloat("uMinorSpacing", settings.minorSpacing);
    shader_->setFloat("uMajorSpacing", settings.majorSpacing);
    shader_->setFloat("uLineOpacity", settings.lineOpacity);
    shader_->setFloat("uFadeDistance", settings.fadeDistance);
    engine::renderer::Primitives::renderQuad();

    glEnable(GL_DEPTH_TEST);
    engine::renderer::Framebuffer::bindDefault();
}

void ViewportCompositor::shutdown() {
    target_.shutdown();

    if (fallbackTexture_ != 0) {
        glDeleteTextures(1, &fallbackTexture_);
        fallbackTexture_ = 0;
    }
}

unsigned int ViewportCompositor::textureId() const {
    return target_.textureId();
}

void ViewportCompositor::ensureInitialized(engine::renderer::RenderContext& renderContext) {
    if (shader_ == nullptr) {
        shader_ = &renderContext.assets()->loadShader(
            "editor.viewport_composite",
            {
                engine::core::Paths::shader("passes/fullscreen_quad.vert"),
                engine::core::Paths::shader("editor/viewport_composite.frag"),
                {},
            });
    }

    if (fallbackTexture_ == 0) {
        glGenTextures(1, &fallbackTexture_);
        glBindTexture(GL_TEXTURE_2D, fallbackTexture_);
        const unsigned char pixel[] = {12, 14, 18, 255};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
}

}  // namespace engine::editor
