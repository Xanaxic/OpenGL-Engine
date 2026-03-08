#pragma once

struct ImFont;

namespace engine::editor::theme {

void initialize();
void shutdown();

ImFont* uiFont();
ImFont* smallFont();
ImFont* monospaceFont();

bool pushSmallFont();
bool pushMonospaceFont();
void popFont();

void pushHostToolbarStyle();
void popHostToolbarStyle();

}  // namespace engine::editor::theme
