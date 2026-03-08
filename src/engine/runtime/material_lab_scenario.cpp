#include "engine/runtime/material_lab_scenario.h"

namespace engine::runtime {

const char* MaterialLabScenario::getName() const {
    return "Material Lab";
}

void MaterialLabScenario::onAttach() {}
void MaterialLabScenario::onDetach() {}
void MaterialLabScenario::onUpdate(float) {}
void MaterialLabScenario::onRender(engine::renderer::RenderContext&) {}
void MaterialLabScenario::onResize(int, int) {}

}  // namespace engine::runtime
