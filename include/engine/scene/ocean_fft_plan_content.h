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
    void setEnvironmentCubemap(unsigned int cubemapId, unsigned int nextCubemapId, float blend);

    // Phase 8a/8c/10: injects the FFT simulation output (displacementFoam /
    // slopeData textures, per-cascade physical lengths, and the
    // displacement/slope/foam synthesis weights) so the TES can displace
    // the surface with real FFT waves, reconstruct slope normals, and blend
    // Jacobian foam. Called every frame by the scenario — cheap, and
    // automatically follows texture recreation after a resource-dirty
    // rebuild.
    void setOceanSimulationData(unsigned int displacementFoam,
                                unsigned int slopeData,
                                unsigned int foamData,
                                const float cascadeLengths[4],
                                const float displacementWeights[4],
                                const float slopeWeights[4]);

    // Phase 8b: per-cascade distance fade ranges (plan section 35).
    void setCascadeFades(const float dispFadeStart[4],
                         const float dispFadeEnd[4],
                         const float normalFadeStart[4],
                         const float normalFadeEnd[4]);

    // Phase 8b: viewport height in pixels (screen-texel mip selection).
    void setViewportSize(int width, int height);
    void setFoamGrids(const glm::vec3 grids[4]);

    // Direct draw call used by the scenario — bypasses ISceneContent routing.
    void renderOcean() const;

    // --- Phase 12 water shading knobs (plan section 42) ---
    float normalStrength      = 1.0f;
    float roughness           = 0.23f;
    float sunGlintSharpness    = 1.0f;
    float environmentStrength = 1.0f;
    float fogDensity         = 0.0015f;
    // RGB extinction per metre. Red is absorbed faster than green/blue.
    glm::vec3 absorption          = glm::vec3(0.35f, 0.055f, 0.025f);
    float transmissionStrength    = 1.0f;
    // Maximum view-ray integration distance; local geometry supplies light paths.
    float waterDepth              = 12.0f;
    float viewScatterStrength = 0.75f;
    float lightScatterStrength = 2.0f;
    float bubbleDensity       = 0.0f;
    glm::vec3 bubbleColor     = glm::vec3(0.8f, 0.9f, 1.0f);
    glm::vec3 waterScatterColor = glm::vec3(0.008f, 0.060f, 0.035f);
    float foamStrength        = 1.35f;
    // Shared with simulation birth/area evaluation by the scenario.
    float displacementScale   = 1.0f;
    // Art-directed fresh reflectance; residual foam is dimmer and both
    // layers receive the scene's sun/sky irradiance instead of emitting light.
    glm::vec3 foamColor       = glm::vec3(0.65f, 0.65f, 0.63f);
    // Default to the screen footprint's mip. Negative overrides remain
    // available for debugging, clamped to [-2, 0] at upload.
    float foamMipBias         = 0.0f;
    // Older, thinner foam reveals more water and has a lower diffuse response.
    float foamOldColorScale   = 0.68f;
    // Foam relief from the same texture used for coverage.
    // 0 = off. Only affects the foam's own diffuse term.
    float foamNormalStrength  = 0.25f;
    float foamNormalFadeStart = 20.0f;
    float foamNormalFadeEnd   = 80.0f;
    // Broad material-space density variation. Wave fields remain periodic;
    // this variation is separate from stochastic detail-texture sampling.
    float foamVariationScale    = 96.0f;
    float foamVariationScale2   = 256.0f;
    float foamVariationStrength = 0.25f;
    // Shading debug view (plan section 44): 0=final 1=normal 2=fresnel
    // 3=specular 4=scatter 5=env reflection 6=foam 7=LOD level
    int debugShadingMode = 0;

    // --- Quadtree LOD knobs ---
    float lodDistanceFactor = 8.0f;   // k: tile subdivides while dist(center) < size*k
    int   lodGridCells      = 16;     // cells per tile edge: 16 (17x17 verts) or 32 (33x33)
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
    unsigned int nextEnvironmentCubemap_ = 0;
    float environmentBlend_ = 0.0f;
    // Phase 8a/8c: FFT simulation textures injected per frame (see setter).
    unsigned int displacementFoamTex_ = 0;
    unsigned int slopeDataTex_        = 0;
    // Phase 1: advected foam field (ping-pong current buffer, injected per
    // frame like the other simulation textures).
    unsigned int foamDataTex_         = 0;
    glm::vec3 foamGrids_[4]{};
    unsigned int foamDetailTex_       = 0; // borrowed from AssetManager
    float cascadeLength_[4] = {2048.0f, 512.0f, 128.0f, 32.0f};  // L_c (m)
    float displacementWeight_[4] = {1.0f, 1.0f, 1.0f, 1.0f};     // plan 42
    float slopeWeight_[4]        = {1.0f, 1.0f, 1.0f, 1.0f};
    // Phase 10 foam shaping: plan 31 bias (cluster threshold). Bias 0.0: the
    // normalized compression already grades weak->strong foam, and any bias
    // ate the already-small steady values (diagnosed: steady foam ~0.1-0.4
    // per cascade after normalization/dt/decay changes). Clustering comes
    // from the crest gate + the J distribution itself. The foam is now
    // advected in the field (simulation side) — the old render-side
    // advection offset (uFoamAdvection) and crest gate are removed.
    float foamBias_      = 0.0f;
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
    float time_ = 0.0f;

    bool initialized_ = false;
    std::vector<engine::runtime::SceneNodeInfo> nodes_;
};

}  // namespace engine::scene
