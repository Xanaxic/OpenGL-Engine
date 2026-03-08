#include "engine/renderer/hdr_scene_buffer.h"

#include "engine/renderer/framebuffer.h"

#include <glad/glad.h>

namespace engine::renderer {

HdrSceneBuffer::~HdrSceneBuffer() {
    shutdown();
}

void HdrSceneBuffer::initialize(const int width, const int height) {
    width_ = width;
    height_ = height;
    rebuild();
}

void HdrSceneBuffer::resize(const int width, const int height) {
    if (width <= 0 || height <= 0 || (width == width_ && height == height_)) {
        return;
    }

    width_ = width;
    height_ = height;
    rebuild();
}

void HdrSceneBuffer::shutdown() {
    if (colorTexture_ != 0) {
        glDeleteTextures(1, &colorTexture_);
        colorTexture_ = 0;
    }
    if (brightnessTexture_ != 0) {
        glDeleteTextures(1, &brightnessTexture_);
        brightnessTexture_ = 0;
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

void HdrSceneBuffer::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
}

unsigned int HdrSceneBuffer::sceneColorTexture() const {
    return colorTexture_;
}

unsigned int HdrSceneBuffer::brightnessTexture() const {
    return brightnessTexture_;
}

void HdrSceneBuffer::rebuild() {
    shutdown();

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);

    glGenTextures(1, &colorTexture_);
    glBindTexture(GL_TEXTURE_2D, colorTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture_, 0);

    glGenTextures(1, &brightnessTexture_);
    glBindTexture(GL_TEXTURE_2D, brightnessTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width_, height_, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, brightnessTexture_, 0);

    const unsigned int attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, attachments);

    glGenRenderbuffers(1, &depthRenderbuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRenderbuffer_);

    Framebuffer::bindDefault();
}

}  // namespace engine::renderer
