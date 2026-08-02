#include "engine/runtime/camera_controller.h"

#include "engine/core/input.h"
#include "engine/core/logger.h"

#include <GLFW/glfw3.h>

namespace engine::runtime {

CameraController::CameraController()
    : camera_(glm::vec3(0.0f, 0.5f, 5.0f)) {}

void CameraController::update(const engine::core::Input& input, const float deltaTime) {
    if (!enabled_ || !input.isSceneInputEnabled()) {
        return;
    }

    // --- Temporary diagnostics ---
    {
        static float lastLog = 0.0f;
        static bool lastW = false, lastR = false;
        if (glfwGetTime() - lastLog > 0.5f) {
            const bool w = input.isKeyDown(GLFW_KEY_W);
            const bool r = input.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT);
            if (w != lastW || r != lastR) {
                lastLog = glfwGetTime();
                lastW = w;
                lastR = r;
                engine::core::Logger::info(
                    "CamCtrl enabled dt=" + std::to_string(deltaTime) +
                    " W=" + (w ? "1" : "0") +
                    " right=" + (r ? "1" : "0") +
                    " pos=" + std::to_string(camera_.Position.y));
            }
        }
    }

    const float speedMultiplier = input.isKeyDown(GLFW_KEY_LEFT_SHIFT) ? 2.5f : 1.0f;
    const float scaledDelta = deltaTime * speedMultiplier;

    if (input.isKeyDown(GLFW_KEY_W)) {
        camera_.ProcessKeyboard(FORWARD, scaledDelta);
    }
    if (input.isKeyDown(GLFW_KEY_S)) {
        camera_.ProcessKeyboard(BACKWARD, scaledDelta);
    }
    if (input.isKeyDown(GLFW_KEY_A)) {
        camera_.ProcessKeyboard(LEFT, scaledDelta);
    }
    if (input.isKeyDown(GLFW_KEY_D)) {
        camera_.ProcessKeyboard(RIGHT, scaledDelta);
    }
    if (input.isKeyDown(GLFW_KEY_SPACE)) {
        camera_.Position += camera_.Up * camera_.MovementSpeed * scaledDelta;
    }
    if (input.isKeyDown(GLFW_KEY_LEFT_CONTROL)) {
        camera_.Position -= camera_.Up * camera_.MovementSpeed * scaledDelta;
    }

    if (input.isMouseButtonDown(GLFW_MOUSE_BUTTON_RIGHT)) {
        camera_.ProcessMouseMovement(input.mouseDeltaX(), input.mouseDeltaY());
    }

    if (input.scrollDelta() != 0.0f) {
        camera_.ProcessMouseScroll(input.scrollDelta());
    }
}

void CameraController::setEnabled(const bool enabled) {
    enabled_ = enabled;
}

bool CameraController::isEnabled() const {
    return enabled_;
}

Camera& CameraController::camera() {
    return camera_;
}

const Camera& CameraController::camera() const {
    return camera_;
}

}  // namespace engine::runtime
