#define GLM_ENABLE_EXPERIMENTAL

#include "engine/scene/ocean_boat.h"

#include "engine/asset/asset_manager.h"
#include "engine/core/paths.h"
#include "engine/renderer/primitives.h"

#include "shader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <glad/glad.h>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace engine::scene {
namespace {

constexpr float kGravity = 9.81f;
constexpr float kMass = 850.0f;
constexpr float kFixedStep = 1.0f / 120.0f;
constexpr float kTargetImmersion = 0.22f;
// Includes the rotational added mass of water accelerated with the hull.
// The former dry-hull roll inertia (275 kg m^2) let one steep FFT sample
// rotate the craft unrealistically fast before the opposite probe reacted.
const glm::vec3 kInertia(2600.0f, 2500.0f, 650.0f);

const std::array<glm::vec3, OceanBoat::kProbeCount> kProbeLocal = {{
    {-0.38f, -0.30f, -1.85f}, {0.0f, -0.34f, -2.15f}, {0.38f, -0.30f, -1.85f},
    {-0.72f, -0.38f, -0.15f}, {0.0f, -0.47f, -0.20f}, {0.72f, -0.38f, -0.15f},
    {-0.78f, -0.32f,  1.45f}, {0.0f, -0.43f,  1.55f}, {0.78f, -0.32f,  1.45f},
}};

bool finiteVector(const glm::vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void appendTriangle(std::vector<float>& vertices,
                    const glm::vec3& a,
                    const glm::vec3& b,
                    const glm::vec3& c) {
    const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    for (const glm::vec3& point : {a, b, c}) {
        vertices.insert(vertices.end(),
                        {point.x, point.y, point.z, normal.x, normal.y, normal.z});
    }
}

}  // namespace

void OceanBoat::initialize(engine::asset::AssetManager& assetManager) {
    if (hullVao_ != 0) {
        return;
    }
    shader_ = &assetManager.loadShader(
        "ocean.playtest_boat",
        {engine::core::Paths::shader("scene/ocean_boat.vert"),
         engine::core::Paths::shader("scene/ocean_boat.frag"), {}});
    buildHullMesh();
    reset();
}

void OceanBoat::shutdown() {
    if (hullVao_ != 0) {
        glDeleteVertexArrays(1, &hullVao_);
        hullVao_ = 0;
    }
    if (hullVbo_ != 0) {
        glDeleteBuffers(1, &hullVbo_);
        hullVbo_ = 0;
    }
    hullVertexCount_ = 0;
    shader_ = nullptr;
}

void OceanBoat::reset(const float surfaceHeight, const bool preserveHorizontalPose) {
    glm::vec2 horizontalPosition(0.0f);
    glm::quat resetRotation(1.0f, 0.0f, 0.0f, 0.0f);
    if (preserveHorizontalPose) {
        horizontalPosition = glm::vec2(transform_.translation.x, transform_.translation.z);
        glm::vec3 heading = forward();
        heading.y = 0.0f;
        if (glm::length(heading) > 0.1f) {
            heading = glm::normalize(heading);
            const float yaw = std::atan2(-heading.x, -heading.z);
            resetRotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        }
    }
    transform_.translation = glm::vec3(
        horizontalPosition.x, surfaceHeight + 0.72f, horizontalPosition.y);
    transform_.rotation = resetRotation;
    transform_.scale = glm::vec3(1.0f);
    linearVelocity_ = glm::vec3(0.0f);
    angularVelocity_ = glm::vec3(0.0f);
    throttle_ = 0.0f;
    rudder_ = 0.0f;
    accumulator_ = 0.0f;
    telemetry_ = {};
}

void OceanBoat::setControl(const float throttle, const float rudder) {
    throttle_ = std::clamp(throttle, -0.55f, 1.0f);
    rudder_ = std::clamp(rudder, -1.0f, 1.0f);
}

std::array<glm::vec3, OceanBoat::kProbeCount> OceanBoat::probeWorldPositions() const {
    std::array<glm::vec3, kProbeCount> result{};
    const glm::quat orientation = glm::normalize(transform_.rotation);
    for (int i = 0; i < kProbeCount; ++i) {
        result[i] = transform_.translation + orientation * kProbeLocal[i];
    }
    return result;
}

glm::vec3 OceanBoat::forward() const {
    return glm::normalize(glm::normalize(transform_.rotation) * glm::vec3(0.0f, 0.0f, -1.0f));
}

glm::vec3 OceanBoat::up() const {
    return glm::normalize(glm::normalize(transform_.rotation) * glm::vec3(0.0f, 1.0f, 0.0f));
}

void OceanBoat::update(
    const float deltaTime,
    const std::array<OceanSurfaceQuery::Sample, kProbeCount>& samples,
    const bool samplesValid) {
    const float frameTime = std::clamp(deltaTime, 0.0f, 0.05f);
    if (!samplesValid) {
        return;
    }

    accumulator_ += frameTime;
    int steps = 0;
    while (accumulator_ >= kFixedStep && steps < 6) {
        fixedStep(kFixedStep, samples);
        accumulator_ -= kFixedStep;
        ++steps;
    }
    if (steps == 6) {
        accumulator_ = 0.0f;
    }

    const glm::vec3 euler = glm::degrees(glm::eulerAngles(glm::normalize(transform_.rotation)));
    telemetry_.speed = glm::length(linearVelocity_);
    telemetry_.rollDegrees = euler.z;
    telemetry_.pitchDegrees = euler.x;
    telemetry_.verticalSpeed = linearVelocity_.y;
    telemetry_.uprightness = glm::dot(up(), glm::vec3(0.0f, 1.0f, 0.0f));
    telemetry_.capsized = telemetry_.uprightness < 0.15f;
    telemetry_.impact *= std::exp(-3.0f * frameTime);
    const float airborneTarget = telemetry_.submergedProbes == 0 ? 1.0f : 0.0f;
    telemetry_.airborneFraction +=
        (airborneTarget - telemetry_.airborneFraction) * (1.0f - std::exp(-2.0f * frameTime));

    if (!finiteVector(transform_.translation) || !finiteVector(linearVelocity_)
        || transform_.translation.y < -40.0f
        || glm::length(transform_.translation) > 100000.0f) {
        reset();
    }
}

void OceanBoat::fixedStep(
    const float deltaTime,
    const std::array<OceanSurfaceQuery::Sample, kProbeCount>& samples) {
    const glm::quat orientation = glm::normalize(transform_.rotation);
    glm::vec3 totalForce(0.0f, -kMass * kGravity, 0.0f);
    glm::vec3 totalTorque(0.0f);
    int submerged = 0;

    const float springPerProbe =
        buoyancyScale * kMass * kGravity / (static_cast<float>(kProbeCount) * kTargetImmersion);
    for (int i = 0; i < kProbeCount; ++i) {
        if (!samples[i].valid) {
            continue;
        }
        const glm::vec3 arm = orientation * kProbeLocal[i];
        const glm::vec3 point = transform_.translation + arm;
        const float depth = samples[i].height - point.y;
        if (depth <= 0.0f) {
            continue;
        }

        ++submerged;
        const glm::vec3 pointVelocity = linearVelocity_ + glm::cross(angularVelocity_, arm);
        const float relativeVerticalSpeed = pointVelocity.y - samples[i].verticalVelocity;
        const float springForce = springPerProbe * std::min(depth, 0.70f);
        const float damperForce = waterDamping * relativeVerticalSpeed;
        const float maximumProbeForce = 3.0f * kMass * kGravity / kProbeCount;
        const float forceMagnitude = std::clamp(springForce - damperForce,
                                                0.0f, maximumProbeForce);
        const glm::vec3 buoyancyForce(0.0f, forceMagnitude, 0.0f);
        totalForce += buoyancyForce;
        totalTorque += glm::cross(arm, buoyancyForce);

        if (relativeVerticalSpeed < -0.5f) {
            telemetry_.impact = std::max(
                telemetry_.impact,
                std::min(-relativeVerticalSpeed * depth, 12.0f));
        }
    }
    telemetry_.submergedProbes = submerged;

    const float wet = static_cast<float>(submerged) / kProbeCount;
    const glm::vec3 localVelocity = glm::inverse(orientation) * linearVelocity_;
    const glm::vec3 localDrag(
        -650.0f * localVelocity.x * std::abs(localVelocity.x),
        -80.0f * localVelocity.y * std::abs(localVelocity.y),
        -55.0f * localVelocity.z * std::abs(localVelocity.z));
    totalForce += orientation * (localDrag * wet);
    totalForce -= linearVelocity_ * (12.0f + 18.0f * wet);

    const glm::vec3 boatForward = forward();
    const glm::vec3 boatRight = orientation * glm::vec3(1.0f, 0.0f, 0.0f);
    // An inverted hull may still have one or two probes below water, but its
    // propeller and rudder are no longer in a usable orientation. Fade their
    // authority out before capsize instead of letting the boat motor along
    // upside down. This is not an upright torque; recovery remains physical
    // or explicit via R.
    const float uprightness = glm::dot(
        orientation * glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    const float propulsionAuthority = std::clamp(
        (uprightness - 0.15f) / 0.50f, 0.0f, 1.0f);
    totalForce += boatForward
                * (throttle_ * maxThrust * wet * propulsionAuthority);

    const float forwardSpeed = glm::dot(linearVelocity_, boatForward);
    const glm::vec3 sternArm = orientation * glm::vec3(0.0f, -0.10f, 1.75f);
    const glm::vec3 rudderForce =
        -boatRight * (rudder_ * forwardSpeed * 460.0f * wet * propulsionAuthority);
    totalForce += rudderForce;
    totalTorque += glm::cross(sternArm, rudderForce);

    const glm::vec3 localAngularVelocity = glm::inverse(orientation) * angularVelocity_;
    const glm::vec3 angularDamping =
        -localAngularVelocity * glm::vec3(1050.0f, 1050.0f, 1350.0f) * (0.25f + wet);
    totalTorque += orientation * angularDamping;

    // A compact ballast keel: roll receives strong righting authority while
    // pitch stays freer to follow the wave profile. This is a real torque in
    // the integrator, not an orientation assignment, so sufficiently large
    // impulses can still overcome it.
    const glm::vec3 rightingAxisWorld = glm::cross(
        orientation * glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    glm::vec3 rightingAxisLocal = glm::inverse(orientation) * rightingAxisWorld;
    rightingAxisLocal *= glm::vec3(1800.0f, 0.0f, 5200.0f)
                       * (stability * wet);
    totalTorque += orientation * rightingAxisLocal;

    linearVelocity_ += (totalForce / kMass) * deltaTime;
    linearVelocity_ = glm::clamp(linearVelocity_, glm::vec3(-35.0f), glm::vec3(35.0f));
    transform_.translation += linearVelocity_ * deltaTime;

    const glm::vec3 localTorque = glm::inverse(orientation) * totalTorque;
    const glm::vec3 localAngularAcceleration = localTorque / kInertia;
    angularVelocity_ += orientation * localAngularAcceleration * deltaTime;
    const float angularSpeed = glm::length(angularVelocity_);
    if (angularSpeed > 4.0f) {
        angularVelocity_ *= 4.0f / angularSpeed;
    }
    const glm::quat omega(0.0f,
                          angularVelocity_.x,
                          angularVelocity_.y,
                          angularVelocity_.z);
    transform_.rotation = glm::normalize(
        transform_.rotation + 0.5f * omega * transform_.rotation * deltaTime);
}

void OceanBoat::buildHullMesh() {
    const glm::vec3 bow(0.0f, 0.28f, -2.50f);
    const glm::vec3 leftFront(-0.72f, 0.18f, -1.05f);
    const glm::vec3 rightFront(0.72f, 0.18f, -1.05f);
    const glm::vec3 leftRear(-0.90f, 0.12f, 1.75f);
    const glm::vec3 rightRear(0.90f, 0.12f, 1.75f);
    const glm::vec3 keelFront(0.0f, -0.58f, -1.55f);
    const glm::vec3 keelRear(0.0f, -0.50f, 1.45f);

    std::vector<float> vertices;
    vertices.reserve(18 * 6);
    appendTriangle(vertices, bow, leftFront, keelFront);
    appendTriangle(vertices, leftFront, leftRear, keelRear);
    appendTriangle(vertices, leftFront, keelRear, keelFront);
    appendTriangle(vertices, bow, keelFront, rightFront);
    appendTriangle(vertices, rightFront, keelFront, keelRear);
    appendTriangle(vertices, rightFront, keelRear, rightRear);
    appendTriangle(vertices, leftRear, rightRear, keelRear);
    appendTriangle(vertices, bow, rightFront, leftFront);
    appendTriangle(vertices, leftFront, rightFront, rightRear);
    appendTriangle(vertices, leftFront, rightRear, leftRear);

    hullVertexCount_ = static_cast<int>(vertices.size() / 6);
    glGenVertexArrays(1, &hullVao_);
    glGenBuffers(1, &hullVbo_);
    glBindVertexArray(hullVao_);
    glBindBuffer(GL_ARRAY_BUFFER, hullVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(vertices.size() * sizeof(float)),
                 vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          reinterpret_cast<void*>(3 * sizeof(float)));
    glBindVertexArray(0);
}

void OceanBoat::render(
    const glm::mat4& view,
    const glm::mat4& projection,
    const glm::vec3& cameraPosition,
    const glm::vec3& sunDirection,
    const glm::vec3& sunColor) const {
    if (shader_ == nullptr || hullVao_ == 0) {
        return;
    }

    const GLboolean cullingWasEnabled = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_CULL_FACE);
    shader_->use();
    shader_->setMat4("uView", view);
    shader_->setMat4("uProjection", projection);
    shader_->setVec3("uCameraPosition", cameraPosition);
    shader_->setVec3("uSunDirection", sunDirection);
    shader_->setVec3("uSunColor", sunColor);

    shader_->setMat4("uModel", transform_.matrix());
    shader_->setVec3("uAlbedo", glm::vec3(0.62f, 0.10f, 0.055f));
    glBindVertexArray(hullVao_);
    glDrawArrays(GL_TRIANGLES, 0, hullVertexCount_);
    glBindVertexArray(0);

    Transform console;
    console.translation = glm::vec3(0.0f, 0.43f, 0.45f);
    console.scale = glm::vec3(0.52f, 0.28f, 0.62f);
    shader_->setMat4("uModel", transform_.matrix() * console.matrix());
    shader_->setVec3("uAlbedo", glm::vec3(0.82f, 0.76f, 0.62f));
    engine::renderer::Primitives::renderCube();

    if (cullingWasEnabled == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    }
}

}  // namespace engine::scene
