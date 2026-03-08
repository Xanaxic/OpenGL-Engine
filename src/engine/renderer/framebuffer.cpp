#include "engine/renderer/framebuffer.h"

namespace engine::renderer {

Framebuffer::Framebuffer() {
    glGenFramebuffers(1, &id_);
}

Framebuffer::~Framebuffer() {
    if (id_ != 0) {
        glDeleteFramebuffers(1, &id_);
    }
}

void Framebuffer::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, id_);
}

void Framebuffer::bindDefault() {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

unsigned int Framebuffer::id() const {
    return id_;
}

}  // namespace engine::renderer
