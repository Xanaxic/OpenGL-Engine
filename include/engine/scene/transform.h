#pragma once

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

struct Transform {
    glm::vec3 translation{0.0f, 0.0f, 0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f, 1.0f, 1.0f};

    Transform() = default;
    Transform(glm::vec3 translation, glm::vec3 rotationEulerDegrees, glm::vec3 scale);

    glm::mat4 matrix() const;
    glm::vec3 rotationEulerDegrees() const;
    void setRotationEulerDegrees(glm::vec3 rotationEulerDegrees);
    static Transform fromMatrix(const glm::mat4& matrix);
};

}  // namespace engine::scene
