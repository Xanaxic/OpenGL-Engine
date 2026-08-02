#pragma once

#include "engine/scene/scene_content.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

// Scene content for the new FFT ocean scenario (docs/fft-ocean_plan.md).
//
// Phase 11a: the mesh becomes a camera-following quad grid drawn as
// GL_PATCHES with a distance-based tessellation (plan sections 32-33). The
// TES applies a debug travelling sine wave so the viewport shows moving
// waves immediately; Phase 11b swaps the data source to the FFT
// displacement map once phases 6-10 fill the textures.
class OceanFftPlanContent : public ISceneContent {
public:
    static constexpr int   kGridN    = 256;   // cells per side
    static constexpr float kSize     = 512.0f; // world units (patch extent)
    static constexpr float kSnapSize = kSize / static_cast<float>(kGridN); // 2.0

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

    // --- Phase 12 water shading knobs (plan section 42) ---
    // Foam strength stays 0 until Phase 10 fills the dynamic foam field.
    float normalStrength      = 1.0f;
    float roughness           = 0.2f;
    float environmentStrength = 1.0f;
    float wavePeakStrength    = 1.0f;
    float viewScatterStrength = 1.0f;
    float lightScatterStrength = 1.0f;
    float bubbleDensity       = 0.0f;
    glm::vec3 bubbleColor     = glm::vec3(0.8f, 0.9f, 1.0f);
    glm::vec3 waterScatterColor = glm::vec3(0.02f, 0.35f, 0.45f);
    float foamStrength        = 0.0f;
    glm::vec3 foamColor       = glm::vec3(0.65f, 0.68f, 0.65f);
    float foamRoughnessAdd    = 0.4f;
    // Shading debug view (plan section 44): 0=final 1=normal 2=fresnel
    // 3=specular 4=scatter 5=env reflection 6=foam
    int debugShadingMode = 0;

    // --- Phase 11a tessellation / debug-wave knobs ---
    float tessLevel     = 4.0f;    // base tessellation far away (plan 33)
    float maxTessLevel  = 16.0f;   // tessellation near the camera (<= 64)
    float tessDistance  = 120.0f;  // distance over which level falls off
    int   debugWaves    = 1;       // 1 = debug sine (11a), 0 = FFT map (11b)
    float debugAmp      = 1.2f;    // debug sine amplitude (world units)
    float debugFreq     = 0.35f;   // debug sine frequency (rad/unit)
    glm::vec2 debugDir  = glm::vec2(0.7f, 0.7f);  // debug sine direction

private:
    void buildMesh();
    void buildProgram();

    unsigned int vao_ = 0;
    unsigned int vbo_ = 0;
    unsigned int ebo_ = 0;
    unsigned int program_ = 0;
    int indexCount_ = 0;

    unsigned int environmentCubemap_ = 0;
    // Highest mip level of the environment cubemap (drives reflection LOD,
    // plan section 39). Defaults to 8; updated in setEnvironmentCubemap().
    float maxEnvironmentMip_ = 8.0f;

    glm::mat4 view_{1.0f};
    glm::mat4 projection_{1.0f};
    glm::vec3 cameraPos_{0.0f};
    glm::vec3 sunDirection_{0.0f, 1.0f, 0.0f};
    glm::vec3 sunColor_{1.0f};
    glm::vec3 ambientColor_{0.08f, 0.09f, 0.12f};
    glm::vec3 oceanOrigin_{0.0f};
    float time_ = 0.0f;

    bool initialized_ = false;
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
