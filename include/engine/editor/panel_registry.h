#pragma once

#include "engine/editor/editor_context.h"

#include <memory>
#include <vector>

namespace engine::editor {

class IPanel {
public:
    virtual ~IPanel() = default;
    virtual const char* name() const = 0;
    virtual PanelId panelId() const = 0;
    virtual void render(EditorContext& context) = 0;
};

class PanelRegistry {
public:
    void add(std::unique_ptr<IPanel> panel);
    void renderAll(EditorContext& context);
    const std::vector<std::unique_ptr<IPanel>>& panels() const;

private:
    std::vector<std::unique_ptr<IPanel>> panels_;
};

}  // namespace engine::editor
