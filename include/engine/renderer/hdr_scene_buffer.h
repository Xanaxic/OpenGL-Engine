#pragma once

namespace engine::renderer {

class HdrSceneBuffer {
public:
    ~HdrSceneBuffer();

    void initialize(int width, int height);
    void resize(int width, int height);
    void shutdown();
    void bind() const;

    unsigned int sceneColorTexture() const;
    unsigned int brightnessTexture() const;

private:
    void rebuild();

    unsigned int framebuffer_ = 0;
    unsigned int colorTexture_ = 0;
    unsigned int brightnessTexture_ = 0;
    unsigned int depthRenderbuffer_ = 0;
    int width_ = 1;
    int height_ = 1;
};

}  // namespace engine::renderer
