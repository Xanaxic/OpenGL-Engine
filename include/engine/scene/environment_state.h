#pragma once

#include <glm/glm.hpp>

namespace engine::scene {

class EnvironmentState {
public:
    void update(float deltaTime);
    void forceRecalculate();

    float timeOfDayNormalized = 0.08f;
    bool animateTime = true;
    float timeScale = 0.025f;

    bool enableHdr = true;
    bool enableBloom = true;
    bool enableSsao = true;

    float exposure = 1.0f;
    float bloomStrength = 0.75f;
    float ambientStrength = 0.22f;
    float sunIntensity = 1.25f;
    float skyboxBlendFactor = 0.0f;

    int currentSkyboxIndex = 0;
    int nextSkyboxIndex = 1;

    glm::vec3 sunDirection = glm::normalize(glm::vec3(0.3f, 1.0f, 0.2f));
    glm::vec3 sunColor = glm::vec3(1.0f);
    glm::vec3 lightColor = glm::vec3(1.0f);
    glm::vec3 ambientColor = glm::vec3(0.08f, 0.09f, 0.12f);

private:
    void recalculateDerivedState();
};

}  // namespace engine::scene
