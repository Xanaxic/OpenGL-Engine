#include "engine/editor/panels/asset_browser_panel.h"

#include "engine/core/paths.h"
#include "engine/editor/editor_context.h"

#include <ImGui/imgui.h>

#include <filesystem>
#include <string>

namespace engine::editor {

namespace {

void renderDirectory(EditorContext& context, const std::filesystem::path& path) {
    std::error_code errorCode;
    for (const auto& entry : std::filesystem::directory_iterator(path, errorCode)) {
        if (errorCode) {
            ImGui::TextDisabled("Failed to read %s", path.string().c_str());
            return;
        }

        const std::string label = entry.path().filename().string();
        if (entry.is_directory()) {
            if (ImGui::TreeNode(label.c_str())) {
                renderDirectory(context, entry.path());
                ImGui::TreePop();
            }
            continue;
        }

        const bool selected = context.selectedAssetPath() == entry.path().string();
        if (ImGui::Selectable(label.c_str(), selected)) {
            context.setSelectedAssetPath(entry.path().string());
            context.setSelectedEntityId(-1);
        }
    }
}

}  // namespace

const char* AssetBrowserPanel::name() const {
    return "Asset Browser";
}

PanelId AssetBrowserPanel::panelId() const {
    return PanelId::AssetBrowser;
}

void AssetBrowserPanel::render(EditorContext& context) {
    if (!ImGui::Begin(name(), context.panelVisibility(panelId()))) {
        ImGui::End();
        return;
    }

    const std::filesystem::path assetsRoot = engine::core::Paths::assetsRoot();
    ImGui::TextWrapped("%s", assetsRoot.string().c_str());
    ImGui::Separator();
    renderDirectory(context, assetsRoot);

    ImGui::End();
}

}  // namespace engine::editor
