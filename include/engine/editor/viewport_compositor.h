#pragma once

#include "engine/editor/editor_types.h"
#include "engine/renderer/render_target.h"

class Shader;

namespace engine::renderer {
class RenderContext;
}

namespace engine::editor {

class ViewportCompositor {
public:
    void compose(engine::renderer::RenderContext& renderContext, const GridSettings& settings);
    void shutdown();

    unsigned int textureId() const;

private:
    void ensureInitialized(engine::renderer::RenderContext& renderContext);

    engine::renderer::RenderTarget target_;
    Shader* shader_ = nullptr;
    unsigned int fallbackTexture_ = 0;
};

}  // namespace engine::editor
