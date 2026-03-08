#include "engine/renderer/passes/selection_pass.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/framebuffer.h"
#include "engine/renderer/render_context.h"
#include "engine/scene/scene_content.h"

#include "camera.h"
#include "shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

namespace engine::renderer {

const char* SelectionPass::getName() const {
    return "SelectionPass";
}

void SelectionPass::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void SelectionPass::resize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void SelectionPass::execute(RenderContext& context) {
    if (shader_ == nullptr) {
        shader_ = &context.assets()->loadShader(
            "pass.selection",
            {
                engine::core::Paths::shader("passes/selection.vert"),
                engine::core::Paths::shader("passes/selection.frag"),
                {},
            });
    }

    auto* sceneContent = context.sceneContent();
    auto* camera = context.camera();
    if (sceneContent == nullptr || camera == nullptr) {
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    constexpr GLint clearValue[4] = {0, 0, 0, 0};
    glClearBufferiv(GL_COLOR, 0, clearValue);
    glClear(GL_DEPTH_BUFFER_BIT);

    const glm::mat4 projection = glm::perspective(
        glm::radians(camera->Zoom),
        static_cast<float>(width_) / static_cast<float>(height_),
        0.1f,
        120.0f);

    shader_->use();
    shader_->setMat4("uProjection", projection);
    shader_->setMat4("uView", camera->GetViewMatrix());
    sceneContent->render(engine::scene::SceneRenderMode::Selection, *shader_);

    Framebuffer::bindDefault();

    context.registerTexture("selection.object_id", objectIdTexture_);
    context.setSelectionReadback(framebuffer_, objectIdTexture_, width_, height_);
}

const PassIODeclaration& SelectionPass::getIODeclaration() const {
    return io_;
}

const std::vector<PassDebugView>& SelectionPass::getDebugViews() const {
    return debugViews_;
}

void SelectionPass::shutdown() {
    if (objectIdTexture_ != 0) {
        glDeleteTextures(1, &objectIdTexture_);
        objectIdTexture_ = 0;
    }
    if (depthRenderbuffer_ != 0) {
        glDeleteRenderbuffers(1, &depthRenderbuffer_);
        depthRenderbuffer_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
}

void SelectionPass::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);

    glGenTextures(1, &objectIdTexture_);
    glBindTexture(GL_TEXTURE_2D, objectIdTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, width_, height_, 0, GL_RED_INTEGER, GL_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, objectIdTexture_, 0);

    constexpr unsigned int attachments[] = {GL_COLOR_ATTACHMENT0};
    glDrawBuffers(1, attachments);

    glGenRenderbuffers(1, &depthRenderbuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRenderbuffer_);

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
