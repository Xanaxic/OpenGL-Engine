#include "engine/runtime/shadow_scenario.h"

namespace engine::runtime {

const char* ShadowScenario::getName() const {
    return "Shadow Study";
}

void ShadowScenario::onAttach() {}
void ShadowScenario::onDetach() {}
void ShadowScenario::onUpdate(float) {}
void ShadowScenario::onRender(engine::renderer::RenderContext&) {}
void ShadowScenario::onResize(int, int) {}

}  // namespace engine::runtime
