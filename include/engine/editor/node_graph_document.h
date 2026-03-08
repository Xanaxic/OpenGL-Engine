#pragma once

#include <imgui.h>
#include <vendor/imgui_node_editor/imgui_node_editor.h>

#include <string>
#include <vector>

namespace engine::editor {

class NodeGraphDocument {
public:
    enum class Mode {
        Blueprint,
        Material,
    };

    void initialize();
    void shutdown();
    void render();

private:
    struct Pin {
        int id = 0;
        std::string name;
        ax::NodeEditor::PinKind kind = ax::NodeEditor::PinKind::Input;
        ImColor color = ImColor(180, 180, 180);
    };

    struct Node {
        int id = 0;
        std::string name;
        std::string subtitle;
        ImColor accent = ImColor(56, 92, 122);
        std::vector<Pin> inputs;
        std::vector<Pin> outputs;
    };

    struct Link {
        int id = 0;
        int startPinId = 0;
        int endPinId = 0;
        ImColor color = ImColor(92, 180, 214);
    };

    void rebuildDocument();
    void buildBlueprintDocument();
    void buildMaterialDocument();
    void renderCanvas();
    void renderNode(const Node& node) const;
    void handleCreateActions();
    void handleDeleteActions();
    void handleContextMenus();
    const Pin* findPin(int pinId) const;
    bool hasLinkBetween(int startPinId, int endPinId) const;

    ax::NodeEditor::EditorContext* editorContext_ = nullptr;
    Mode mode_ = Mode::Blueprint;
    std::vector<Node> nodes_;
    std::vector<Link> links_;
    int nextLinkId_ = 1000;
};

}  // namespace engine::editor
