#pragma once

#include "engine/scene/ocean_surface_query.h"
#include "engine/scene/transform.h"

#include <array>

#include <glm/vec3.hpp>

class Shader;

namespace engine::asset {
class AssetManager;
}

namespace engine::scene {

// Purpose-built five metre playtest boat. It is intentionally independent of
// a general rigid-body engine: the only forces needed here are gravity,
// distributed hydrostatic buoyancy, hull drag, thrust and rudder force.
class OceanBoat {
public:
    static constexpr int kProbeCount = OceanSurfaceQuery::kProbeCount;

    struct Telemetry {
        float speed = 0.0f;
        float rollDegrees = 0.0f;
        float pitchDegrees = 0.0f;
        float verticalSpeed = 0.0f;
        float impact = 0.0f;
        float airborneFraction = 0.0f;
        float uprightness = 1.0f;
        bool capsized = false;
        int submergedProbes = 0;
    };

    void initialize(engine::asset::AssetManager& assetManager);
    void shutdown();
    void reset(float surfaceHeight = 0.0f, bool preserveHorizontalPose = false);

    void setControl(float throttle, float rudder);
    void update(float deltaTime,
                const std::array<OceanSurfaceQuery::Sample, kProbeCount>& samples,
                bool samplesValid);
    void render(const glm::mat4& view,
                const glm::mat4& projection,
                const glm::vec3& cameraPosition,
                const glm::vec3& sunDirection,
                const glm::vec3& sunColor) const;

    std::array<glm::vec3, kProbeCount> probeWorldPositions() const;
    const Transform& transform() const { return transform_; }
    glm::vec3 forward() const;
    glm::vec3 up() const;
    const glm::vec3& linearVelocity() const { return linearVelocity_; }
    const Telemetry& telemetry() const { return telemetry_; }

    float buoyancyScale = 1.0f;
    float waterDamping = 420.0f;
    float maxThrust = 5200.0f;
    float stability = 1.0f;

private:
    void fixedStep(float deltaTime,
                   const std::array<OceanSurfaceQuery::Sample, kProbeCount>& samples);
    void buildHullMesh();

    Transform transform_;
    glm::vec3 linearVelocity_{0.0f};
    glm::vec3 angularVelocity_{0.0f};
    float throttle_ = 0.0f;
    float rudder_ = 0.0f;
    float accumulator_ = 0.0f;
    Telemetry telemetry_;

    Shader* shader_ = nullptr;
    unsigned int hullVao_ = 0;
    unsigned int hullVbo_ = 0;
    int hullVertexCount_ = 0;
};

}  // namespace engine::scene
