#pragma once

#include <glad/glad.h>

namespace engine::renderer {

class Framebuffer {
public:
    Framebuffer();
    ~Framebuffer();

    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    void bind() const;
    static void bindDefault();
    unsigned int id() const;

private:
    unsigned int id_ = 0;
};

}  // namespace engine::renderer
