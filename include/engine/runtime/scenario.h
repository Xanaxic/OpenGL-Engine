#pragma once

#include "engine/scene/transform.h"

#include <string>
#include <utility>
#include <vector>

namespace engine::renderer {
class RenderContext;
}

namespace engine::core {
class Input;
}

namespace engine::runtime {

struct SceneNodeInfo {
    int id = -1;
    std::string label;
    std::string description;
    bool editableTransform = false;
};

struct InspectorEntry {
    std::string label;
    std::string value;
};

enum class ScenarioControlType {
    Toggle,
    SliderFloat,
    Choice,
};

struct ScenarioControlChange {
    std::string id;
    ScenarioControlType type = ScenarioControlType::Toggle;
    bool boolValue = false;
    float floatValue = 0.0f;
    int intValue = 0;
};

struct ScenarioControlSpec {
    std::string id;
    std::string label;
    ScenarioControlType type = ScenarioControlType::Toggle;
    bool boolValue = false;
    float floatValue = 0.0f;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    int intValue = 0;
    std::vector<std::string> options;
};

class ScenarioControlsBuilder {
public:
    void addToggle(std::string id, std::string label, bool value);
    void addSliderFloat(std::string id, std::string label, float value, float minValue, float maxValue);
    void addChoice(std::string id, std::string label, int selectedIndex, std::vector<std::string> options);

    const std::vector<ScenarioControlSpec>& controls() const;

private:
    std::vector<ScenarioControlSpec> controls_;
};

class IScenario {
public:
    virtual ~IScenario() = default;

    virtual const char* getName() const = 0;
    virtual void onAttach() = 0;
    virtual void onDetach() = 0;
    virtual void onInput(const engine::core::Input& /*input*/, float /*deltaTime*/) {}
    virtual bool capturesSceneCamera() const { return false; }
    virtual void onUpdate(float deltaTime) = 0;
    virtual void onRender(engine::renderer::RenderContext& context) = 0;
    virtual void onResize(int width, int height) = 0;

    virtual const std::vector<SceneNodeInfo>& sceneNodes() const = 0;
    virtual std::vector<InspectorEntry> inspectorData(int nodeId) const = 0;
    virtual bool canEditTransform(int nodeId) const = 0;
    virtual bool getNodeTransform(int nodeId, engine::scene::Transform& transform) const = 0;
    virtual bool setNodeTransform(int nodeId, const engine::scene::Transform& transform) = 0;
    virtual void buildControls(ScenarioControlsBuilder& builder) const = 0;
    virtual void applyControlChange(const ScenarioControlChange& change) = 0;
};

}  // namespace engine::runtime
