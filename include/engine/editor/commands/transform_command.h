#pragma once

#include "engine/editor/editor_command_stack.h"
#include "engine/scene/transform.h"

#include <string>

namespace engine::runtime {
class IScenario;
}

namespace engine::editor {

class TransformCommand : public IEditorCommand {
public:
    TransformCommand(
        engine::runtime::IScenario* scenario,
        int nodeId,
        std::string label,
        engine::scene::Transform before,
        engine::scene::Transform after);

    const std::string& label() const override;
    bool undo() override;
    bool redo() override;

    static bool hasMeaningfulChange(
        const engine::scene::Transform& before,
        const engine::scene::Transform& after);

private:
    engine::runtime::IScenario* scenario_ = nullptr;
    int nodeId_ = -1;
    std::string label_;
    engine::scene::Transform before_{};
    engine::scene::Transform after_{};
};

}  // namespace engine::editor
