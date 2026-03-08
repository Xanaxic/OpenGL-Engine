#pragma once

#include "engine/runtime/scenario.h"

namespace engine::runtime {

class PostProcessScenario : public IScenario {
public:
    const char* getName() const override;
    void onAttach() override;
    void onDetach() override;
    void onUpdate(float deltaTime) override;
    void onRender(engine::renderer::RenderContext& context) override;
    void onResize(int width, int height) override;
};

}  // namespace engine::runtime
