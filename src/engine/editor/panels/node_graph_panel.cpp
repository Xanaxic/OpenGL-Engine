#include "engine/editor/panels/node_graph_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/editor/node_graph_document.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* NodeGraphPanel::name() const {
    return "Node Graph";
}

PanelId NodeGraphPanel::panelId() const {
    return PanelId::NodeGraph;
}

void NodeGraphPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    if (auto* nodeGraph = context.nodeGraph(); nodeGraph != nullptr) {
        nodeGraph->render();
    } else {
        ImGui::TextUnformatted("Node graph document is unavailable.");
    }

    ImGui::End();
}

}  // namespace engine::editor
