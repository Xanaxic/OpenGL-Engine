#include "engine/editor/panel_registry.h"

namespace engine::editor {

void PanelRegistry::add(std::unique_ptr<IPanel> panel) {
    panels_.push_back(std::move(panel));
}

void PanelRegistry::renderAll(EditorContext& context) {
    for (const auto& panel : panels_) {
        if (!context.isPanelVisible(panel->panelId())) {
            continue;
        }
        panel->render(context);
    }
}

const std::vector<std::unique_ptr<IPanel>>& PanelRegistry::panels() const {
    return panels_;
}

}  // namespace engine::editor
