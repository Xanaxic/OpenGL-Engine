#pragma once

#include "engine/scene/scene_content.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace engine::scene {

// Per-instance data for one quadtree tile (32 bytes, uploaded every frame to
// a GL_DYNAMIC_DRAW instance buffer). The edge masks mark which tile edges
// face a COARSER neighbour — note level DECREASES with fineness, so a
// coarser neighbour has a higher level (1.0 = this FINER tile's edge morphs
// onto the coarser grid); only those edges get CDLOD morphing, so same-level
// shared edges stay seamless (both sides sample finely).
struct OceanTileInstance {
    float originX, originZ;  // tile lower-left corner, world space
    float size;              // 8..8192 (m)
    float level;             // 0..10 (LOD, debug coloring)
    float edgeMaskX0, edgeMaskX1;  // -X / +X edges face coarser neighbour
    float edgeMaskZ0, edgeMaskZ1;  // -Z / +Z edges face coarser neighbour
};

// Scene content for the FFT ocean scenario (docs/fft-ocean_plan.md).
//
// Quadtree LOD mesh: the ocean is a fixed world-space surface covering
// ±8km, split into a camera-centered quadtree of tiles. Near tiles are
// small (dense mesh), far tiles are large (sparse mesh); LOD is chosen by
// distance (CDLOD-style), and vertex morphing snaps tile edges to the
// coarser grid so neighbouring LODs join seamlessly. Displacement is
// sampled in the vertex shader from the FFT displacement map, normals and
// foam are evaluated per pixel in the fragment shader.
class OceanFftPlanContent : public ISceneContent {
public:
    static constexpr float kMinTileSize   = 8.0f;      // smallest tile edge (m)
    static constexpr float kRootSize      = 16384.0f;  // root tile edge (m)
    static constexpr float kRootOrigin    = -8192.0f;  // world covers [-8192, 8192]
    static constexpr int   kMaxLevel      = 11;        // sizes 8*2^0 .. 8*2^10
    static constexpr float kOceanFarPlane = 8192.0f;   // matches the camera far plane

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
    float fogDensity         = 0.0003f;   // SoT: was 0.0015 (1km washed 78% -> 26%)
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
    glm::vec3 waterScatterColor = glm::vec3(0.05f, 0.55f, 0.65f);   // SoT bright cyan-teal
    float foamStrength        = 1.0f;
    glm::vec3 foamColor       = glm::vec3(0.92f, 0.96f, 0.98f);     // SoT near-white, faint blue tint
    float foamRoughnessAdd    = 0.4f;
    // Shading debug view (plan section 44): 0=final 1=normal 2=fresnel
    // 3=specular 4=scatter 5=env reflection 6=foam 7=LOD level 8=micro normal
    int debugShadingMode = 0;

    // --- R6: micro-scale fBm detail normals ---
    // Breaks up the clean long-wave crest lines (top-down stripe look) with
    // an animated fine-detail normal layer that fades out with distance.
    int   microDetailEnabled = 1;
    int   microOctaves       = 4;
    float microFrequency     = 0.5f;   // base freq -> base wavelength ~2m
    float microAmplitude     = 0.3f;
    float microSpeed         = 0.8f;
    float microStrength      = 1.0f;
    float microFadeStart     = 30.0f;
    float microFadeEnd       = 300.0f;

    // --- R8: foam distance fade (top-down stripe suppression) ---
    float foamFadeStart = 3000.0f;   // SoT: keep foam visible out to 3km
    float foamFadeEnd   = 8000.0f;   // SoT: full suppression only past 8km

    // --- SoT crest-foam layer (stylized big-wave whitecaps) ---
    float crestFoamStrength   = 1.0f;
    float crestFoamThreshold  = 1.0f;
    float crestFoamMinSlope   = 0.35f;
    float crestFoamMaxSlope   = 0.9f;
    float crestFoamNoiseScale = 0.1f;

