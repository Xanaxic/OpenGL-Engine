#include "engine/scene/environment_state.h"

#include <glm/common.hpp>
#include <glm/ext/scalar_constants.hpp>
#include <glm/geometric.hpp>

#include <array>
#include <cmath>

namespace engine::scene {

namespace {

glm::vec3 blendColorStops(const std::array<glm::vec3, 6>& colors, const float normalizedTime) {
    const float phase = normalizedTime * static_cast<float>(colors.size());
    const int currentIndex = static_cast<int>(std::floor(phase)) % static_cast<int>(colors.size());
    const int nextIndex = (currentIndex + 1) % static_cast<int>(colors.size());
    const float blend = phase - std::floor(phase);
    return glm::mix(colors[currentIndex], colors[nextIndex], blend);
}

}  // namespace

void EnvironmentState::update(const float deltaTime) {
    if (animateTime) {
        timeOfDayNormalized += deltaTime * timeScale;
        timeOfDayNormalized = std::fmod(timeOfDayNormalized, 1.0f);
        if (timeOfDayNormalized < 0.0f) {
            timeOfDayNormalized += 1.0f;
        }
    }

    recalculateDerivedState();
}

void EnvironmentState::forceRecalculate() {
    recalculateDerivedState();
}

void EnvironmentState::recalculateDerivedState() {
    constexpr int skyboxCount = 6;
    const float phase = timeOfDayNormalized * static_cast<float>(skyboxCount);
    currentSkyboxIndex = static_cast<int>(std::floor(phase)) % skyboxCount;
    nextSkyboxIndex = (currentSkyboxIndex + 1) % skyboxCount;
    skyboxBlendFactor = phase - std::floor(phase);

    const float angle = timeOfDayNormalized * glm::pi<float>() * 2.0f;
    const glm::vec3 orbit = glm::vec3(std::cos(angle), std::sin(angle), std::sin(angle * 0.55f));
    sunDirection = glm::normalize(orbit);

    const std::array<glm::vec3, 6> lightStops = {
        glm::vec3(1.0f, 0.75f, 0.45f),
        glm::vec3(1.0f, 0.92f, 0.70f),
        glm::vec3(1.0f, 1.0f, 0.96f),
        glm::vec3(0.98f, 0.88f, 0.72f),
        glm::vec3(1.0f, 0.55f, 0.35f),
        glm::vec3(0.18f, 0.22f, 0.35f),
    };

    const std::array<glm::vec3, 6> ambientStops = {
        glm::vec3(0.16f, 0.14f, 0.18f),
        glm::vec3(0.18f, 0.21f, 0.28f),
        glm::vec3(0.26f, 0.30f, 0.36f),
        glm::vec3(0.22f, 0.20f, 0.22f),
        glm::vec3(0.18f, 0.12f, 0.16f),
        glm::vec3(0.05f, 0.06f, 0.10f),
    };

    sunColor = blendColorStops(lightStops, timeOfDayNormalized);
    lightColor = sunColor * sunIntensity;
    ambientColor = blendColorStops(ambientStops, timeOfDayNormalized) * ambientStrength;
}

}  // namespace engine::scene
