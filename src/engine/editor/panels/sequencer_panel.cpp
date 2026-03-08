#include "engine/editor/panels/sequencer_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/editor/sequencer_model.h"
#include "engine/editor/editor_theme.h"

#include <ImGui/imgui.h>

namespace engine::editor {

const char* SequencerPanel::name() const {
    return "Sequencer";
}

PanelId SequencerPanel::panelId() const {
    return PanelId::Sequencer;
}

void SequencerPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    SequencerModel* sequencer = context.sequencer();
    if (sequencer == nullptr) {
        ImGui::TextUnformatted("Sequencer model is unavailable.");
        ImGui::End();
        return;
    }

    const bool usingSmallFont = theme::pushSmallFont();
    ImGui::TextDisabled("Prototype timeline for transform, material and camera tracks");
    ImGui::SameLine();
    ImGui::Text("Frame %d", sequencer->currentFrame());
    if (usingSmallFont) {
        theme::popFont();
    }
    ImGui::Separator();

    ImSequencer::Sequencer(
        sequencer,
        sequencer->currentFramePtr(),
        sequencer->expandedPtr(),
        sequencer->selectedEntryPtr(),
        sequencer->firstFramePtr(),
        ImSequencer::SEQUENCER_EDIT_ALL |
            ImSequencer::SEQUENCER_ADD |
            ImSequencer::SEQUENCER_DEL |
            ImSequencer::SEQUENCER_COPYPASTE);

    ImGui::Spacing();
    ImGui::TextWrapped(
        "当前是编辑器级时序骨架：后续可以把对象 transform、材质参数、相机 cut 和事件轨全部挂到这里。");

    ImGui::End();
}

}  // namespace engine::editor
