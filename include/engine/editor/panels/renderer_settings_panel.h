#pragma once

#include "engine/editor/panel_registry.h"

namespace engine::editor {

class RendererSettingsPanel : public IPanel {
public:
    const char* name() const override;
    PanelId panelId() const override;
    void render(EditorContext& context) override;
};

}  // namespace engine::editor
