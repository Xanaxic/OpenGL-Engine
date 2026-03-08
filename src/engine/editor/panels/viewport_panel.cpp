#include "engine/editor/panels/viewport_panel.h"

#include "engine/editor/editor_context.h"
#include "engine/editor/editor_theme.h"

#include <ImGui/imgui.h>

#include <string>

namespace engine::editor {

const char* ViewportPanel::name() const {
    return "Viewport";
}

PanelId ViewportPanel::panelId() const {
    return PanelId::Viewport;
}

void ViewportPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        context.setViewportHovered(false);
        context.setViewportFocused(false);
        context.setViewportPlatformHandle(nullptr);
        ImGui::End();
        return;
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const int viewportWidth = static_cast<int>(available.x > 1.0f ? available.x : 1.0f);
    const int viewportHeight = static_cast<int>(available.y > 1.0f ? available.y : 1.0f);
    const bool resized =
        viewportWidth != context.viewportWidth() ||
        viewportHeight != context.viewportHeight();

    context.markViewportResized(resized);
    if (resized) {
        context.setViewportSize(viewportWidth, viewportHeight);
    }

    context.setViewportHovered(ImGui::IsWindowHovered());
    context.setViewportFocused(ImGui::IsWindowFocused());
    if (ImGuiViewport* viewport = ImGui::GetWindowViewport(); viewport != nullptr) {
        context.setViewportPlatformHandle(viewport->PlatformHandle);
    } else {
        context.setViewportPlatformHandle(nullptr);
    }

    if (context.viewportTexture() != 0) {
        ImGui::Image(
            reinterpret_cast<ImTextureID>(static_cast<intptr_t>(context.viewportTexture())),
            available,
            ImVec2(0.0f, 1.0f),
            ImVec2(1.0f, 0.0f));

        const bool usingMonoFont = theme::pushMonospaceFont();
        const ImVec2 imageMin = ImGui::GetItemRectMin();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 overlayMin(imageMin.x + 12.0f, imageMin.y + 12.0f);
        const ImVec2 overlayMax(overlayMin.x + 220.0f, overlayMin.y + 52.0f);

        drawList->AddRectFilled(
            overlayMin,
            overlayMax,
            IM_COL32(14, 18, 24, 230),
            6.0f);
        drawList->AddRect(
            overlayMin,
            overlayMax,
            IM_COL32(74, 90, 118, 180),
            6.0f);

        const ImVec2 textStart(overlayMin.x + 10.0f, overlayMin.y + 8.0f);
        drawList->AddText(
            ImGui::GetFont(),
            ImGui::GetFontSize(),
            textStart,
            IM_COL32(222, 228, 236, 255),
            ("Resolution: " + std::to_string(viewportWidth) + " x " + std::to_string(viewportHeight)).c_str());
        drawList->AddText(
            ImGui::GetFont(),
            ImGui::GetFontSize(),
            ImVec2(textStart.x, textStart.y + ImGui::GetFontSize() + 4.0f),
            IM_COL32(222, 228, 236, 255),
            (std::string("Input: ") +
             (context.viewportFocused() || context.viewportHovered() ? "viewport" : "editor"))
                .c_str());
        if (usingMonoFont) {
            theme::popFont();
        }
    } else {
        ImGui::TextUnformatted("No viewport output yet.");
    }

    ImGui::End();
}

}  // namespace engine::editor
