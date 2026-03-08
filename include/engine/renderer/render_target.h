#pragma once

#include "engine/renderer/framebuffer.h"

#include <string>

namespace engine::renderer {

class RenderTarget {
public:
    RenderTarget() = default;
    ~RenderTarget();

    RenderTarget(const RenderTarget&) = delete;
    RenderTarget& operator=(const RenderTarget&) = delete;

    void initialize(int width, int height, const std::string& label);
    void resize(int width, int height);
    void shutdown();

    void bind() const;
    unsigned int textureId() const;
    int width() const;
    int height() const;
    const std::string& label() const;

private:
    void rebuild();

    Framebuffer framebuffer_;
    unsigned int colorAttachment_ = 0;
    unsigned int depthStencilAttachment_ = 0;
    int width_ = 0;
    int height_ = 0;
    std::string label_;
};

}  // namespace engine::renderer