    // --- Quadtree LOD knobs ---
    float lodDistanceFactor = 10.0f;  // k: tile subdivides while dist(center) < size*k
    int   lodGridCells      = 32;     // cells per tile edge: 16 (17x17 verts) or 32 (33x33)
    bool  lodMorphEnabled   = true;   // CDLOD vertex morph (seamless LOD transitions)
    float lodMorphRange     = 0.5f;   // morph band width, in tile-edge multiples
    // R7: altitude-aware distance metric. alpha in [0,1]: 0 = horizontal
    // distance (legacy), 1 = true eye distance distEff^2 = d^2 + (alpha*h)^2.
    // A high camera then stops over-subdividing the ground directly below it
    // and the texture mip selection stops over-sampling there (flicker).
    float lodAltitudeBlend = 1.0f;

    // --- Debug-wave knobs ---
    int   debugWaves    = 0;       // 0 = FFT displacement (8a), 1 = debug sine
    float debugAmp      = 1.2f;    // debug sine amplitude (world units)
    float debugFreq     = 0.35f;   // debug sine frequency (rad/unit)
    glm::vec2 debugDir  = glm::vec2(0.7f, 0.7f);  // debug sine direction
    // Ocean animation time scale, independent of the environment's own
    // timeScale (which drives the sky/sun and defaults to 0.025). Applied in
    // renderOcean() to the shader time so waves keep a sane speed while the
    // world clock can be slowed down separately.
    float timeScale     = 1.0f;

    // --- Gerstner skeleton swells (SoT-style big-wave layer) ---
    // Six analytic swells (1300/800/300/180/110/60 m) on top of the FFT field;
    // the 1300/800 m pair spans many quadtree tiles (seamless by construction);
    // see the gerstner() function in the vert/frag shaders (bit-identical
    // copies). Note: NOT gated by the per-cascade switches (by design).
    float gerstnerScale   = 1.0f;   // 0-3; overall layer multiplier
    int   gerstnerEnabled = 1;      // 0 = off (debug sine mode stays pure)
    // Distance fade: past 12-16 km the analytic giant swells fade so the far
    // field rests on fog; the fade must NOT start early or the distance view
    // degenerates back into a few giant sine trains.
    float gerstnerFadeStart = 12000.0f;
    float gerstnerFadeEnd   = 16000.0f;

    // --- Phase 8a: per-cascade FFT displacement switches ---
    bool cascadeEnabled[4] = {true, true, true, true};

private:
    void buildTileGrids();
    void buildProgram();
    void buildTileList(const glm::vec3& cameraPos);
    void visit(float ox, float oz, float size, int level, float cx, float cz,
               float altitudeSq);
    // Level of the tile containing (x, z) under the same subdivision
    // predicate as visit() — used to mark edges facing a coarser neighbour.
    int tileLevelAt(float x, float z, float cx, float cz, float altitudeSq) const;

    // Two static tile meshes (17x17 / 33x33 vertices), each own VAO/VBO/EBO.
    unsigned int vao17_ = 0, vbo17_ = 0, ebo17_ = 0; int indexCount17_ = 0;
    unsigned int vao33_ = 0, vbo33_ = 0, ebo33_ = 0; int indexCount33_ = 0;
    // Per-frame dynamic instance buffer (OceanTileInstance array).
    unsigned int instanceVbo_ = 0;
    unsigned int program_ = 0;

    std::vector<OceanTileInstance> tiles_;
    int tileCount_ = 0;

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
    float dispFadeStart_[4]  = {4000.0f, 2500.0f, 500.0f, 100.0f};
    float dispFadeEnd_[4]    = {6000.0f, 6000.0f, 1500.0f, 500.0f};
    float normalFadeStart_[4] = {4000.0f, 2500.0f, 500.0f, 100.0f};
    float normalFadeEnd_[4]   = {6000.0f, 6000.0f, 1500.0f, 500.0f};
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
    float time_ = 0.0f;

    bool initialized_ = false;
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
