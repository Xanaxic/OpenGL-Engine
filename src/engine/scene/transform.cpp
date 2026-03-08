#include "engine/scene/transform.h"

#define GLM_ENABLE_EXPERIMENTAL

#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/quaternion.hpp>

namespace engine::scene {

Transform::Transform(
    const glm::vec3 translation,
    const glm::vec3 rotationEulerDegrees,
    const glm::vec3 scale)
    : translation(translation),
      scale(scale) {
    setRotationEulerDegrees(rotationEulerDegrees);
}

glm::mat4 Transform::matrix() const {
    return glm::translate(glm::mat4(1.0f), translation) *
        glm::mat4_cast(glm::normalize(rotation)) *
        glm::scale(glm::mat4(1.0f), scale);
}

glm::vec3 Transform::rotationEulerDegrees() const {
    return glm::degrees(glm::eulerAngles(glm::normalize(rotation)));
}

void Transform::setRotationEulerDegrees(const glm::vec3 rotationEulerDegrees) {
    rotation = glm::normalize(glm::quat(glm::radians(rotationEulerDegrees)));
}

Transform Transform::fromMatrix(const glm::mat4& sourceMatrix) {
    Transform result;

    glm::vec3 skew(0.0f);
    glm::vec4 perspective(0.0f);
    glm::quat orientation;
    glm::decompose(sourceMatrix, result.scale, orientation, result.translation, skew, perspective);
    result.rotation = glm::normalize(orientation);

    return result;
}

}  // namespace engine::scene
