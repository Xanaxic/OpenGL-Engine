#include "engine/renderer/render_target.h"

#include "engine/core/logger.h"

#include <glad/glad.h>

namespace engine::renderer {

RenderTarget::~RenderTarget() {
    shutdown();
}

void RenderTarget::initialize(const int width, const int height, const std::string& label) {
    width_ = width;
    height_ = height;
    label_ = label;
    rebuild();
}

void RenderTarget::resize(const int width, const int height) {
    if (width <= 0 || height <= 0 || (width == width_ && height == height_)) {
        return;
    }

    width_ = width;
    height_ = height;
    rebuild();
}

void RenderTarget::shutdown() {
    if (colorAttachment_ != 0) {
        glDeleteTextures(1, &colorAttachment_);
        colorAttachment_ = 0;
    }

    if (depthStencilAttachment_ != 0) {
        glDeleteRenderbuffers(1, &depthStencilAttachment_);
        depthStencilAttachment_ = 0;
    }
}

void RenderTarget::bind() const {
    framebuffer_.bind();
}

unsigned int RenderTarget::textureId() const {
    return colorAttachment_;
}

int RenderTarget::width() const {
    return width_;
}

int RenderTarget::height() const {
    return height_;
}

const std::string& RenderTarget::label() const {
    return label_;
}

void RenderTarget::rebuild() {
    shutdown();

    framebuffer_.bind();

    glGenTextures(1, &colorAttachment_);
    glBindTexture(GL_TEXTURE_2D, colorAttachment_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorAttachment_, 0);

    glGenRenderbuffers(1, &depthStencilAttachment_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthStencilAttachment_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencilAttachment_);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        engine::core::Logger::error("Framebuffer incomplete for render target: " + label_);
    }

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
