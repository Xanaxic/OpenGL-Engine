#pragma once

#include "engine/scene/scene_content.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

// Scene content for the new FFT ocean scenario (docs/fft-ocean_plan.md).
//
// Phase 0: a flat ocean patch rendered with a minimal water shader. The mesh
// is a simple static grid for now; Phase 11 replaces it with the camera-
// following, tessellated patch described by the plan.
class OceanFftPlanContent : public ISceneContent {
public:
    static constexpr int   kGridN    = 256;   // cells per side
    static constexpr float kSize     = 512.0f; // world units (patch extent)

    void initialize(engine::asset::AssetManager& assetManager) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void render(SceneRenderMode mode, Shader& shader) const override;

    const std::vector<engine::runtime::SceneNodeInfo>& sceneNodes() const override;
    std::vector<engine::runtime::InspectorEntry> inspectorData(int nodeId) const override;

    // Per-frame data set by the scenario before renderOcean().
    void setFrameData(const glm::mat4& view,
                      const glm::mat4& projection,
                      const glm::vec3& cameraPos,
                      const glm::vec3& sunDirection,
                      const glm::vec3& sunColor,
                      const glm::vec3& ambientColor,
                      float time);

    // Binds the environment cubemap used for water reflections (Phase 12).
    void setEnvironmentCubemap(unsigned int cubemapId);

    // Direct draw call used by the scenario — bypasses ISceneContent routing.
    void renderOcean() const;

    // Simple water appearance knobs (Phase 12 replaces with the full shading
    // model from the plan: Fresnel, Beckmann, foam, scatter, ...).
    glm::vec3 waterColor = glm::vec3(0.02f, 0.35f, 0.45f);

private:
    void buildMesh();
    void buildProgram();

    unsigned int vao_ = 0;
    unsigned int vbo_ = 0;
    unsigned int ebo_ = 0;
    unsigned int program_ = 0;
    int indexCount_ = 0;

    unsigned int environmentCubemap_ = 0;

    glm::mat4 view_{1.0f};
    glm::mat4 projection_{1.0f};
    glm::vec3 cameraPos_{0.0f};
    glm::vec3 sunDirection_{0.0f, 1.0f, 0.0f};
    glm::vec3 sunColor_{1.0f};
    glm::vec3 ambientColor_{0.08f, 0.09f, 0.12f};
    float time_ = 0.0f;

    bool initialized_ = false;
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
