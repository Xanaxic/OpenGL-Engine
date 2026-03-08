#include "engine/scene/transform.h"

#define GLM_ENABLE_EXPERIMENTAL

#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

namespace engine::scene {

glm::mat4 Transform::matrix() const {
    const glm::quat rotation = glm::quat(glm::radians(rotationDegrees));
    return glm::translate(glm::mat4(1.0f), translation) *
        glm::mat4_cast(rotation) *
        glm::scale(glm::mat4(1.0f), scale);
}

Transform Transform::fromMatrix(const glm::mat4& sourceMatrix) {
    Transform result;

    glm::vec3 skew(0.0f);
    glm::vec4 perspective(0.0f);
    glm::quat orientation;
    glm::decompose(sourceMatrix, result.scale, orientation, result.translation, skew, perspective);
    result.rotationDegrees = glm::degrees(glm::eulerAngles(glm::normalize(orientation)));

    return result;
}

}  // namespace engine::scene
