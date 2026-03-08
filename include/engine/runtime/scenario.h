#pragma once

namespace engine::renderer {
class RenderContext;
}

namespace engine::runtime {

class IScenario {
public:
    virtual ~IScenario() = default;

    virtual const char* getName() const = 0;
    virtual void onAttach() = 0;
    virtual void onDetach() = 0;
    virtual void onUpdate(float deltaTime) = 0;
    virtual void onRender(engine::renderer::RenderContext& context) = 0;
    virtual void onResize(int width, int height) = 0;
};

}  // namespace engine::runtime
