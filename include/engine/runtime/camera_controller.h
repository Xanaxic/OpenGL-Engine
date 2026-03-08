#pragma once

#include "camera.h"

namespace engine::core {
class Input;
}

namespace engine::runtime {

class CameraController {
public:
    CameraController();

    void update(const engine::core::Input& input, float deltaTime);
    void setEnabled(bool enabled);
    bool isEnabled() const;

    Camera& camera();
    const Camera& camera() const;

private:
    Camera camera_;
    bool enabled_ = true;
};

}  // namespace engine::runtime
