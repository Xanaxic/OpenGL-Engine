#include "engine/runtime/scenario.h"

namespace engine::runtime {

void ScenarioControlsBuilder::addToggle(std::string id, std::string label, const bool value) {
    controls_.push_back({
        std::move(id),
        std::move(label),
        ScenarioControlType::Toggle,
        value,
        0.0f,
        0.0f,
        1.0f,
        0,
        {},
    });
}

void ScenarioControlsBuilder::addSliderFloat(
    std::string id,
    std::string label,
    const float value,
    const float minValue,
    const float maxValue) {
    controls_.push_back({
        std::move(id),
        std::move(label),
        ScenarioControlType::SliderFloat,
        false,
        value,
        minValue,
        maxValue,
        0,
        {},
    });
}

void ScenarioControlsBuilder::addChoice(
    std::string id,
    std::string label,
    const int selectedIndex,
    std::vector<std::string> options) {
    controls_.push_back({
        std::move(id),
        std::move(label),
        ScenarioControlType::Choice,
        false,
        0.0f,
        0.0f,
        0.0f,
        selectedIndex,
        std::move(options),
    });
}

const std::vector<ScenarioControlSpec>& ScenarioControlsBuilder::controls() const {
    return controls_;
}

}  // namespace engine::runtime
