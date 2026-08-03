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

    // Phase 8a/8c/10: injects the FFT simulation output (displacementFoam /
    // slopeData textures, per-cascade physical lengths, and the
    // displacement/slope/foam synthesis weights) so the TES can displace
    // the surface with real FFT waves, reconstruct slope normals, and blend
    // Jacobian foam. Called every frame by the scenario — cheap, and
    // automatically follows texture recreation after a resource-dirty
    // rebuild.
    void setOceanSimulationData(unsigned int displacementFoam,
                                unsigned int slopeData,
                                const float cascadeLengths[4],
                                const float displacementWeights[4],
                                const float slopeWeights[4],
                                const float foamWeights[4]);

    // Phase 8b: per-cascade distance fade ranges (plan section 35).
    void setCascadeFades(const float dispFadeStart[4],
                         const float dispFadeEnd[4],
                         const float normalFadeStart[4],
                         const float normalFadeEnd[4]);

    // Phase 8b: viewport height in pixels (screen-texel mip selection).
    void setViewportSize(int width, int height);

    // Phase 10: total RMS height reference for the foam crest gate.
    void setSigmaTotal(float sigmaTotal) { sigmaTotal_ = sigmaTotal; }

    // Direct draw call used by the scenario — bypasses ISceneContent routing.
    void renderOcean() const;

    // --- Phase 12 water shading knobs (plan section 42) ---
    float normalStrength      = 1.0f;
    float roughness           = 0.2f;
    float environmentStrength = 1.0f;
    // Sun glint (research P0): specular-only normal boost; ~1.2 keeps each
    // glint a small dot (higher values spread the highlight wider).
    // Distance fog density for atmospheric perspective (~0.0015).
    float specNormalStrength = 1.2f;
    float fogDensity         = 0.0015f;
    // Backlight transmission (research P1): Beer-Lambert absorption (red
    // most) so backlit crests glow green-cyan; strength scales the effect
    // (default 2.0: measured visibility at 1.0 was too subtle).
    glm::vec3 absorption          = glm::vec3(0.35f, 0.12f, 0.06f);
    float transmissionStrength    = 2.0f;
    float wavePeakStrength    = 1.0f;
    float viewScatterStrength = 1.0f;
    float lightScatterStrength = 1.0f;
    float bubbleDensity       = 0.0f;
    glm::vec3 bubbleColor     = glm::vec3(0.8f, 0.9f, 1.0f);
    glm::vec3 waterScatterColor = glm::vec3(0.02f, 0.35f, 0.45f);
    float foamStrength        = 1.0f;
    glm::vec3 foamColor       = glm::vec3(0.65f, 0.68f, 0.65f);
    float foamRoughnessAdd    = 0.4f;
    // Shading debug view (plan section 44): 0=final 1=normal 2=fresnel
    // 3=specular 4=scatter 5=env reflection 6=foam
    int debugShadingMode = 0;

    // --- Phase 11a tessellation / debug-wave knobs ---
    float tessLevel     = 4.0f;    // base tessellation far away (plan 33)
    float maxTessLevel  = 16.0f;   // tessellation near the camera (<= 64)
    float tessDistance  = 120.0f;  // distance over which level falls off
    int   debugWaves    = 0;       // 0 = FFT displacement (8a), 1 = debug sine
    float debugAmp      = 1.2f;    // debug sine amplitude (world units)
    float debugFreq     = 0.35f;   // debug sine frequency (rad/unit)
    glm::vec2 debugDir  = glm::vec2(0.7f, 0.7f);  // debug sine direction
    // Ocean animation time scale, independent of the environment's own
    // timeScale (which drives the sky/sun and defaults to 0.025). Applied in
    // renderOcean() to the shader time so waves keep a sane speed while the
    // world clock can be slowed down separately.
    float timeScale     = 1.0f;

    // --- Phase 8a: per-cascade FFT displacement switches ---
    bool cascadeEnabled[4] = {true, true, true, true};

private:
    void buildMesh();
    void buildProgram();

    unsigned int vao_ = 0;
    unsigned int vbo_ = 0;
    unsigned int ebo_ = 0;
    unsigned int program_ = 0;
    int indexCount_ = 0;

    unsigned int environmentCubemap_ = 0;
    // Phase 8a/8c: FFT simulation textures injected per frame (see setter).
    unsigned int displacementFoamTex_ = 0;
    unsigned int slopeDataTex_        = 0;
    float cascadeLength_[4] = {2048.0f, 512.0f, 128.0f, 32.0f};  // L_c (m)
    float displacementWeight_[4] = {1.0f, 1.0f, 1.0f, 1.0f};     // plan 42
    float slopeWeight_[4]        = {1.0f, 1.0f, 1.0f, 1.0f};
    float foamWeight_[4]         = {0.0f, 0.5f, 1.0f, 0.6f};     // plan 29 (tuned)
    // Phase 10 foam shaping: plan 31 bias (cluster threshold) and the
    // advection amount (foam rides the waves). Bias 0.0: the normalized
    // compression already grades weak->strong foam, and any bias ate the
    // already-small steady values (diagnosed: steady foam ~0.1-0.4 per
    // cascade after normalization/dt/decay changes). Clustering comes from
    // the crest gate + the J distribution itself.
    float foamBias_      = 0.0f;
    float foamAdvection_ = 0.4f;
    // Total RMS height reference for the foam crest gate (synced per frame).
    // Gate 0.25: 0.5 was too strict — it confined the (rich) short-wave
    // foam to a narrow long-wave crest band, making foam nearly invisible.
    float sigmaTotal_    = 1.0f;
    float foamCrestGate_ = 0.25f;
    // Phase 8b: per-cascade distance fades (plan 35), defaults match the
    // simulation's tuned values until the scenario syncs them per frame.
    float dispFadeStart_[4]  = {4000.0f, 1500.0f, 500.0f, 100.0f};
    float dispFadeEnd_[4]    = {6000.0f, 3000.0f, 1500.0f, 500.0f};
    float normalFadeStart_[4] = {4000.0f, 1500.0f, 500.0f, 100.0f};
    float normalFadeEnd_[4]   = {6000.0f, 3000.0f, 1500.0f, 500.0f};
    int   viewportWidth_  = 1280;
    int   viewportHeight_ = 720;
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
