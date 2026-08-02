#include "engine/runtime/scenario_registry.h"

#include "engine/runtime/scenario.h"

namespace engine::runtime {

void ScenarioRegistry::add(std::unique_ptr<IScenario> scenario) {
    scenarios_.push_back(std::move(scenario));
}

void ScenarioRegistry::initialize() {
    if (scenarios_.empty()) {
        return;
    }

    // Default to the FFT Ocean plan scenario while the ocean pipeline is
    // being developed, so the compute shader runs on startup for quick
    // verification. Prefer the strict-plan scenario ("Ocean FFT (Plan)"),
    // falling back to the legacy "FFT Ocean" name only if it is missing.
    activeIndex_ = 0;
    const char* preferred = "Ocean FFT (Plan)";
    for (int i = 0; i < static_cast<int>(scenarios_.size()); ++i) {
        if (std::string(scenarios_[i]->getName()) == preferred) {
            activeIndex_ = i;
            break;
        }
    }
    if (std::string(scenarios_[activeIndex_]->getName()) != preferred) {
        for (int i = 0; i < static_cast<int>(scenarios_.size()); ++i) {
            if (std::string(scenarios_[i]->getName()) == "FFT Ocean") {
                activeIndex_ = i;
                break;
            }
        }
    }
    scenarios_[activeIndex_]->onAttach();
}

IScenario* ScenarioRegistry::activeScenario() {
    return activeIndex_ >= 0 ? scenarios_[activeIndex_].get() : nullptr;
}

const IScenario* ScenarioRegistry::activeScenario() const {
    return activeIndex_ >= 0 ? scenarios_[activeIndex_].get() : nullptr;
}

const std::vector<std::unique_ptr<IScenario>>& ScenarioRegistry::scenarios() const {
    return scenarios_;
}

int ScenarioRegistry::activeIndex() const {
    return activeIndex_;
}

bool ScenarioRegistry::setActiveIndex(const int index) {
    if (index < 0 || index >= static_cast<int>(scenarios_.size()) || index == activeIndex_) {
        return false;
    }

    if (activeIndex_ >= 0) {
        scenarios_[activeIndex_]->onDetach();
    }

    activeIndex_ = index;
    scenarios_[activeIndex_]->onAttach();
    return true;
}

bool ScenarioRegistry::setActiveByName(const std::string& name) {
    for (int index = 0; index < static_cast<int>(scenarios_.size()); ++index) {
        if (name == scenarios_[index]->getName()) {
            return setActiveIndex(index);
        }
    }

    return false;
}

}  // namespace engine::runtime
