#pragma once

#include <array>

namespace engine::editor {

enum class GizmoOperation {
    Translate,
    Rotate,
    Scale,
};

enum class GizmoMode {
    Local,
    World,
};

struct GridSettings {
    bool enabled = true;
    float minorSpacing = 1.0f;
    float majorSpacing = 10.0f;
    float lineOpacity = 0.34f;
    float fadeDistance = 140.0f;
};

struct GizmoSnapSettings {
    bool enabled = false;
    std::array<float, 3> translation{1.0f, 1.0f, 1.0f};
    float rotationDegrees = 15.0f;
    std::array<float, 3> scale{0.1f, 0.1f, 0.1f};
};

}  // namespace engine::editor
