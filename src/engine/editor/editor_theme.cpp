#include "engine/editor/editor_theme.h"

#include "engine/core/logger.h"
#include "engine/core/paths.h"

#include <ImGui/imgui.h>

#include <filesystem>

namespace engine::editor::theme {

namespace {

struct ThemeState {
    ImFont* ui = nullptr;
    ImFont* small = nullptr;
    ImFont* mono = nullptr;
};

ThemeState& state() {
    static ThemeState current;
    return current;
}

ImFont* loadFont(const std::filesystem::path& path, const float sizePixels, ImFontConfig config) {
    if (!std::filesystem::exists(path)) {
        engine::core::Logger::warning("ImGui font is missing: " + path.string());
        return nullptr;
    }

    ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.string().c_str(), sizePixels, &config);
    if (font == nullptr) {
        engine::core::Logger::warning("Failed to load ImGui font: " + path.string());
    }
    return font;
}

void loadFonts() {
    ThemeState& current = state();
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const std::filesystem::path fontsRoot = engine::core::Paths::assetsRoot() / "fonts";

    ImFontConfig uiConfig;
    uiConfig.OversampleH = 3;
    uiConfig.OversampleV = 2;

    ImFontConfig smallConfig = uiConfig;

    ImFontConfig monoConfig;
    monoConfig.OversampleH = 2;
    monoConfig.OversampleV = 1;
    monoConfig.PixelSnapH = true;

    current.ui = loadFont(fontsRoot / "IBMPlexSans-Regular.ttf", 16.0f, uiConfig);
    current.small = loadFont(fontsRoot / "IBMPlexSans-Regular.ttf", 14.0f, smallConfig);
    current.mono = loadFont(fontsRoot / "JetBrainsMono-Regular.ttf", 15.0f, monoConfig);

    if (current.ui == nullptr) {
        current.ui = io.Fonts->AddFontDefault();
        engine::core::Logger::warning("Falling back to ImGui default UI font.");
    }
    if (current.small == nullptr) {
        current.small = current.ui;
    }
    if (current.mono == nullptr) {
        current.mono = current.ui;
        engine::core::Logger::warning("Falling back to UI font for ImGui monospace areas.");
    }

    io.FontDefault = current.ui;
    io.Fonts->Build();
}

void applyTheme() {
    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(10.0f, 8.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.CellPadding = ImVec2(8.0f, 6.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 6.0f);
    style.IndentSpacing = 18.0f;
    style.ScrollbarSize = 13.0f;
    style.GrabMinSize = 10.0f;

    style.WindowRounding = 7.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 5.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBorderSize = 0.0f;
    style.WindowMenuButtonPosition = ImGuiDir_Right;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.88f, 0.91f, 0.92f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.49f, 0.54f, 0.58f, 1.0f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.09f, 0.11f, 1.0f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.10f, 0.11f, 0.13f, 1.0f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.09f, 0.10f, 0.12f, 0.98f);
    colors[ImGuiCol_Border] = ImVec4(0.20f, 0.24f, 0.27f, 1.0f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    colors[ImGuiCol_FrameBg] = ImVec4(0.13f, 0.15f, 0.18f, 1.0f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.16f, 0.22f, 0.23f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.19f, 0.29f, 0.28f, 1.0f);

    colors[ImGuiCol_TitleBg] = ImVec4(0.09f, 0.10f, 0.12f, 1.0f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.15f, 0.18f, 1.0f);
    colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.08f, 0.09f, 0.10f, 1.0f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.0f);

    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.08f, 0.09f, 0.11f, 1.0f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.20f, 0.24f, 0.27f, 1.0f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.27f, 0.34f, 0.36f, 1.0f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.32f, 0.45f, 0.44f, 1.0f);

    colors[ImGuiCol_CheckMark] = ImVec4(0.40f, 0.78f, 0.69f, 1.0f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.35f, 0.70f, 0.63f, 1.0f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.48f, 0.85f, 0.76f, 1.0f);

    colors[ImGuiCol_Button] = ImVec4(0.15f, 0.20f, 0.22f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.20f, 0.31f, 0.31f, 1.0f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.23f, 0.39f, 0.37f, 1.0f);

    colors[ImGuiCol_Header] = ImVec4(0.15f, 0.20f, 0.22f, 1.0f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.19f, 0.30f, 0.30f, 1.0f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.38f, 0.36f, 1.0f);

    colors[ImGuiCol_Separator] = ImVec4(0.20f, 0.24f, 0.27f, 1.0f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.32f, 0.52f, 0.48f, 1.0f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.42f, 0.70f, 0.63f, 1.0f);

    colors[ImGuiCol_ResizeGrip] = ImVec4(0.19f, 0.27f, 0.28f, 0.55f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.34f, 0.56f, 0.53f, 0.85f);
    colors[ImGuiCol_ResizeGripActive] = ImVec4(0.45f, 0.78f, 0.70f, 0.90f);

    colors[ImGuiCol_Tab] = ImVec4(0.11f, 0.13f, 0.16f, 1.0f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.18f, 0.28f, 0.28f, 1.0f);
    colors[ImGuiCol_TabActive] = ImVec4(0.16f, 0.24f, 0.25f, 1.0f);
    colors[ImGuiCol_TabUnfocused] = ImVec4(0.09f, 0.10f, 0.12f, 1.0f);
    colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.13f, 0.17f, 0.18f, 1.0f);
    colors[ImGuiCol_DockingPreview] = ImVec4(0.33f, 0.76f, 0.67f, 0.34f);
    colors[ImGuiCol_DockingEmptyBg] = ImVec4(0.07f, 0.08f, 0.10f, 1.0f);

    colors[ImGuiCol_PlotLines] = ImVec4(0.45f, 0.78f, 0.70f, 1.0f);
    colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.67f, 0.90f, 0.84f, 1.0f);
    colors[ImGuiCol_PlotHistogram] = ImVec4(0.48f, 0.78f, 0.73f, 1.0f);
    colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.71f, 0.92f, 0.88f, 1.0f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(0.28f, 0.56f, 0.52f, 0.35f);
    colors[ImGuiCol_DragDropTarget] = ImVec4(0.78f, 0.66f, 0.24f, 0.95f);
    colors[ImGuiCol_NavHighlight] = ImVec4(0.38f, 0.78f, 0.69f, 0.85f);

    ImGuiIO& io = ImGui::GetIO();
    if ((io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0) {
        style.WindowRounding = 0.0f;
        colors[ImGuiCol_WindowBg].w = 1.0f;
    }
}

}  // namespace

void initialize() {
    loadFonts();
    applyTheme();
}

void shutdown() {
    state() = {};
}

ImFont* uiFont() {
    return state().ui;
}

ImFont* smallFont() {
    return state().small;
}

ImFont* monospaceFont() {
    return state().mono;
}

bool pushSmallFont() {
    if (state().small == nullptr || state().small == state().ui) {
        return false;
    }

    ImGui::PushFont(state().small);
    return true;
}

bool pushMonospaceFont() {
    if (state().mono == nullptr || state().mono == state().ui) {
        return false;
    }

    ImGui::PushFont(state().mono);
    return true;
}

void popFont() {
    ImGui::PopFont();
}

void pushHostToolbarStyle() {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.12f, 0.14f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.20f, 0.25f, 0.28f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 7.0f));
}

void popHostToolbarStyle() {
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

}  // namespace engine::editor::theme
