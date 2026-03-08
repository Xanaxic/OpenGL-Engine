#include "engine/editor/commands/transform_command.h"

#include "engine/runtime/scenario.h"

#include <glm/geometric.hpp>

#include <cmath>

namespace engine::editor {

namespace {

bool nearlyEqual(const float lhs, const float rhs) {
    return std::fabs(lhs - rhs) <= 0.0005f;
}

bool nearlyEqualVec3(const glm::vec3& lhs, const glm::vec3& rhs) {
    return nearlyEqual(lhs.x, rhs.x) &&
        nearlyEqual(lhs.y, rhs.y) &&
        nearlyEqual(lhs.z, rhs.z);
}

bool nearlyEqualQuat(const glm::quat& lhs, const glm::quat& rhs) {
    const float alignment = std::fabs(glm::dot(glm::normalize(lhs), glm::normalize(rhs)));
    return nearlyEqual(alignment, 1.0f);
}

}  // namespace

TransformCommand::TransformCommand(
    engine::runtime::IScenario* scenario,
    const int nodeId,
    std::string label,
    engine::scene::Transform before,
    engine::scene::Transform after)
    : scenario_(scenario),
      nodeId_(nodeId),
      label_(std::move(label)),
      before_(before),
      after_(after) {}

const std::string& TransformCommand::label() const {
    return label_;
}

bool TransformCommand::undo() {
    return scenario_ != nullptr && scenario_->setNodeTransform(nodeId_, before_);
}

bool TransformCommand::redo() {
    return scenario_ != nullptr && scenario_->setNodeTransform(nodeId_, after_);
}

bool TransformCommand::hasMeaningfulChange(
    const engine::scene::Transform& before,
    const engine::scene::Transform& after) {
    return !nearlyEqualVec3(before.translation, after.translation) ||
        !nearlyEqualQuat(before.rotation, after.rotation) ||
        !nearlyEqualVec3(before.scale, after.scale);
}

}  // namespace engine::editor
