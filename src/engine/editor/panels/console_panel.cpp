#include "engine/editor/panels/console_panel.h"

#include "engine/core/logger.h"
#include "engine/editor/editor_context.h"
#include "engine/editor/editor_theme.h"

#include <ImGui/imgui.h>

namespace engine::editor {

namespace {

ImVec4 logColor(const engine::core::LogLevel level) {
    switch (level) {
        case engine::core::LogLevel::Info:
            return ImVec4(0.75f, 0.80f, 0.88f, 1.0f);
        case engine::core::LogLevel::Warning:
            return ImVec4(0.95f, 0.72f, 0.24f, 1.0f);
        case engine::core::LogLevel::Error:
            return ImVec4(0.94f, 0.35f, 0.35f, 1.0f);
    }

    return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
}

}  // namespace

const char* ConsolePanel::name() const {
    return "Console";
}

PanelId ConsolePanel::panelId() const {
    return PanelId::Console;
}

void ConsolePanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    static ImGuiTextFilter filter;

    if (ImGui::Button("Clear")) {
        engine::core::Logger::clear();
    }
    ImGui::SameLine();
    filter.Draw("Filter", 220.0f);
    ImGui::Separator();

    const bool usingMonoFont = theme::pushMonospaceFont();
    ImGui::BeginChild("ConsoleLog");

    for (const auto& entry : engine::core::Logger::entries()) {
        if (!filter.PassFilter(entry.message.c_str())) {
            continue;
        }

        ImGui::PushStyleColor(ImGuiCol_Text, logColor(entry.level));
        ImGui::TextWrapped("%s", entry.message.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();
    if (usingMonoFont) {
        theme::popFont();
    }
    ImGui::End();
}

}  // namespace engine::editor
