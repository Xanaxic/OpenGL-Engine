#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

struct Transform {
    glm::vec3 translation{0.0f, 0.0f, 0.0f};
    glm::vec3 rotationDegrees{0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f, 1.0f, 1.0f};

    glm::mat4 matrix() const;
    static Transform fromMatrix(const glm::mat4& matrix);
};

}  // namespace engine::scene
