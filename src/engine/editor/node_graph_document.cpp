#include "engine/editor/node_graph_document.h"

#include "engine/editor/editor_theme.h"

#include <algorithm>

namespace ed = ax::NodeEditor;

namespace engine::editor {

void NodeGraphDocument::initialize() {
    if (editorContext_ != nullptr) {
        return;
    }

    ed::Config config;
    config.SettingsFile = "OpenGLEngineNodeGraph.json";
    config.NavigateButtonIndex = 1;
    config.ContextMenuButtonIndex = 1;
    editorContext_ = ed::CreateEditor(&config);
    rebuildDocument();
}

void NodeGraphDocument::shutdown() {
    if (editorContext_ == nullptr) {
        return;
    }

    ed::DestroyEditor(editorContext_);
    editorContext_ = nullptr;
}

void NodeGraphDocument::render() {
    if (editorContext_ == nullptr) {
        initialize();
    }

    const bool usingSmallFont = theme::pushSmallFont();

    if (ImGui::Button("Blueprint Graph")) {
        mode_ = Mode::Blueprint;
        rebuildDocument();
    }
    ImGui::SameLine();
    if (ImGui::Button("Material Graph")) {
        mode_ = Mode::Material;
        rebuildDocument();
    }
    ImGui::SameLine();
    if (ImGui::Button("Focus")) {
        ed::SetCurrentEditor(editorContext_);
        ed::NavigateToContent();
        ed::SetCurrentEditor(nullptr);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s prototype", mode_ == Mode::Blueprint ? "Blueprint" : "Material");

    if (usingSmallFont) {
        theme::popFont();
    }

    ImGui::Separator();
    renderCanvas();
}

void NodeGraphDocument::rebuildDocument() {
    nodes_.clear();
    links_.clear();
    nextLinkId_ = 1000;

    if (mode_ == Mode::Blueprint) {
        buildBlueprintDocument();
    } else {
        buildMaterialDocument();
    }
}

void NodeGraphDocument::buildBlueprintDocument() {
    nodes_ = {
        {
            1,
            "Begin Play",
            "Execution entry",
            ImColor(78, 122, 86),
            {},
            {{11, "Exec", ed::PinKind::Output, ImColor(255, 255, 255)}},
        },
        {
            2,
            "Scene Node",
            "Selected actor reference",
            ImColor(54, 86, 124),
            {},
            {
                {21, "Exec", ed::PinKind::Output, ImColor(255, 255, 255)},
                {22, "Transform", ed::PinKind::Output, ImColor(89, 173, 255)},
            },
        },
        {
            3,
            "Play Sequence",
            "Timeline trigger",
            ImColor(128, 86, 52),
            {{31, "Exec", ed::PinKind::Input, ImColor(255, 255, 255)}},
            {{32, "Exec", ed::PinKind::Output, ImColor(255, 255, 255)}},
        },
        {
            4,
            "Set Transform",
            "Gizmo / keyframe sink",
            ImColor(132, 72, 72),
            {
                {41, "Exec", ed::PinKind::Input, ImColor(255, 255, 255)},
                {42, "Target", ed::PinKind::Input, ImColor(255, 196, 82)},
                {43, "Value", ed::PinKind::Input, ImColor(89, 173, 255)},
            },
            {{44, "Done", ed::PinKind::Output, ImColor(255, 255, 255)}},
        },
        {
            5,
            "Sequence Output",
            "Runtime event dispatch",
            ImColor(68, 96, 124),
            {{51, "Exec", ed::PinKind::Input, ImColor(255, 255, 255)}},
            {},
        },
    };

    links_ = {
        {nextLinkId_++, 11, 31, ImColor(255, 255, 255)},
        {nextLinkId_++, 32, 41, ImColor(255, 255, 255)},
        {nextLinkId_++, 21, 42, ImColor(255, 196, 82)},
        {nextLinkId_++, 22, 43, ImColor(89, 173, 255)},
        {nextLinkId_++, 44, 51, ImColor(255, 255, 255)},
    };
}

void NodeGraphDocument::buildMaterialDocument() {
    nodes_ = {
        {
            101,
            "UV",
            "Mesh coordinates",
            ImColor(48, 88, 116),
            {},
            {{111, "UV", ed::PinKind::Output, ImColor(117, 197, 255)}},
        },
        {
            102,
            "Texture Sample",
            "Base color",
            ImColor(74, 112, 74),
            {{121, "UV", ed::PinKind::Input, ImColor(117, 197, 255)}},
            {{122, "RGB", ed::PinKind::Output, ImColor(242, 214, 90)}},
        },
        {
            103,
            "Scalar Parameter",
            "Roughness",
            ImColor(126, 94, 56),
            {},
            {{131, "Value", ed::PinKind::Output, ImColor(242, 214, 90)}},
        },
        {
            104,
            "Multiply",
            "Color grading",
            ImColor(138, 68, 68),
            {
                {141, "A", ed::PinKind::Input, ImColor(242, 214, 90)},
                {142, "B", ed::PinKind::Input, ImColor(242, 214, 90)},
            },
            {{143, "Result", ed::PinKind::Output, ImColor(242, 214, 90)}},
        },
        {
            105,
            "PBR Output",
            "Material root",
            ImColor(62, 82, 126),
            {
                {151, "BaseColor", ed::PinKind::Input, ImColor(242, 214, 90)},
                {152, "Roughness", ed::PinKind::Input, ImColor(242, 214, 90)},
            },
            {},
        },
    };

    links_ = {
        {nextLinkId_++, 111, 121, ImColor(117, 197, 255)},
        {nextLinkId_++, 122, 141, ImColor(242, 214, 90)},
        {nextLinkId_++, 131, 142, ImColor(242, 214, 90)},
        {nextLinkId_++, 143, 151, ImColor(242, 214, 90)},
        {nextLinkId_++, 131, 152, ImColor(242, 214, 90)},
    };
}

void NodeGraphDocument::renderCanvas() {
    ed::SetCurrentEditor(editorContext_);
    ed::Begin("##NodeGraphCanvas", ImVec2(0.0f, 0.0f));

    for (const auto& node : nodes_) {
        renderNode(node);
    }

    for (const auto& link : links_) {
        ed::Link(link.id, link.startPinId, link.endPinId, link.color, 2.4f);
    }

    handleCreateActions();
    handleDeleteActions();
    handleContextMenus();

    if (!links_.empty()) {
        ed::Flow(links_.front().id);
    }

    ed::End();
    ed::SetCurrentEditor(nullptr);
}

void NodeGraphDocument::renderNode(const Node& node) const {
    ed::BeginNode(node.id);

    ImGui::PushID(node.id);
    ImGui::BeginGroup();
    ImGui::PushStyleColor(
        ImGuiCol_ChildBg,
        ImVec4(node.accent.Value.x, node.accent.Value.y, node.accent.Value.z, 0.27f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::BeginChild("header", ImVec2(220.0f, 48.0f), ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar);
    ImGui::TextUnformatted(node.name.c_str());
    ImGui::TextDisabled("%s", node.subtitle.c_str());
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    for (const auto& pin : node.inputs) {
        ed::BeginPin(pin.id, pin.kind);
        ImGui::TextColored(pin.color, "-> %s", pin.name.c_str());
        ed::EndPin();
    }

    if (!node.inputs.empty() && !node.outputs.empty()) {
        ImGui::Spacing();
    }

    for (const auto& pin : node.outputs) {
        ed::BeginPin(pin.id, pin.kind);
        ImGui::TextColored(pin.color, "%s ->", pin.name.c_str());
        ed::EndPin();
    }

    ImGui::EndGroup();
    ImGui::PopID();

    ed::EndNode();
}

void NodeGraphDocument::handleCreateActions() {
    if (!ed::BeginCreate(ImColor(88, 176, 220), 2.4f)) {
        return;
    }

    ed::PinId startPinId;
    ed::PinId endPinId;
    if (ed::QueryNewLink(&startPinId, &endPinId)) {
        const Pin* startPin = findPin(static_cast<int>(reinterpret_cast<intptr_t>(startPinId.AsPointer())));
        const Pin* endPin = findPin(static_cast<int>(reinterpret_cast<intptr_t>(endPinId.AsPointer())));

        if (startPin != nullptr && endPin != nullptr &&
            startPin->kind != endPin->kind &&
            !hasLinkBetween(static_cast<int>(reinterpret_cast<intptr_t>(startPinId.AsPointer())),
                static_cast<int>(reinterpret_cast<intptr_t>(endPinId.AsPointer())))) {
            if (ed::AcceptNewItem()) {
                const int outputPinId = startPin->kind == ed::PinKind::Output
                    ? static_cast<int>(reinterpret_cast<intptr_t>(startPinId.AsPointer()))
                    : static_cast<int>(reinterpret_cast<intptr_t>(endPinId.AsPointer()));
                const int inputPinId = startPin->kind == ed::PinKind::Input
                    ? static_cast<int>(reinterpret_cast<intptr_t>(startPinId.AsPointer()))
                    : static_cast<int>(reinterpret_cast<intptr_t>(endPinId.AsPointer()));
                links_.push_back({nextLinkId_++, outputPinId, inputPinId, startPin->color});
            }
        } else {
            ed::RejectNewItem(ImColor(196, 82, 82), 2.0f);
        }
    }

    ed::EndCreate();
}

void NodeGraphDocument::handleDeleteActions() {
    if (!ed::BeginDelete()) {
        return;
    }

    ed::LinkId deletedLinkId;
    while (ed::QueryDeletedLink(&deletedLinkId)) {
        if (ed::AcceptDeletedItem()) {
            const int linkId = static_cast<int>(reinterpret_cast<intptr_t>(deletedLinkId.AsPointer()));
            links_.erase(
                std::remove_if(
                    links_.begin(),
                    links_.end(),
                    [linkId](const Link& link) {
                        return link.id == linkId;
                    }),
                links_.end());
        }
    }

    ed::EndDelete();
}

void NodeGraphDocument::handleContextMenus() {
    if (ed::ShowBackgroundContextMenu()) {
        ImGui::OpenPopup("NodeGraphBackgroundContext");
    }

    if (ImGui::BeginPopup("NodeGraphBackgroundContext")) {
        if (ImGui::MenuItem("Focus Content")) {
            ed::NavigateToContent();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Prototype")) {
            rebuildDocument();
        }
        ImGui::EndPopup();
    }
}

const NodeGraphDocument::Pin* NodeGraphDocument::findPin(const int pinId) const {
    for (const auto& node : nodes_) {
        for (const auto& pin : node.inputs) {
            if (pin.id == pinId) {
                return &pin;
            }
        }
        for (const auto& pin : node.outputs) {
            if (pin.id == pinId) {
                return &pin;
            }
        }
    }

    return nullptr;
}

bool NodeGraphDocument::hasLinkBetween(const int startPinId, const int endPinId) const {
    return std::any_of(
        links_.begin(),
        links_.end(),
        [startPinId, endPinId](const Link& link) {
            return link.startPinId == startPinId && link.endPinId == endPinId;
        });
}

}  // namespace engine::editor
