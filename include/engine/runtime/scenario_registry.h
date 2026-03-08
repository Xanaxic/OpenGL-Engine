#pragma once

#include "engine/runtime/scenario.h"

#include <memory>
#include <string>
#include <vector>

namespace engine::runtime {

class ScenarioRegistry {
public:
    void add(std::unique_ptr<IScenario> scenario);
    void initialize();

    IScenario* activeScenario();
    const IScenario* activeScenario() const;

    const std::vector<std::unique_ptr<IScenario>>& scenarios() const;
    int activeIndex() const;
    bool setActiveIndex(int index);
    bool setActiveByName(const std::string& name);

private:
    std::vector<std::unique_ptr<IScenario>> scenarios_;
    int activeIndex_ = -1;
};

}  // namespace engine::runtime
