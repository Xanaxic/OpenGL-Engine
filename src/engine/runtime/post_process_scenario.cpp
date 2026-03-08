#include "engine/runtime/post_process_scenario.h"

namespace engine::runtime {

const char* PostProcessScenario::getName() const {
    return "Post Process";
}

void PostProcessScenario::onAttach() {}
void PostProcessScenario::onDetach() {}
void PostProcessScenario::onUpdate(float) {}
void PostProcessScenario::onRender(engine::renderer::RenderContext&) {}
void PostProcessScenario::onResize(int, int) {}

}  // namespace engine::runtime
